// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "Malterlib_Concurrency_DistributedApp.h"
#include "Malterlib_Concurrency_DistributedApp_Internal.h"
#include "../DistributedTrust/Malterlib_Concurrency_DistributedTrust_AuthActor_U2F.h"

#include <Mib/Concurrency/AsyncDestroy>
#include <Mib/Concurrency/ConcurrencyManager>
#include <Mib/Concurrency/DistributedActorTrustManagerDatabases/JsonDirectory>
#include <Mib/Process/StdInActor>
#include <Mib/Process/Platform>
#include <Mib/CommandLine/CommandLineImplementation>
#include <Mib/CommandLine/Platform>
#include <Mib/Network/Sockets/AuthenticatedUnix>
#include <Mib/File/File>
#include <Mib/File/ChangeNotificationActor>

namespace NMib::NCommandLine
{
	template struct NCommandLine::TCCommandLineClient<NConcurrency::CCommandLineSpecificationDistributedAppCustomization, NConcurrency::CDistributedAppCommandLineClient>;
}

namespace NMib::NConcurrency
{
	struct CDistributedAppCommandLineClient::CInternal
	{
		TCActor<CDistributedActorTrustManager> m_TrustManager;
		TCActor<CActorDistributionManager> m_DistributionManager;
		TCActor<TCDistributedActorSingleSubscription<ICCommandLine>> m_CommandLineSubscription;
		CDistributedAppActor_Settings m_Settings;
		NContainer::TCMap<NStr::CStr, NStr::CStr> m_TranslateHostnames;
		NStorage::TCSharedPointer<CRunLoop> m_pRunLoop;
		TCWeakActor<CDistributedAppActor> m_AppActor; // Only set when the app lives in this process
		bool m_bInitialized = false;
	};

	void CDistributedAppCommandLineClient::f_SetLazyStartApp
		(
			NFunction::TCFunction<FStopApp (NEncoding::CEJsonSorted const &_Params, EDistributedAppCommandFlag _Flags)> const &_fLazyStartApp
		)
	{
		mp_fLazyStartApp = _fLazyStartApp;
	}

	void CDistributedAppCommandLineClient::f_SetLazyPreRunDirectCommand
		(
			NFunction::TCFunction<void (NEncoding::CEJsonSorted const &_Params, EDistributedAppCommandFlag _Flags)> const &_fLazyPreRunDirectCommand
		)
	{
		mp_fLazyPreRunDirectCommand = _fLazyPreRunDirectCommand;
	}

	NStorage::TCSharedPointer<CRunLoop> const &CDistributedAppCommandLineClient::f_GetRunLoop() const
	{
		auto &Internal = *mp_pInternal;
		return Internal.m_pRunLoop;
	}

	namespace
	{
		struct CCommandLineControlActor : public ICCommandLineControl
		{
			CCommandLineControlActor
				(
					NStorage::TCSharedPointer<FCommandLineRequestHandlerActorFunctor> const &_pHandleRequest
					, NEncoding::CEJsonSorted &&_Params
					, NStorage::TCSharedPointer<CRunLoop> const &_pRunLoop
					, bool _bClipboardSupported
				)
			;

			TCFuture<TCActorSubscriptionWithID<>> f_RegisterForStdInBinary(FOnBinaryInput _fOnInput, NProcess::EStdInReaderFlag _Flags) override;
			TCFuture<TCActorSubscriptionWithID<>> f_RegisterForCancellation(FOnCancel _fOnCancel) override;
			TCFuture<TCActorSubscriptionWithID<>> f_RegisterForScreenChange(FOnScreenChange _fOnScreenChange) override;
			TCFuture<TCActorSubscriptionWithID<>> f_RegisterForStdIn(FOnInput _fOnInput, NProcess::EStdInReaderFlag _Flags) override;
			TCFuture<NContainer::CIOByteVector> f_ReadBinary() override;
			TCFuture<NStr::CStrIO> f_ReadLine() override;
			TCFuture<NStr::CStrIO> f_ReadPrompt(NProcess::CStdInReaderPromptParams _Params) override;
			TCFuture<void> f_AbortReads() override;
			TCFuture<void> f_StdOut(NStr::CStrIO _Output) override;
			TCFuture<void> f_StdOutBinary(NContainer::CIOByteVector _Output) override;
			TCFuture<void> f_StdErr(NStr::CStrIO _Output) override;
			TCFuture<void> f_StdErrBinary(NContainer::CIOByteVector _Output) override;
			TCFuture<void> f_Clipboard_SetText(NStr::CStrIO _Text) override;
			TCFuture<NStr::CStrIO> f_Clipboard_GetText() override;
			TCFuture<bool> f_Cancel();
			NConcurrency::TCFuture<CU2FRegister::CResult> f_U2F_Register(CU2FRegister _Register) override;
			NConcurrency::TCFuture<CU2FAuthenticate::CResult> f_U2F_Authenticate(CU2FAuthenticate _Authenticate) override;
			TCFuture<NEncoding::CEJsonSorted> f_Request(NEncoding::CEJsonSorted _Request) override;
			TCFuture<void> f_ScreenChange(CScreenChange _ScreenChange);

			static constexpr EPriority mc_Priority = EPriority_NormalHighCPU;

		private:
			struct CCancellationSubscription
			{
				FOnCancel m_fOnCancel;
			};

