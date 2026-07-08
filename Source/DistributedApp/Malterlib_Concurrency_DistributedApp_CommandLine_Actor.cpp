// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <Mib/Core/Core>
#include <Mib/Concurrency/DistributedActorTrustManagerDatabases/JsonDirectory>
#include <Mib/Concurrency/ActorSubscription>

#include <Mib/Network/Sockets/AuthenticatedUnix>

#include "Malterlib_Concurrency_DistributedApp.h"
#include "Malterlib_Concurrency_DistributedApp_Internal.h"

namespace NMib::NConcurrency
{
	using namespace NStr;
	using namespace NFile;
	using namespace NStorage;
	using namespace NEncoding;
	using namespace NContainer;
	using namespace NAtomic;

	CDistributedAppActor::CCommandLine::CCommandLine(TCWeakActor<CDistributedAppActor> const &_Actor)
		: mp_Actor(_Actor)
	{
	}

	TCFuture<uint32> CDistributedAppActor::CCommandLine::f_RunCommandLine(CStr _Command, CEJsonSorted _Params, CCommandLineControl _CommandLine)
	{
		co_return co_await mp_Actor
			(
				&CDistributedAppActor::f_RunCommandLine
				, fg_Move(_Command)
				, fg_Move(_Params)
				, NStorage::TCSharedPointer<CCommandLineControl>{fg_Construct(fg_Move(_CommandLine))}
			)
		;
	}

