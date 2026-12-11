// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <Mib/Core/Core>
#include <Mib/Concurrency/ActorSubscription>
#include <Mib/Concurrency/ActorFunctor>
#include <Mib/Concurrency/LogError>
#include <Mib/Encoding/JsonShortcuts>

#include "Malterlib_Concurrency_DistributedAppInProcess.h"

namespace NMib::NConcurrency
{
	CDistributedAppInProcessActor::CDistributedAppInProcessActor
		(
			NWeb::NHTTP::CUrl const &_Address
			, TCActor<CDistributedActorTrustManager> const &_TrustManager
			, FOnUseTicket &&_fOnUseTicket
			, NStr::CStr const &_Description
			, bool _bDelegateTrust
		)
		: mp_Address(_Address)
		, mp_TrustManager(_TrustManager)
		, mp_fOnUseTicket(fg_Move(_fOnUseTicket))
		, mp_Description(_Description)
		, mp_bDelegateTrust(_bDelegateTrust)
	{
	}

	CDistributedAppInProcessActor::~CDistributedAppInProcessActor()
	{
	}

	auto CDistributedAppInProcessActor::f_Launch
		(
			NStr::CStr _HomeDirectory
			, NFunction::TCFunction<TCActor<CDistributedAppActor> ()> _fDistributedAppFactory
			, NContainer::TCVector<NStr::CStr> _Params
		)
		-> TCFuture<NStr::CStr>
	{
		// The running stop reads mp_DistributedApp again when its wait for f_StopApp ends, so keep the same actor there.
		if (mp_bStopping)
			co_return DMibErrorInstance(NStr::fg_Format("The in-process app '{}' is stopping", mp_Description));

		TCActor<CDistributedAppActor> DistributedApp;
		{
			auto &ThreadLocal = fg_DistributedAppThreadLocal();
			auto OldSettings = ThreadLocal.m_DefaultSettings;
			auto OldAppType = ThreadLocal.m_DefaultAppType;
			auto Cleanup = g_OnScopeExit / [&]
				{
					ThreadLocal.m_DefaultSettings = OldSettings;
					ThreadLocal.m_DefaultAppType = OldAppType;
				}
			;

			ThreadLocal.m_DefaultAppType = EDistributedAppType_InProcess;
			ThreadLocal.m_DefaultSettings.m_bSeparateDistributionManager = true;
			ThreadLocal.m_DefaultSettings.m_RootDirectory = _HomeDirectory;

			// A stop can begin before command-line setup returns, so start with the default timeout.
			mp_StopTimeout = ThreadLocal.m_DefaultSettings.m_KillHostsTimeoutOnShutdown;

			auto &InterfaceSettings = ThreadLocal.m_DefaultSettings.m_InterfaceSettings;

			DMibFastCheck(!InterfaceSettings.m_pRequestTicket);

			if (mp_bDelegateTrust)
				InterfaceSettings.m_Options = CDistributedAppActor_InterfaceSettings::EOption_DelegateTrustToAppInterface;
			else
				InterfaceSettings.m_Options = CDistributedAppActor_InterfaceSettings::EOption_None;
			InterfaceSettings.m_ServerAddress = mp_Address.f_Encode();
			*(InterfaceSettings.m_pRequestTicket = fg_Construct()) = g_ActorFunctor / [this]() -> TCFuture<CDistributedActorTrustManager::CTrustTicket>
				{
					return fp_HandleTicketRequest();
				}
			;

			{
				auto CaptureScope = co_await g_CaptureExceptions;
				mp_DistributedApp = _fDistributedAppFactory();
			}
			DistributedApp = mp_DistributedApp;
		}

		// A stop can finish during a suspension. Check the actor identity as well as mp_bStopping before continuing the launch.
		auto CheckNotStopped = co_await fg_OnResume
			(
				[this, DistributedApp]() -> NException::CExceptionPointer
				{
					if (mp_bStopping || mp_DistributedApp != DistributedApp)
						return DMibErrorInstance(NStr::fg_Format("The in-process app '{}' began shutting down or was replaced during startup", mp_Description));

					return {};
				}
			)
		;

		NEncoding::CEJsonSorted AppParams;
		{
			using namespace NStr;

			NStorage::TCSharedPointer<fp64> pKillHostsTimeout = fg_Construct(mp_StopTimeout);
			CDistributedAppCommandLineClient CommandLineClient = co_await mp_DistributedApp
				(
					&CDistributedAppActor::f_GetCommandLineClient
					, nullptr
					, [pKillHostsTimeout](NStorage::TCSharedPointer<CDistributedAppCommandLineSpecification> _pCommandLine, CDistributedAppActor_Settings _Settings) -> TCFuture<void>
					{
						*pKillHostsTimeout = _Settings.m_KillHostsTimeoutOnShutdown;

						_pCommandLine->f_GetDefaultSection().f_RegisterDirectCommand
							(
								{
									"Names"_o= _o["--daemon-run-in-app"]
									, "Description"_o= "Run as in app daemon."
								}
								, [](NEncoding::CEJsonSorted const &_Params, CDistributedAppCommandLineClient &_CommandLineClient) -> uint32
								{
									return 0;
								}
							)
						;

						co_return {};
					}
				)
			;

			// The callback captured the timeout before fp_FinalizeCommandLine, which can change the app's settings.
			mp_StopTimeout = *pKillHostsTimeout;

			NContainer::TCVector<NStr::CStr> Params{"InApp", "--daemon-run-in-app"};

			Params.f_Insert(fg_Move(_Params));

			if (auto iRunStandalone = Params.f_Contains("--daemon-run-standalone"); iRunStandalone >= 0)
				Params.f_Remove(iRunStandalone);

			CDistributedAppCommandLineSpecification::CParsedCommandLine CommandLine;
			{
				auto CaptureScope = co_await g_CaptureExceptions;
				CommandLine = CommandLineClient.f_ParseCommandLine(fg_Move(Params));
			}

			AppParams = fg_Move(CommandLine.m_Params);
		}

		NStr::CStr HostID = co_await DistributedApp(&CDistributedAppActor::f_StartApp, fg_Move(AppParams), nullptr, EDistributedAppType_InProcess);
		mp_StopTimeout = co_await DistributedApp(&CDistributedAppActor::f_GetKillHostsTimeoutOnShutdown);

		co_return fg_Move(HostID);
	}