			struct CScreenChangeSubscription
			{
				FOnScreenChange m_fOnScreenChange;
			};

			TCFuture<void> fp_Destroy() override;

			void fp_CreateInputActor();

			TCActorSubscriptionWithID<> fp_TrackStdInRegistration(TCActorSubscriptionWithID<> &&_Subscription);

			void fp_UpdateScreenChangeWatcher();

			NStorage::TCSharedPointer<FCommandLineRequestHandlerActorFunctor> mp_pHandleRequest;
			NEncoding::CEJsonSorted mp_Params;               // Kept only when the command has a request handler
			NStorage::TCSharedPointer<CRunLoop> mp_pRunLoop; // The run loop the command line client thread waits on while the command runs
			TCActor<NProcess::CStdInActor> mp_InputActor;
			NContainer::TCMap<NStr::CStr, CCancellationSubscription> mp_CancellationSubscriptions;
			NContainer::TCMap<NStr::CStr, CScreenChangeSubscription> mp_ScreenChangeSubscriptions;

			NContainer::TCMap<NStr::CStr, TCActorSubscriptionWithID<>> mp_StdInRegistrations; // Live input subscriptions; their presence controls whether screen notifications are available.

			COnScopeExitShared mp_ScreenChangeWatcher; // Held only while both a screen subscriber and an input registration exist.
			bool mp_bCancelled = false;
			bool mp_bClipboardSupported = false;       // As reported in CCommandLineClientInfo::m_bClipboardSupported
		};

		CCommandLineControlActor::CCommandLineControlActor
			(
				NStorage::TCSharedPointer<FCommandLineRequestHandlerActorFunctor> const &_pHandleRequest
				, NEncoding::CEJsonSorted &&_Params
				, NStorage::TCSharedPointer<CRunLoop> const &_pRunLoop
				, bool _bClipboardSupported
			)
			: mp_pHandleRequest(_pHandleRequest)
			, mp_Params(fg_Move(_Params))
			, mp_pRunLoop(_pRunLoop)
			, mp_bClipboardSupported(_bClipboardSupported)
		{
		}

		TCFuture<TCActorSubscriptionWithID<>> CCommandLineControlActor::f_RegisterForStdInBinary(FOnBinaryInput _fOnInput, NProcess::EStdInReaderFlag _Flags)
		{
			if (auto pDestroyed = fp_CheckDestroyed())
				co_return pDestroyed;

			fp_CreateInputActor();

			auto Subscription = co_await mp_InputActor(&NProcess::CStdInActor::f_RegisterForInputBinary, fg_Move(_fOnInput), _Flags, CActorDistributionManager::mc_HalfMaxMessageSize);

			co_return fp_TrackStdInRegistration(fg_Move(Subscription));
		}

		TCFuture<TCActorSubscriptionWithID<>> CCommandLineControlActor::f_RegisterForCancellation(FOnCancel _fOnCancel)
		{
			if (auto pDestroyed = fp_CheckDestroyed())
				co_return pDestroyed;

			auto SubscriptionID = NCryptography::fg_RandomID(mp_CancellationSubscriptions);

			auto &Subscription = mp_CancellationSubscriptions[SubscriptionID];

			Subscription.m_fOnCancel = fg_Move(_fOnCancel);

			if (mp_bCancelled)
				Subscription.m_fOnCancel.f_CallDiscard();

			co_return g_ActorSubscription / [this, SubscriptionID]() -> TCFuture<void>
				{
					if (auto pSubscription = mp_CancellationSubscriptions.f_FindEqual(SubscriptionID))
						co_await fg_Move(pSubscription->m_fOnCancel).f_Destroy();

					mp_CancellationSubscriptions.f_Remove(SubscriptionID);

					co_return {};
				}
			;
		}

		// Requires a live stdin registration; resize delivery stops while no reader is registered.
		TCFuture<TCActorSubscriptionWithID<>> CCommandLineControlActor::f_RegisterForScreenChange(FOnScreenChange _fOnScreenChange)
		{
			if (auto pDestroyed = fp_CheckDestroyed())
				co_return pDestroyed;

			// Windows resize records share the input queue with keystrokes. Require its existing reader so a watcher cannot consume input.
			if (mp_StdInRegistrations.f_IsEmpty())
				co_return DMibErrorInstance("Screen change notifications require a registration for standard input first");

			auto SubscriptionID = NCryptography::fg_RandomID(mp_ScreenChangeSubscriptions);
			auto Rollback = g_OnScopeExit / [&]
				{
					mp_ScreenChangeSubscriptions.f_Remove(SubscriptionID);
				}
			;

			auto &Subscription = mp_ScreenChangeSubscriptions[SubscriptionID];

			Subscription.m_fOnScreenChange = fg_Move(_fOnScreenChange);

			TCActorSubscriptionWithID<> Result = g_ActorSubscription / [this, SubscriptionID]() -> TCFuture<void>
				{
					if (auto pSubscription = mp_ScreenChangeSubscriptions.f_FindEqual(SubscriptionID))
						co_await fg_Move(pSubscription->m_fOnScreenChange).f_Destroy();

					mp_ScreenChangeSubscriptions.f_Remove(SubscriptionID);

					fp_UpdateScreenChangeWatcher();

					co_return {};
				}
			;
			fp_UpdateScreenChangeWatcher();
			Rollback.f_Clear();

			co_return Result;
		}