	TCFuture<void> CDistributedAppActor::fp_CreateCommandLineTrust()
	{
		CStr CommandLineTrustPath = mp_Settings.m_RootDirectory / ("CommandLineTrustDatabase.{}"_f << mp_Settings.m_AppName);

		auto ExpectedAddress = fp_GetLocalAddress();

		bool bAlreadySetup = false;
		{
			auto BlockingActorCheckout = fg_BlockingActor();
			bAlreadySetup = co_await
				(
					g_Dispatch(BlockingActorCheckout) / [CommandLineTrustPath, ExpectedAddress]()
					{
						if (!CFile::fs_FileExists(CommandLineTrustPath))
							return false;

						auto ClientConnections = CFile::fs_FindFiles(CommandLineTrustPath + "/ClientConnections/*.json");
						if (ClientConnections.f_IsEmpty())
							return false;

						if (ClientConnections.f_GetLen() > 1)
						{
							for (auto &File : ClientConnections)
								CFile::fs_DeleteFile(File);
							return false;
						}

						CStr ClientConnectionPath = ClientConnections.f_GetFirst();

						try
						{
							CEJsonSorted const ClientConnectionData = CEJsonSorted::fs_FromString(CFile::fs_ReadStringFromFile(ClientConnectionPath), ClientConnectionPath);

							CStr CurrentAddress = ClientConnectionData["Address"].f_String();

							if (CurrentAddress == ExpectedAddress.f_Encode())
							{
								// Reusing the connection can bypass the trust manager's permission update.
								CDistributedActorTrustManagerDatabase_JsonDirectory::fs_UpdatePermissions(CommandLineTrustPath);
								return true;
							}
						}
						catch (NException::CException const &)
						{
						}

						CFile::fs_DeleteFile(ClientConnectionPath);

						return false;
					}
				)
			;
		}

		if (bAlreadySetup && mp_State.m_StateDatabase.m_Data.f_GetMember("CommandLineHostID", EJsonType_String))
			co_return {};

		TCSharedPointer<TCAtomic<bool>> pSuccessful = fg_Construct(false);

		// Remove trust database if anything went wrong during setup
		auto CleanupTrustDatabase = g_BlockingActorSubscription / [CommandLineTrustPath, pSuccessful]
			{
				if (pSuccessful->f_Load())
					return;

				if (CFile::fs_FileExists(CommandLineTrustPath))
					CFile::fs_DeleteDirectoryRecursive(CommandLineTrustPath);
			}
		;

		TCActor<ICDistributedActorTrustManagerDatabase> TrustManagerDatabase = fg_ConstructActor<CDistributedActorTrustManagerDatabase_JsonDirectory>(CommandLineTrustPath);

		CDistributedActorTrustManager::COptions Options;

		Options.m_fConstructManager = [](CActorDistributionManagerInitSettings const &_Settings)
			{
				return fg_ConstructActor<NConcurrency::CActorDistributionManager>(_Settings);
			}
		;
		Options.m_KeySetting = mp_Settings.m_KeySetting;
		Options.m_MinimumCryptoStrength = mp_Settings.m_MinimumCryptoStrength;
		Options.m_ListenFlags = mp_Settings.m_ListenFlags;
		Options.m_FriendlyName = mp_Settings.f_GetCompositeFriendlyName();
		Options.m_Enclave = CStr();
		Options.m_TranslateHostnames = fp_GetTranslateHostnames();
		Options.m_DefaultConnectionConcurrency = 1;
		Options.m_ReconnectDelay = mp_Settings.m_ReconnectDelay;

		TCActor<CDistributedActorTrustManager> TrustManager = fg_ConstructActor<CDistributedActorTrustManager>(fg_Move(TrustManagerDatabase), fg_Move(Options));
		TrustManagerDatabase.f_Clear();

		auto CleanupTrustManager = g_ActorSubscription / [TrustManager]() mutable -> TCFuture<void>
			{
				co_await fg_Move(TrustManager).f_Destroy();
				co_return {};
			}
		;

		CStr HostID = co_await TrustManager(&CDistributedActorTrustManager::f_Initialize);

		if (co_await mp_State.m_TrustManager(&CDistributedActorTrustManager::f_HasClient, HostID))
			co_await mp_State.m_TrustManager(&CDistributedActorTrustManager::f_RemoveClient, HostID);

		CDistributedActorTrustManager_Address LocalListenAddress;
		LocalListenAddress.m_URL = fp_GetLocalAddress();

		auto TrustTicket = co_await mp_State.m_TrustManager(&CDistributedActorTrustManager::f_GenerateConnectionTicket, LocalListenAddress, nullptr, nullptr);

		co_await TrustManager(&CDistributedActorTrustManager::f_AddClientConnection, TrustTicket.m_Ticket, 60.0, -1, 0);
		*pSuccessful = true;

		auto &Setting = mp_State.m_StateDatabase.m_Data["CommandLineHostID"];
		if (!Setting.f_IsString() || Setting.f_String() != HostID)
		{
			mp_State.m_StateDatabase.m_Data["CommandLineHostID"] = HostID;
			co_await (mp_State.m_StateDatabase.f_Save() % "Failed to save state database");
		}

		co_await CleanupTrustManager->f_Destroy();

		co_return {};
	}

	TCFuture<void> CDistributedAppActor::fp_RemoveCommandLineListen()
	{
		CDistributedActorTrustManager_Address ListenAddresses[2];
		ListenAddresses[0].m_URL = fp_GetLocalAddressForTransport(true);
		ListenAddresses[1].m_URL = fp_GetLocalAddressForTransport(false);

		auto Listens = co_await mp_State.m_TrustManager(&CDistributedActorTrustManager::f_EnumListens);

		for (auto &ListenAddress : ListenAddresses)
		{
			if (Listens.f_FindEqual(ListenAddress))
				co_await mp_State.m_TrustManager(&CDistributedActorTrustManager::f_RemoveListen, ListenAddress);
		}

		co_return {};
	}