	// Set the parent's deadline to _Seconds after _Start began. Set it before stopping or destroying the launcher.
	// Changing the deadline leaves existing waits intact.
	TCFuture<void> CDistributedAppInProcessActor::f_SetDestroyDeadline(NTime::CStopwatch _Start, fp64 _Seconds)
	{
		mp_DestroyDeadlineStart = _Start;
		mp_DestroyDeadlineSeconds = _Seconds;

		co_return {};
	}

	// Stop the app and destroy its actor. Budget the wait using the app's kill-hosts timeout or the time remaining before
	// the parent's deadline, whichever is shorter. Each timer has a one-millisecond minimum, even if the budget is exhausted.
	// The launcher warns if its call to CDistributedAppActor::f_StopApp fails or times out. The app logs stop-hook failures as errors.
	// A failed or timed-out destruction returns an error because the app may still hold resources.
	// Destruction can continue after the launcher stops waiting.
	TCFuture<void> CDistributedAppInProcessActor::f_StopApp()
	{
		// Run the stop hook once for overlapping calls. If the parent first set a deadline after shutdown began,
		// a caller joining the existing stop needs its own timer.
		if (mp_bStopping)
		{
			auto StopFuture = mp_StopWaiters.f_Insert().f_Future();
			if (mp_bStopEndsByDeadline || !mp_DestroyDeadlineStart.f_IsValid())
				co_return co_await fg_Move(StopFuture);

			// The parent's deadline may already have passed.
			fp64 TimeLeft = fg_Max(mp_DestroyDeadlineSeconds - mp_DestroyDeadlineStart.f_GetTime(), fp64(0.001));
			co_return co_await fg_Move(StopFuture).f_Timeout
				(
					TimeLeft
					, NStr::fg_Format("Timed out waiting for in-process app '{}' to shut down under the parent's shutdown deadline", mp_Description)
				)
			;
		}

		if (!mp_DistributedApp)
			co_return {};

		mp_bStopping = true;
		mp_bStopEndsByDeadline = mp_DestroyDeadlineStart.f_IsValid();
		auto StopResult = co_await fp_StopApp().f_Wrap();
		mp_bStopping = false;

		auto StopWaiters = fg_Move(mp_StopWaiters);
		for (auto &StopWaiter : StopWaiters)
			StopWaiter.f_SetResult(StopResult);

		if (!StopResult)
			co_return StopResult.f_GetException();

		co_return {};
	}

	TCFuture<void> CDistributedAppInProcessActor::fp_StopApp()
	{
		using namespace NStr;

		CLogError LogError("Malterlib/Concurrency/InProcessApp");

		NTime::CStopwatch Stopwatch{true};
		fp64 Timeout = mp_StopTimeout;
		if (mp_DestroyDeadlineStart.f_IsValid())
			Timeout = fg_Min(Timeout, mp_DestroyDeadlineSeconds - mp_DestroyDeadlineStart.f_GetTime());

		// Use five sixths of the initial budget for the stop timer, with a one-millisecond minimum.
		fp64 StopTimeout = fg_Max(Timeout - Timeout / 6.0, fp64(0.001));

		// A timeout ends the wait without cancelling the stop. A stop hook can resume while the destruction hook is running.
		// If the stop hook uses resources that destruction can release, guard its suspensions with f_CheckDestroyedOnResume.
		co_await mp_DistributedApp(&CDistributedAppActor::f_StopApp).f_Timeout(StopTimeout, "Timed out stopping in-process app '{}' (limit {} s)"_f << mp_Description << StopTimeout).f_Wrap()
			> LogError.f_Warning("Failed to stop distributed app")
		;

		// If the launcher timed out waiting for this stop, fp_Destroy may already have taken the app.
		if (!mp_DistributedApp)
			co_return DMibErrorInstance("The launcher began destroying in-process app '{}' while the stop was pending"_f << mp_Description);

		// Keep the app available to test commands until destruction begins.
		fp64 DestroyTimeout = fg_Max(Timeout - Stopwatch.f_GetTime(), fp64(0.001));
		auto DestroyResult = co_await fg_Move(mp_DistributedApp)
			.f_Destroy()
			.f_Timeout(DestroyTimeout, "Timed out destroying in-process app '{}' (limit {} s)"_f << mp_Description << DestroyTimeout)
			.f_Wrap()
		;

		if (!DestroyResult)
			co_return DestroyResult.f_GetException();

		co_return {};
	}