		TCFuture<TCActorSubscriptionWithID<>> CCommandLineControlActor::f_RegisterForStdIn(FOnInput _fOnInput, NProcess::EStdInReaderFlag _Flags)
		{
			if (auto pDestroyed = fp_CheckDestroyed())
				co_return pDestroyed;

			fp_CreateInputActor();

			auto Subscription = co_await mp_InputActor(&NProcess::CStdInActor::f_RegisterForInput, fg_Move(_fOnInput), _Flags, CActorDistributionManager::mc_HalfMaxMessageSize);

			co_return fp_TrackStdInRegistration(fg_Move(Subscription));
		}

		TCFuture<NContainer::CIOByteVector> CCommandLineControlActor::f_ReadBinary()
		{
			if (auto pDestroyed = fp_CheckDestroyed())
				co_return pDestroyed;

			fp_CreateInputActor();
			co_return co_await mp_InputActor(&NProcess::CStdInActor::f_ReadBinary);
		}

		TCFuture<NStr::CStrIO> CCommandLineControlActor::f_ReadLine()
		{
			if (auto pDestroyed = fp_CheckDestroyed())
				co_return pDestroyed;

			fp_CreateInputActor();
			co_return co_await mp_InputActor(&NProcess::CStdInActor::f_ReadLine);
		}

		TCFuture<NStr::CStrIO> CCommandLineControlActor::f_ReadPrompt(NProcess::CStdInReaderPromptParams _Params)
		{
			if (auto pDestroyed = fp_CheckDestroyed())
				co_return pDestroyed;

			fp_CreateInputActor();
			co_return co_await mp_InputActor(&NProcess::CStdInActor::f_ReadPrompt, _Params);
		}

		TCFuture<void> CCommandLineControlActor::f_AbortReads()
		{
			if (auto pDestroyed = fp_CheckDestroyed())
				co_return pDestroyed;

			fp_CreateInputActor();
			co_return co_await mp_InputActor(&NProcess::CStdInActor::f_AbortReads);
		}

		TCFuture<void> CCommandLineControlActor::f_StdOut(NStr::CStrIO _Output)
		{
			NSys::fg_ConsoleOutput(_Output);
			co_return {};
		}

		TCFuture<void> CCommandLineControlActor::f_StdOutBinary(NContainer::CIOByteVector _Output)
		{
			NSys::fg_ConsoleOutputBinary(_Output);
			co_return {};
		}

		TCFuture<void> CCommandLineControlActor::f_StdErr(NStr::CStrIO _Output)
		{
			NSys::fg_ConsoleErrorOutput(_Output);
			co_return {};
		}

		TCFuture<void> CCommandLineControlActor::f_StdErrBinary(NContainer::CIOByteVector _Output)
		{
			NSys::fg_ConsoleErrorOutputBinary(_Output);
			co_return {};
		}

		TCFuture<void> CCommandLineControlActor::f_Clipboard_SetText(NStr::CStrIO _Text)
		{
			if (auto pDestroyed = fp_CheckDestroyed())
				co_return pDestroyed;

			if (!mp_bClipboardSupported)
				co_return DMibErrorInstance("The command line client has no clipboard access");

			if (!NSys::fg_Clipboard_SetText(_Text))
				co_return DMibErrorInstance("Failed to store text in the system clipboard");

			co_return {};
		}

		TCFuture<NStr::CStrIO> CCommandLineControlActor::f_Clipboard_GetText()
		{
			if (auto pDestroyed = fp_CheckDestroyed())
				co_return pDestroyed;

			if (!mp_bClipboardSupported)
				co_return DMibErrorInstance("The command line client has no clipboard access");

			NStr::CStr Text;

			if (!NSys::fg_Clipboard_GetText(Text))
				co_return DMibErrorInstance("Failed to read text from the system clipboard");

			co_return NStr::CStrIO(fg_Move(Text));
		}

		TCFuture<bool> CCommandLineControlActor::f_Cancel()
		{
			TCFutureVector<bool> Results;

			mp_bCancelled = true;

			bool bDestroyApp = mp_CancellationSubscriptions.f_IsEmpty();

			for (auto &Subscription : mp_CancellationSubscriptions)
				Subscription.m_fOnCancel() > Results;

			for (auto &bResult : co_await fg_AllDone(Results))
			{
				if (bResult)
					bDestroyApp = true;
			}

			co_return bDestroyApp;
		}

		NConcurrency::TCFuture<ICCommandLineControl::CU2FRegister::CResult> CCommandLineControlActor::f_U2F_Register(CU2FRegister _Register)
		{
			auto Result = co_await CU2FHelpers::fs_Register
				(
					CU2FHelpers::CU2FRegister
					{
						.m_ChallengeDigest = fg_Move(_Register.m_ChallengeDigest)
						, .m_AppDigest = fg_Move(_Register.m_AppDigest)
						, .m_Prompt = fg_Move(_Register.m_Prompt)
					}
				)
			;

			co_return
				{
					.m_PublicKey = fg_Move(Result.m_PublicKey)
					, .m_KeyHandle = fg_Move(Result.m_KeyHandle)
					, .m_AttestationCertificate = fg_Move(Result.m_AttestationCertificate)
					, .m_Signature = fg_Move(Result.m_Signature)
				}
			;
		}