	TCFuture<void> CDistributedAppActor::fp_SetupCommandLineListen()
	{
		bool bAuthenticatedUnix = fp_UseAuthenticatedUnixForLocalSockets();

		CDistributedActorTrustManager_Address LocalListenAddress;
		LocalListenAddress.m_URL = fp_GetLocalAddressForTransport(bAuthenticatedUnix);

		CStr Scheme = LocalListenAddress.m_URL.f_GetScheme();
		// Record the URL when the resolved socket directory differs from the configured root as text.
		// The record lets startup recognize a listener even if a different spelling of the root changes the directory hash.
		bool bSocketOutsideRoot
			= CFile::fs_GetPath(mp_Settings.f_GetLocalSocketFileName(bAuthenticatedUnix ? ELocalSocketFlag::mc_AuthenticatedUnix : ELocalSocketFlag::mc_None, {}))
			!= mp_Settings.m_RootDirectory
		;

		// Keep the pending window until the trust database contains the listener. A retry uses the window only if it still needs to add the listener.
		// Instances sharing the root save the entire state file independently, so one can overwrite another's changes.
		auto fUpdateStateForSavedListen = [&]() -> bool
			{
				auto &StateData = mp_State.m_StateDatabase.m_Data;
				bool bChanged = false;

				if (auto *pSendWindows = StateData.f_GetMember(gc_RelocatedCommandLineListenSendWindow))
				{
					if (!pSendWindows->f_IsObject())
					{
						StateData.f_RemoveMember(gc_RelocatedCommandLineListenSendWindow);
						bChanged = true;
					}
					else if (pSendWindows->f_RemoveMember(Scheme))
					{
						if (pSendWindows->f_Object().f_IsEmpty())
							StateData.f_RemoveMember(gc_RelocatedCommandLineListenSendWindow);

						bChanged = true;
					}
				}

				if (bSocketOutsideRoot)
				{
					CStr Address = LocalListenAddress.m_URL.f_Encode();
					auto &OutsideRoot = StateData[gc_CommandLineListenOutsideRoot];
					if (!OutsideRoot.f_IsObject())
						OutsideRoot = EJsonType_Object;

					auto const *pRecorded = OutsideRoot.f_GetMember(Scheme, EJsonType_String);
					if (!pRecorded || pRecorded->f_String() != Address)
					{
						OutsideRoot[Scheme] = Address;
						bChanged = true;
					}
				}

				return bChanged;
			}
		;

		auto CurrentPrimary = co_await mp_State.m_TrustManager(&CDistributedActorTrustManager::f_GetPrimaryListen);

		// Removing a primary listen clears the primary, so equality guarantees the listen exists.
		if (CurrentPrimary && *CurrentPrimary == LocalListenAddress)
		{
			if (fUpdateStateForSavedListen())
				co_await (mp_State.m_StateDatabase.f_Save() % "Failed to save state database");

			co_return {};
		}

		// A listen registered under the other transport keeps serving clients that still use it and
		// is left in place; it only loses the primary role
		CDistributedActorTrustManager_Address AlternateListenAddress;
		AlternateListenAddress.m_URL = fp_GetLocalAddressForTransport(!bAuthenticatedUnix);

		auto Listens = co_await mp_State.m_TrustManager(&CDistributedActorTrustManager::f_EnumListens);

		// Listen commands cannot run until trust setup finishes, so the primary stays stable across these suspensions.
		bool bTakePrimary = !CurrentPrimary || *CurrentPrimary == AlternateListenAddress;

		// Another instance can add the listener after we list the saved addresses. A duplicate can fail this startup, but the next start can reuse the saved listener.
		if (!Listens.f_FindEqual(LocalListenAddress))
		{
			uint64 SendWindowBytes = 0;
			if (auto *pSendWindows = mp_State.m_StateDatabase.m_Data.f_GetMember(gc_RelocatedCommandLineListenSendWindow, EJsonType_Object))
			{
				if (auto *pSendWindow = pSendWindows->f_GetMember(Scheme, EJsonType_Integer))
					SendWindowBytes = uint64(pSendWindow->f_Integer());
			}

			co_await mp_State.m_TrustManager(&CDistributedActorTrustManager::f_AddListen, LocalListenAddress, SendWindowBytes);
		}

		if (fUpdateStateForSavedListen())
			co_await (mp_State.m_StateDatabase.f_Save() % "Failed to save state database");

		if (bTakePrimary)
			co_await mp_State.m_TrustManager(&CDistributedActorTrustManager::f_SetPrimaryListen, LocalListenAddress);

		co_return {};
	}