	TCFuture<void> CDistributedAppInProcessActor::fp_Destroy()
	{
		auto StopResult = co_await f_StopApp().f_Wrap();
		if (!StopResult)
		{
			DMibLogWithCategory(Malterlib/Concurrency/InProcessApp, Warning, "Failed to destroy distributed app: {}", StopResult.f_GetExceptionStr());

			// If we timed out joining an earlier stop, that stop may still be waiting for the app. Start destruction without waiting again.
			if (mp_DistributedApp)
				fg_Move(mp_DistributedApp).f_Destroy() > fg_LogWarning("Malterlib/Concurrency/InProcessApp", "Failed to destroy the distributed app during launcher shutdown");
		}

		co_return {};
	}

	TCFuture<CDistributedActorTrustManager::CTrustTicket> CDistributedAppInProcessActor::fp_HandleTicketRequest()
	{
		DMibLogWithCategory(Malterlib/Concurrency, Info, "Generating ticket for '{}'", mp_Description);

		NStr::CStr HandleRequestID = NCryptography::fg_RandomID(mp_HandleRequests);

		auto Ticket = co_await mp_TrustManager
			(
				&CDistributedActorTrustManager::f_GenerateConnectionTicket
				, mp_Address
				, g_ActorFunctor
				(
					g_ActorSubscription / [this, HandleRequestID]() -> TCFuture<void>
					{
						auto pHandleRequest = mp_HandleRequests.f_FindEqual(HandleRequestID);
						if (!pHandleRequest)
							co_return {};

						if (pHandleRequest->m_NotificationsSubscription)
							co_await pHandleRequest->m_NotificationsSubscription->f_Destroy();

						mp_HandleRequests.f_Remove(HandleRequestID);

						co_return {};
					}
				)
				/ [this, HandleRequestID](NStr::CStr _HostID, CCallingHostInfo _HostInfo, NContainer::CByteVector _CertificateRequest) -> TCFuture<void>
				{
					if (mp_fOnUseTicket)
						co_await mp_fOnUseTicket(_HostID, _HostInfo, _CertificateRequest);

					mp_HandleRequests.f_Remove(HandleRequestID);

					co_return {};
				}
				, nullptr
			)
			.f_Wrap()
		;

		if (!Ticket)
		{
			DMibLogWithCategory(Malterlib/Concurrency, Error, "Failed to generate ticket for '{}': {}", mp_Description, Ticket.f_GetExceptionStr());
			co_return Ticket.f_GetException();
		}

		auto &Request = mp_HandleRequests[HandleRequestID];
		Request.m_NotificationsSubscription = fg_Move(Ticket->m_NotificationsSubscription);

		DMibLogWithCategory(Malterlib/Concurrency, Info, "Sending ticket to '{}'", mp_Description);
		co_return fg_Move(Ticket->m_Ticket);
	}

#if DMibConfig_Tests_Enable
	TCFuture<NEncoding::CEJsonSorted> CDistributedAppInProcessActor::f_Test_Command(NStr::CStr _Command, NEncoding::CEJsonSorted const _Params)
	{
		if (!mp_DistributedApp)
			co_return DMibErrorInstance("No distributed app");

		co_return co_await mp_DistributedApp(&CDistributedAppActor::f_Test_Command, fg_Move(_Command), fg_Move(fg_RemoveQualifiers(_Params)));
	}

	auto CDistributedAppInProcessActor::f_RunCommandLine
		(
			CCallingHostInfo _CallingHost
			, NStr::CStr _Command
			, NEncoding::CEJsonSorted _Params
			, NStorage::TCSharedPointer<CCommandLineControl> _pCommandLine
		)
		-> TCFuture<uint32>
	{
		if (!mp_DistributedApp)
			co_return DMibErrorInstance("No distributed app");

		CCallingHostInfoScope Scope(fg_Move(_CallingHost));
		co_return co_await mp_DistributedApp(&CDistributedAppActor::f_RunCommandLine, fg_Move(_Command), fg_Move(_Params), fg_Move(_pCommandLine));
	}
#endif
}