		NConcurrency::TCFuture<ICCommandLineControl::CU2FAuthenticate::CResult> CCommandLineControlActor::f_U2F_Authenticate(CU2FAuthenticate _Authenticate)
		{
			CU2FHelpers::CU2FAuthenticate Authenticate{.m_Prompt = _Authenticate.m_Prompt};

			for (auto &Attempt : _Authenticate.m_Attempts)
			{
				Authenticate.m_Attempts.f_Insert
					(
						{
							.m_ChallengeDigest = fg_Move(Attempt.m_ChallengeDigest)
							, .m_AppDigest = fg_Move(Attempt.m_AppDigest)
							, .m_KeyHandle = fg_Move(Attempt.m_KeyHandle)
						}
					)
				;
			}

			auto Result = co_await CU2FHelpers::fs_Authenticate(fg_Move(Authenticate));

			co_return {.m_AppDigest = Result.m_AppDigest, .m_Signature = fg_Move(Result.m_Signature)};
		}

		TCFuture<NEncoding::CEJsonSorted> CCommandLineControlActor::f_Request(NEncoding::CEJsonSorted _Request)
		{
			if (auto pDestroyed = fp_CheckDestroyed())
				co_return pDestroyed;

			if (!mp_pHandleRequest)
				co_return DMibErrorInstance("The command does not handle requests");

			co_return co_await (*mp_pHandleRequest)(mp_Params, fg_Move(_Request), mp_pRunLoop);
		}

		TCFuture<void> CCommandLineControlActor::f_ScreenChange(CScreenChange _ScreenChange)
		{
			TCFutureVector<void> Results;

			for (auto &Subscription : mp_ScreenChangeSubscriptions)
				Subscription.m_fOnScreenChange(_ScreenChange) > Results;

			co_await fg_AllDone(Results);

			co_return {};
		}

		TCFuture<void> CCommandLineControlActor::fp_Destroy()
		{
			// Stop notifications before tearing down the actor.
			mp_ScreenChangeWatcher.f_Clear();

			auto StdInRegistrations = fg_Move(mp_StdInRegistrations);
			auto CancellationSubscriptions = fg_Move(mp_CancellationSubscriptions);
			auto ScreenChangeSubscriptions = fg_Move(mp_ScreenChangeSubscriptions);

			for (auto &Registration : StdInRegistrations)
			{
				if (Registration.f_GetSubscription())
					co_await Registration.f_GetSubscription()->f_Destroy();
			}

			if (mp_InputActor)
				co_await fg_Move(mp_InputActor).f_Destroy();

			for (auto &Subscription : CancellationSubscriptions)
				co_await fg_Move(Subscription.m_fOnCancel).f_Destroy();

			for (auto &Subscription : ScreenChangeSubscriptions)
				co_await fg_Move(Subscription.m_fOnScreenChange).f_Destroy();

			co_return {};
		}

		void CCommandLineControlActor::fp_CreateInputActor()
		{
			if (!mp_InputActor)
				mp_InputActor = fg_Construct();
		}

		// Retains the input subscription and releases it when the command drops this wrapper.
		TCActorSubscriptionWithID<> CCommandLineControlActor::fp_TrackStdInRegistration(TCActorSubscriptionWithID<> &&_Subscription)
		{
			auto RegistrationID = NCryptography::fg_RandomID(mp_StdInRegistrations);
			uint32 SubscriptionID = _Subscription.f_GetID();
			auto Rollback = g_OnScopeExit / [&]
				{
					mp_StdInRegistrations.f_Remove(RegistrationID);
				}
			;

			mp_StdInRegistrations[RegistrationID] = fg_Move(_Subscription);

			TCActorSubscriptionWithID<> Wrapped = g_ActorSubscription / [this, RegistrationID]() -> TCFuture<void>
				{
					auto *pRegistration = mp_StdInRegistrations.f_FindEqual(RegistrationID);
					if (!pRegistration)
						co_return {};

					auto Registration = fg_Move(*pRegistration);
					mp_StdInRegistrations.f_Remove(RegistrationID);

					// Keep screen subscriptions dormant until the command registers another input reader.
					fp_UpdateScreenChangeWatcher();

					if (Registration.f_GetSubscription())
						co_await Registration.f_GetSubscription()->f_Destroy();

					co_return {};
				}
			;
			Wrapped.f_SetID(SubscriptionID);
			fp_UpdateScreenChangeWatcher();
			Rollback.f_Clear();

			return Wrapped;
		}

		// Binds resize delivery to a pool loop only while both input and screen subscriptions are live.
		void CCommandLineControlActor::fp_UpdateScreenChangeWatcher()
		{
			bool bWanted = !mp_ScreenChangeSubscriptions.f_IsEmpty() && !mp_StdInRegistrations.f_IsEmpty();
			if (bWanted == bool(mp_ScreenChangeWatcher))
				return;

			if (!bWanted)
			{
				mp_ScreenChangeWatcher.f_Clear();
				return;
			}

			CIoLoopCreateScope WatcherLoopScope(f_ConcurrencyManager().f_PickIoLoopBinding(mc_Priority));

			mp_ScreenChangeWatcher = NCommandLine::NPlatform::fg_Process_WaitForScreenChange
				(
					[ThisWeak = fg_ThisActorWeak(this)](NSys::CConsoleProperties const &_ConsoleProperties)
					{
						auto This = ThisWeak.f_Lock();
						if (!This)
							return;

						CScreenChange ScreenChange
							{
								.m_Width = _ConsoleProperties.m_Width
								, .m_Height = _ConsoleProperties.m_Height
								, .m_GlyphWidth = _ConsoleProperties.m_GlyphWidth
								, .m_GlyphHeight = _ConsoleProperties.m_GlyphHeight
							}
						;

						This(&CCommandLineControlActor::f_ScreenChange, ScreenChange) > fg_DirectCallActor() / [](TCAsyncResult<void> &&_Result)
							{
								if (!_Result)
									DMibConErrOut("Failed to notify screen change: {}\n", _Result.f_GetExceptionStr());
							}
						;
					}
				)
			;
		}
	}