	TCFuture<void> CDistributedAppActor::fp_PublishCommandLine()
	{
		auto &Internal = *mp_pInternal;

		Internal.m_CommandLine = mp_State.m_DistributionManager->f_ConstructActor<CCommandLine>(fg_ThisActor(this));

		if (mp_Settings.m_bInProcessCommandLineOnly)
		{
			DMibLogWithCategory(Mib/Concurrency/App, Debug, "Command line actor constructed for in process use, skipping publication");
			co_return {};
		}

		DMibLogWithCategory(Mib/Concurrency/App, Debug, "Publishing command line actor");

		Internal.m_CommandLinePublication = co_await Internal.m_CommandLine->f_Publish<ICCommandLine>("com.malterlib/Concurrency/Commandline", 0.0);
		DMibLogWithCategory(Mib/Concurrency/App, Debug, "Command line published");

		co_return {};
	}

	// Returns empty actors until the app has started and constructed its command line. A client in this process calls it directly
	// instead of connecting to the app's listener.
	TCFuture<CDistributedAppActor::CInProcessCommandLine> CDistributedAppActor::f_GetInProcessCommandLine()
	{
		auto &Internal = *mp_pInternal;

		if (!Internal.m_CommandLine)
			co_return CInProcessCommandLine{};

		co_return CInProcessCommandLine
			{
				.m_CommandLine = Internal.m_CommandLine->f_ShareInterface<ICCommandLine>().f_GetActor()
				, .m_DistributionManager = mp_State.m_DistributionManager
			}
		;
	}

	TCFuture<void> CDistributedAppActor::fp_SetupCommandLineTrust()
	{
		auto &Internal = *mp_pInternal;

		if (mp_Settings.m_bInProcessCommandLineOnly)
		{
			DMibLogWithCategory(Mib/Concurrency/App, Debug, "Command line is in process only, removing any local command line listen");

			// Persisted listener addresses reopen at startup; remove them when enabling in-process-only operation.
			co_await fp_RemoveCommandLineListen();

			co_return {};
		}

		DMibLogWithCategory(Mib/Concurrency/App, Debug, "Setting up command line trust");

		co_await fp_SetupCommandLineListen();
		co_await fp_CreateCommandLineTrust();
		if (Internal.m_AppType != EDistributedAppType_ForceLocalConfigureRemoteCommandLine)
			co_await fp_SetupRemoteCommandLine();

		if (auto pCommandLineHost = mp_State.m_StateDatabase.m_Data.f_GetMember("CommandLineHostID", EJsonType_String))
			mp_State.m_CommandLineHostID = pCommandLineHost->f_String();

		DMibLogWithCategory(Mib/Concurrency/App, Debug, "Finished setting up command line trust");

		co_return {};
	}

	bool CDistributedAppActor::fp_HasCommandLineAccess(CStr const &_HostID)
	{
		// A command from this process runs with the app's own host, see f_RunCommandLine
		return _HostID == mp_State.m_HostID || _HostID == mp_State.m_CommandLineHostID;
	}

	TCFuture<void> CDistributedAppActor::fp_SetupRemoteCommandLine()
	{
		co_await mp_State.m_TrustManager(&CDistributedActorTrustManager::f_RegisterPermissions, TCSet<CStr>{gc_Str<"DistributedApp/RunCommandLine">});

		auto &Internal = *mp_pInternal;

		TCVector<CStr> SubscribePermissions;
		SubscribePermissions.f_Insert("DistributedApp/RunCommandLine");

		Internal.m_Permissions = co_await mp_State.m_TrustManager(&CDistributedActorTrustManager::f_SubscribeToPermissions, fg_Move(SubscribePermissions), fg_ThisActor(this));

		co_return {};
	}
}