	namespace
	{
		// Waits for the daemon to write its command line connection ticket into the command line
		// trust database before this client reads that database. On a cold first install the daemon
		// starts and writes the ticket (CommandLineTrustDatabase/ClientConnections/*.json)
		// asynchronously, while a client invocation (e.g. --trust-generate-ticket) may start and read
		// the trust database before the ticket exists. The client reads the trust database only once
		// (when constructing its trust manager), so without this wait it would build an empty trust
		// manager, never connect to the daemon, and time out waiting for the command line actor.

		TCFuture<void> fg_WaitForConnection(NStr::CStr _ClientConnectionsGlob, NStr::CStr _WatchPath, bool _bAuthenticatedUnix, fp64 _Timeout)
		{
			auto Capture = co_await g_CaptureExceptions;

			auto fHasConnection = [_ClientConnectionsGlob, _bAuthenticatedUnix]() -> bool
				{
					auto Files = NFile::CFile::fs_FindFiles(_ClientConnectionsGlob);
					if (Files.f_IsEmpty() || !_bAuthenticatedUnix)
						return !Files.f_IsEmpty();

					// When upgrading from TLS the daemon replaces its existing local connection.
					// Reading the old ticket here would leave this client waiting on a revoked connection.
					try
					{
						auto const &Path = Files.f_GetFirst();
						auto const Connection = NEncoding::CEJsonSorted::fs_FromString(NFile::CFile::fs_ReadStringFromFile(Path), Path);

						return Connection["Address"].f_String().f_StartsWith("wsa:");
					}
					catch (NException::CException const &)
					{
						return false;
					}
				}
			;

			// Fast path: the ticket is already present (warm daemon / subsequent runs).
			if (fHasConnection())
				co_return {};

			// A daemon starting for the first time creates its directory itself. A recursive watch of a parent could cover far more,
			// so wait for the directory before watching it. The waits share one time limit
			NTime::CStopwatch Stopwatch{true};
			auto fRemaining = [&]
				{
					return _Timeout - fp64(Stopwatch.f_GetTime());
				}
			;
			// A timer needs at least a millisecond
			constexpr fp64 c_MinimumWait = 0.001;
			while (!NFile::CFile::fs_FileExists(_WatchPath, NFile::EFileAttrib_Directory))
			{
				fp64 Remaining = fRemaining();
				if (Remaining < c_MinimumWait)
					co_return {};
				co_await fg_Timeout(fg_Min(fp64(0.1), Remaining));
			}

			if (fHasConnection() || fRemaining() < c_MinimumWait)
				co_return {};

			TCActor<NMib::NFile::CFileChangeNotificationActor> WatchActor = fg_ConstructActor<NMib::NFile::CFileChangeNotificationActor>();

			auto CleanupWatchActor = co_await fg_AsyncDestroy(WatchActor);

			TCPromiseFuturePair<void> Pair;

			// Watch recursively (EFileChange_All includes EFileChange_Recursive) so we are notified when the daemon creates the
			// ticket below the watched directory
			auto RegisterResult = co_await WatchActor
				(
					&NMib::NFile::CFileChangeNotificationActor::f_RegisterForChanges
					, _WatchPath
					, NMib::NFile::EFileChange_All
					, g_ActorFunctor / [fHasConnection, Promise = Pair.m_Promise, bSet = false]
					(NContainer::TCVector<NMib::NFile::CFileChangeNotification::CNotification> _Notifications) mutable -> TCFuture<void>
					{
						auto Capture = co_await g_CaptureExceptions;

						if (!bSet && fHasConnection())
						{
							bSet = true;
							Promise.f_SetResult();
						}

						co_return {};
					}
					, NMib::NFile::CFileChangeNotificationActor::CCoalesceSettings{.m_Delay = 0.0}
				)
				.f_Wrap()
			;

			if (!RegisterResult)
			{
				DMibLogWithCategory(Mib/Concurrency/App, Warning, "Failed to watch for command line connection ticket; polling for it instead: {}", RegisterResult.f_GetExceptionStr());
				while (!fHasConnection())
				{
					fp64 Remaining = fRemaining();
					if (Remaining < c_MinimumWait)
						break;
					co_await fg_Timeout(fg_Min(fp64(0.1), Remaining));
				}
				co_return {};
			}

			CActorSubscription Subscription = fg_Move(*RegisterResult);

			// Re-check after registering: the ticket may have appeared between the fast-path check
			// and the watch being established.
			if (fp64 Remaining = fRemaining(); !fHasConnection() && Remaining >= c_MinimumWait)
			{
				auto WaitResult = co_await fg_Move(Pair.m_Future).f_Timeout(Remaining, "Timed out waiting for command line connection ticket").f_Wrap();
				if (!WaitResult)
					DMibLogWithCategory(Mib/Concurrency/App, Warning, "Proceeding without command line connection ticket: {}", WaitResult.f_GetExceptionStr());
			}

			if (Subscription)
				co_await fg_Exchange(Subscription, nullptr)->f_Destroy();

			co_return {};
		}
	}

	// Runs on the thread that called f_RunCommandLine, which must be the main thread with SIGALRM not blocked, since a command
	// for an app collects the client info (CCommandLineClientInfo::fs_CollectLocal)
	uint32 CDistributedAppCommandLineClient::fp_RunCommand(void const *_pCommand, NEncoding::CEJsonSorted &&_Params)
	{
		CDistributedAppCommandLineSpecification::CInternal::CCommand const *pCommand = fg_AutoStaticCast(_pCommand);
		auto &Command = *pCommand;

		if (Command.m_pDirectRunCommand)
		{
			if (mp_fLazyPreRunDirectCommand)
				mp_fLazyPreRunDirectCommand(_Params, Command.m_Flags);

			return (*Command.m_pDirectRunCommand)(fg_Move(_Params), *this);
		}
		else if (Command.m_pActorRunCommand)
		{
			FStopApp fStopApp;
			if (mp_fLazyStartApp)
				fStopApp = mp_fLazyStartApp(_Params, Command.m_Flags);

			auto &Internal = *mp_pInternal;

			TCActor<CActorDistributionManager> DistributionManager;
			TCDistributedActor<ICCommandLine> CommandLineActor;

			auto *pRemoteCommandLine = _Params.f_GetMember("RemoteCommandLine");
			bool bRemoteCommandLine = pRemoteCommandLine && pRemoteCommandLine->f_Boolean();

			if (auto AppActor = Internal.m_AppActor.f_Lock(); AppActor && !bRemoteCommandLine)
			{
				auto InProcess = AppActor(&CDistributedAppActor::f_GetInProcessCommandLine).f_CallSync(Internal.m_pRunLoop);

				CommandLineActor = fg_Move(InProcess.m_CommandLine);
				DistributionManager = fg_Move(InProcess.m_DistributionManager);
			}

			bool bRemoteApp = !CommandLineActor;

			if (!CommandLineActor)
			{
				bool bFailIfNotRunning = (Command.m_Flags & EDistributedAppCommandFlag_FailIfNotRunning) && !bRemoteCommandLine;

				fp_Init(_Params, bFailIfNotRunning);

				DistributionManager = Internal.m_DistributionManager;

				CommandLineActor = Internal.m_CommandLineSubscription(&TCDistributedActorSingleSubscription<ICCommandLine>::f_GetActor)
					.f_Timeout(30.0, "Timed out waiting for command line actor to appear")
					.f_CallSync(Internal.m_pRunLoop)
				;
			}

			CCommandLineClientInfo ClientInfo = CCommandLineClientInfo::fs_CollectLocal(bRemoteApp);

			TCDistributedActor<CCommandLineControlActor> ControlActor = DistributionManager->f_ConstructActor<CCommandLineControlActor>
				(
					Command.m_pHandleRequest
					, Command.m_pHandleRequest ? NEncoding::CEJsonSorted(_Params) : NEncoding::CEJsonSorted()
					, Internal.m_pRunLoop
					, ClientInfo.m_bClipboardSupported
				)
			;

			CCommandLineControl CommandLineControl;
			CommandLineControl.m_ControlActor = ControlActor->f_ShareInterface<ICCommandLineControl>();

			CommandLineControl.m_CommandLineWidth = mp_CommandLineWidth;
			CommandLineControl.m_CommandLineHeight = mp_CommandLineHeight;
			CommandLineControl.m_CommandLineGlyphWidth = mp_CommandLineGlyphWidth;
			CommandLineControl.m_CommandLineGlyphHeight = mp_CommandLineGlyphHeight;
			CommandLineControl.m_AnsiFlags = mp_AnsiFlags;
			CommandLineControl.m_ClientInfo = fg_Move(ClientInfo);

			struct CState
			{
				NThread::CMutual m_ResultLock;
				TCAsyncResult<uint32> m_Result;
				bool m_bAborted = false;

				NStorage::TCSharedPointer<CRunLoop> m_pRunLoop;
			};

			NStorage::TCSharedPointer<CState> pState = fg_Construct();
			pState->m_pRunLoop = Internal.m_pRunLoop;

			CommandLineActor.f_CallActor(&ICCommandLine::f_RunCommandLine)(Command.m_Names.f_GetFirst(), fg_Move(_Params), fg_Move(CommandLineControl)).f_OnResultSet
				(
					[pState](TCAsyncResult<uint32> &&_Result)
					{
						DMibLock(pState->m_ResultLock);
						pState->m_Result = fg_Move(_Result);
						pState->m_pRunLoop->f_Wake();
					}
				)
			;

			// Bind signal delivery to a pool loop. End the scope after registration so it cannot bind the command's later I/O objects.
			COnScopeExitShared TerminationSubscription;

			{
				CIoLoopCreateScope SignalLoopScope(fg_ConcurrencyManager().f_PickIoLoopBinding(CCommandLineControlActor::mc_Priority));

				TerminationSubscription = NProcess::NPlatform::fg_Process_WaitForTermination
					(
						[pState, ControlActor]
						{
							ControlActor(&CCommandLineControlActor::f_Cancel) > fg_DirectCallActor() / [pState](TCAsyncResult<bool> &&_Result)
								{
									if (!_Result)
										DMibConErrOut("Failed to cancel: {}\n", _Result.f_GetExceptionStr());

									if (*_Result)
									{
										DMibLock(pState->m_ResultLock);
										pState->m_bAborted = true;
										pState->m_pRunLoop->f_Wake();
									}
								}
							;
						}
					)
				;
			}

			bool bStopped = false;

			TCAsyncResult<uint32> Result;
			while (true)
			{
				bool bDoneSomething = false;
				{
					DMibLock(pState->m_ResultLock);
					if (pState->m_Result.f_IsSet())
					{
						Result = pState->m_Result;
						break;
					}
					if (pState->m_bAborted)
					{
						DMibUnlock(pState->m_ResultLock);
						if (fStopApp)
						{
							bStopped = fStopApp();
							fStopApp.f_Clear();
							bDoneSomething = true;
						}

						if (!bStopped)
							break;
					}
				}
				if (!bDoneSomething)
					pState->m_pRunLoop->f_WaitOnce();
			}

			if (!Result.f_IsSet())
			{
				DMibLock(pState->m_ResultLock);
				if (!pState->m_Result.f_IsSet())
				{
					if (pState->m_bAborted)
						Result.f_SetException(DMibErrorInstance("Aborted"));
					else
						Result.f_SetException(DMibErrorInstance("No result"));
				}
				else
					Result = pState->m_Result;
			}

			fg_Move(ControlActor).f_Destroy().f_CallSync(Internal.m_pRunLoop);

			return *Result;
		}
		return 0;
	}

	// Call f_RunCommandLine on the main thread with SIGALRM not blocked: a command for an app collects the client info, which on
	// Linux reads the terminal's login record (NSys::fg_ConsoleTerminalLoginIsRemote)
	CDistributedAppCommandLineClient::CDistributedAppCommandLineClient
		(
			CDistributedAppActor_Settings const &_Settings
			, NStorage::TCSharedPointer<CDistributedAppCommandLineSpecification> const &_pCommandLineSpecification
			, NContainer::TCMap<NStr::CStr, NStr::CStr> &&_TranslateHostnames
			, NStorage::TCSharedPointer<CRunLoop> const &_pRunLoop
			, TCWeakActor<CDistributedAppActor> const &_AppActor
		)
		: NCommandLine::TCCommandLineClient<CCommandLineSpecificationDistributedAppCustomization, CDistributedAppCommandLineClient>(_pCommandLineSpecification)
		, mp_pInternal(fg_Construct())
	{
		auto &Internal = *mp_pInternal;
		Internal.m_Settings = _Settings;
		Internal.m_TranslateHostnames = fg_Move(_TranslateHostnames);
		Internal.m_pRunLoop = _pRunLoop;
		Internal.m_AppActor = _AppActor;
	}

	CDistributedAppCommandLineClient::~CDistributedAppCommandLineClient()
	{
		if (mp_pInternal)
		{
			auto &Internal = *mp_pInternal;
			if (Internal.m_CommandLineSubscription)
				Internal.m_CommandLineSubscription->f_BlockDestroy(Internal.m_pRunLoop->f_ActorDestroyLoop());
			if (Internal.m_TrustManager)
				Internal.m_TrustManager->f_BlockDestroy(Internal.m_pRunLoop->f_ActorDestroyLoop());
		}
	}

	void CDistributedAppCommandLineClient::fp_Init(NEncoding::CEJsonSorted const &_Params, bool _bFailIfNotRunning)
	{
		using namespace NStr;

		auto &Internal = *mp_pInternal;
		if (!Internal.m_bInitialized)
		{
			CDistributedActorTrustManager::COptions Options;

			Options.m_fConstructManager = [](CActorDistributionManagerInitSettings const &_Settings) -> TCActor<CActorDistributionManager>
				{
					return fg_ConstructActor<CActorDistributionManager>(_Settings);
				}
			;
			Options.m_KeySetting = Internal.m_Settings.m_KeySetting;
			Options.m_MinimumCryptoStrength = Internal.m_Settings.m_MinimumCryptoStrength;
			Options.m_ListenFlags = Internal.m_Settings.m_ListenFlags;
			Options.m_FriendlyName = Internal.m_Settings.f_GetCompositeFriendlyName() + "_CommandLine";
			Options.m_Enclave = NCryptography::fg_RandomID();
			Options.m_TranslateHostnames = Internal.m_TranslateHostnames;
			Options.m_InitialConnectionTimeout = 55.0;
			Options.m_DefaultConnectionConcurrency = -1;
			Options.m_bSupportAuthentication = false;
			Options.m_ReconnectDelay = Internal.m_Settings.m_ReconnectDelay;
			Options.m_bRetryConnectOnFailureDuringInit = !_bFailIfNotRunning;

			CStr TrustDatabase;
			CStr RemoteCommandLineHostID;
			if (auto pValue = _Params.f_GetMember("RemoteCommandLine"); pValue && pValue->f_Boolean())
			{
				TrustDatabase = Internal.m_Settings.m_RootDirectory / ("TrustDatabase.{}"_f << Internal.m_Settings.m_AppName);

				if (auto pValue = _Params.f_GetMember("RemoteCommandLineHost"))
					RemoteCommandLineHostID = pValue->f_String();
			}
			else
			{
				TrustDatabase = Internal.m_Settings.m_RootDirectory / ("CommandLineTrustDatabase.{}"_f << Internal.m_Settings.m_AppName);

				// The trust database below is read only once (when the trust manager is constructed),
				// so on a cold first install we must not read it before the daemon has written its
				// command line connection ticket. Wait (via file change notifications) for the ticket
				// to appear; best-effort, so a missing daemon still falls through after the timeout.
				// A command that fails when the app is not running does not wait: an app that has not
				// written its ticket yet counts as not running.
				if (!_bFailIfNotRunning)
				{
					bool bAuthenticatedUnix = !Internal.m_Settings.m_bTLSForLocalSockets && NNetwork::fg_IsAuthenticatedUnixSupported();
					auto BlockingActor = fg_BlockingActor();
					(
						g_Dispatch(BlockingActor) / [TrustDatabase, RootDir = Internal.m_Settings.m_RootDirectory, bAuthenticatedUnix] -> TCFuture<void>
						{
							CStr ClientConnectionsGlob = TrustDatabase / "ClientConnections/*.json";

							co_await fg_WaitForConnection(ClientConnectionsGlob, RootDir, bAuthenticatedUnix, 10.0);

							co_return {};
						}
					)
					.f_CallSync(Internal.m_pRunLoop, 60.0);
				}
			}

			Internal.m_TrustManager = fg_ConstructActor<CDistributedActorTrustManager>
				(
					fg_ConstructActor<CDistributedActorTrustManagerDatabase_JsonDirectory>(TrustDatabase)
					, fg_Move(Options)
				)
			;

			Internal.m_TrustManager(&CDistributedActorTrustManager::f_Initialize).f_CallSync(Internal.m_pRunLoop, 60.0);

			if (_bFailIfNotRunning)
			{
				// The client connections are the app's local sockets. Without retries a connection fails at once when nothing
				// listens on its socket, and an app that has never run has written no connection
				CStr NotRunningReason;
				if (Internal.m_TrustManager(&CDistributedActorTrustManager::f_EnumClientConnections).f_CallSync(Internal.m_pRunLoop).f_IsEmpty())
					NotRunningReason = fg_Format("No connection to the app in '{}'", TrustDatabase);
				else
				{
					try
					{
						Internal.m_TrustManager(&CDistributedActorTrustManager::f_WaitForInitialConnection).f_CallSync(Internal.m_pRunLoop);
					}
					catch (NNetwork::CExceptionNet const &_Exception)
					{
						NotRunningReason = fg_Format("Connecting to the app failed: {}", _Exception.f_GetErrorStr());
					}
				}

				if (NotRunningReason)
				{
					CStr NotRunningMessage = Internal.m_Settings.m_NotRunningMessage;
					if (!NotRunningMessage)
						NotRunningMessage = fg_Format("{} is not running", Internal.m_Settings.m_AppName);

					DMibError(fg_Format("{}\n\n{}", NotRunningMessage, NotRunningReason));
				}
			}
			Internal.m_DistributionManager = Internal.m_TrustManager(&CDistributedActorTrustManager::f_GetDistributionManager).f_CallSync(Internal.m_pRunLoop);
			Internal.m_CommandLineSubscription = fg_ConstructActor<TCDistributedActorSingleSubscription<ICCommandLine>>
				(
					TCDistributedActorSingleSubscription<ICCommandLine>::CFilter
					{
						.m_Namespace = "com.malterlib/Concurrency/Commandline"
						, .m_HostID = RemoteCommandLineHostID
					}
					, Internal.m_DistributionManager
				)
			;
			Internal.m_bInitialized = true;
		}
	}

	// _fMutateCommandLine adds commands that the code running the app owns, such as the daemon commands. It runs before
	// fp_FinalizeCommandLine, so the app sees the complete command line there. On Linux a command for the app collects the
	// client info, which reads the terminal's login record, so run commands on the returned client on the main thread with
	// SIGALRM not blocked
	TCFuture<CDistributedAppCommandLineClient> CDistributedAppActor::f_GetCommandLineClient(NStorage::TCSharedPointer<CRunLoop> _pRunLoop, FMutateCommandLine _fMutateCommandLine)
	{
		auto &Internal = *mp_pInternal;

		if (_fMutateCommandLine)
			co_await fg_CallSafe(fg_Move(_fMutateCommandLine), Internal.m_pCommandLineSpec, mp_Settings);

		co_await fp_FinalizeCommandLine(Internal.m_pCommandLineSpec);

		co_return CDistributedAppCommandLineClient(mp_Settings, Internal.m_pCommandLineSpec, fp_GetTranslateHostnames(), _pRunLoop, fg_ThisActor(this));
	}

	CDistributedAppCommandLineClient::CDistributedAppCommandLineClient(CDistributedAppCommandLineClient &&_Other) = default;
	CDistributedAppCommandLineClient &CDistributedAppCommandLineClient::operator = (CDistributedAppCommandLineClient &&_Other) = default;
}
