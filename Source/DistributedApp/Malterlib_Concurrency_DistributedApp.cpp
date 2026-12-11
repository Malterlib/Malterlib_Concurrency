// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <Mib/Core/Core>
#include <Mib/Process/Platform>
#include <Mib/Concurrency/DistributedActorTrustManagerDatabases/JsonDirectory>
#include <Mib/Concurrency/DistributedAppInterface>
#include <Mib/Concurrency/LocalHostIdentity>
#include <Mib/Concurrency/LogError>
#include <Mib/Network/Socket>
#include <Mib/Network/Sockets/AuthenticatedUnix>
#include <Mib/Log/AnsiLogger>

#include "Malterlib_Concurrency_DistributedApp.h"
#include "Malterlib_Concurrency_DistributedApp_Internal.h"
#include "Malterlib_Concurrency_DistributedApp_Private.h"
#include "Malterlib_Concurrency_DistributedApp_LogDestination.h"
#include <Mib/Process/Platform>

namespace NMib::NConcurrency
{
	using namespace NEncoding;
	using namespace NFile;
	using namespace NStr;
	using namespace NContainer;
	using namespace NStorage;
	using namespace NNetwork;
	using namespace NCryptography;

	namespace
	{
		// NOLINTNEXTLINE(malterlib-coroutine-reference-parameter): resumes on the owning actor, and f_Load checks that the database still exists
		TCFuture<void> fg_LoadStartupDatabase(CSimpleJsonDatabase *_pDatabase, NStorage::TCSharedPointer<CBlockingActorCheckout> _pCheckout)
		{
			co_await _pDatabase->f_Load(*_pCheckout);

			co_return {};
		}
	}

	namespace NPrivate
	{
		CSubSystem_Concurrency_DistributedApp::CSubSystem_Concurrency_DistributedApp()
		{
			fg_DistributedActorSubSystem();
		}

		CSubSystem_Concurrency_DistributedApp::~CSubSystem_Concurrency_DistributedApp()
		{
		}

		constinit TCSubSystem<CSubSystem_Concurrency_DistributedApp, ESubSystemDestruction_BeforeMemoryManager> g_MalterlibSubSystem_Concurrency_DistributedApp = {DAggregateInit};

		CSubSystem_Concurrency_DistributedApp &fg_DistributedAppSubSystem()
		{
			return *g_MalterlibSubSystem_Concurrency_DistributedApp;
		}
	}

	CDistributedAppThreadLocal &fg_DistributedAppThreadLocal()
	{
		return *(*NPrivate::g_MalterlibSubSystem_Concurrency_DistributedApp).m_ThreadLocal;
	}

	CDistributedAppState::~CDistributedAppState() = default;

	namespace
	{
		NStr::CStr fg_ResolveConfigDatabaseFileName(CDistributedAppActor_Settings const &_Settings)
		{
			NStr::CStr YamlFileName = _Settings.m_RootDirectory / ("{}Config.yaml"_f << _Settings.m_AppName);
			if (NFile::CFile::fs_FileExists(YamlFileName))
				return YamlFileName;

			return _Settings.m_RootDirectory / ("{}Config.json"_f << _Settings.m_AppName);
		}
	}

	CDistributedAppState::CDistributedAppState(CDistributedAppActor_Settings const &_Settings)
		: m_StateDatabase(_Settings.m_RootDirectory / ("{}State.json"_f << _Settings.m_AppName))
		, m_ConfigDatabase(fg_ResolveConfigDatabaseFileName(_Settings))
		, m_RootDirectory(_Settings.m_RootDirectory)
	{
	}

	CDistributedAppState::CDistributedAppState(CDistributedAppState const &_Other) = default;
	CDistributedAppState::CDistributedAppState(CDistributedAppState &&_Other) = default;

	CDistributedAppState &CDistributedAppState::operator = (CDistributedAppState const &_Other) = default;
	CDistributedAppState &CDistributedAppState::operator = (CDistributedAppState &&_Other) = default;

	CDistributedAppActor::CInternal::CInternal() = default;
	CDistributedAppActor::CInternal::~CInternal() = default;

	CDistributedAppActor::CDistributedAppActor(CDistributedAppActor_Settings const &_Settings)
		: mp_State(_Settings, *this)
		, mp_Settings(_Settings)
		, mp_pInternal(fg_Construct())
	{
		auto &Internal = *mp_pInternal;

		// Queue database loads before the potentially slow name service on one blocking actor.
		// In-process-only commands defer identity lookup until a peer needs it.
		NStorage::TCSharedPointer<CBlockingActorCheckout> pStartupBlockingActor = fg_Construct(fg_BlockingActor());
		Internal.m_ConfigLoad = fg_LoadStartupDatabase(&mp_State.m_ConfigDatabase, pStartupBlockingActor);
		Internal.m_StateLoad = fg_LoadStartupDatabase(&mp_State.m_StateDatabase, pStartupBlockingActor);
		if (!_Settings.m_bInProcessCommandLineOnly)
			fg_PrefetchLocalHostIdentity(pStartupBlockingActor);

		mp_State.m_LocalAddress = fp_GetLocalAddress();

		if (Internal.m_AppType != EDistributedAppType_InProcess)
		{
			fg_GetSys()->f_SetDefaultLogFileName(fg_Format("{}.log", _Settings.m_AppName));
			Internal.m_CurrentLogDirectory = _Settings.m_RootDirectory + "/Log";
			fg_GetSys()->f_SetDefaultLogFileDirectory(Internal.m_CurrentLogDirectory);
		}

		fp_MakeActive();
	}

	CDistributedAppActor::~CDistributedAppActor() = default;

#if DMibEnableSafeCheck > 0
	void CDistributedAppActor::fp_CheckDestroy()
	{
		auto &Internal = *mp_pInternal;

		// Did you forget to call CDistributedAppActor::fp_Destroy in your derived class?:
		// co_await CDistributedAppActor::fp_Destroy();
		DMibFastCheck(Internal.m_bDestroyCalled);
	}
#endif

	CFutureCoroutineContextOnResumeScopeAwaiter CDistributedAppActor::fp_CheckStoppedOrDestroyedOnResume() const
	{
		return fg_OnResume
			(
				[this]() -> NException::CExceptionPointer
				{
					if (f_IsDestroyed() || mp_State.m_bStoppingApp)
						return DMibImpExceptionInstance(CExceptionActorIsBeingDestroyed, "Shutting down");

					return {};
				}
			)
		;
	}

	TCFuture<void> CDistributedAppActor::fp_AuditToDistributedLogger(CDistributedAppAuditParams _AuditParams)
	{
		auto &Internal = *mp_pInternal;

		auto OnResume = co_await fg_OnResume
			(
				[&]() -> NException::CExceptionPointer
				{
					if (Internal.m_bAuditLogsDestroyed)
						return DMibErrorInstance("Shutting down");
					return {};
				}
			)
		;

		auto pCanDestroy = Internal.m_pCanDestroyAuditLogs;

		if (!Internal.m_AuditLogReporter)
		{
			auto InitSequenceSubscription = co_await Internal.m_AuditLogReporterInitSequencer.f_Sequence();

			if (!Internal.m_AuditLogReporter)
				Internal.m_AuditLogReporter = co_await f_OpenDefaultLogReporter();
		}

		DMibCheck(Internal.m_AuditLogReporter);
		DMibCheck(Internal.m_AuditLogReporter->m_fReportEntries);

		NContainer::TCVector<CDistributedAppLogReporter::CLogEntry> LogEntries;

		auto &LogEntry = LogEntries.f_Insert();
		auto &Data = LogEntry.m_Data;
		Data.f_SetFromLogSeverity(_AuditParams.m_Severity);
		Data.m_Flags |= CDistributedAppLogReporter::ELogEntryFlag_Audit;
#if (DMibSysLogSeverities) != 0
		// Audit records reach the distributed log without the logger, so they get its text filter here
		Data.m_Message = fg_GetSys()->f_GetLogger().f_FilterText(_AuditParams.m_Message);
#else
		Data.m_Message = fg_Move(_AuditParams.m_Message);
#endif

		if (_AuditParams.m_Category)
			Data.m_Categories.f_Insert(fg_Move(_AuditParams.m_Category));

		Data.m_Metadata["ClaimedUserID"] = _AuditParams.m_CallingHostInfo.f_GetClaimedUserID();
		Data.m_Metadata["ClaimedUserName"] = _AuditParams.m_CallingHostInfo.f_GetClaimedUserName();
		Data.m_Metadata["RealHostID"] = _AuditParams.m_CallingHostInfo.f_GetRealHostID();
		Data.m_Metadata["FriendlyHostName"] = _AuditParams.m_CallingHostInfo.f_GetHostInfo().m_FriendlyName;
		Data.m_Metadata["UniqueHostID"] = _AuditParams.m_CallingHostInfo.f_GetUniqueHostID();

		if (auto pAccessDenied = _AuditParams.m_ExtraData.f_TryGet<EDistributedAppAuditType_AccessDenied>())
		{
			Data.m_Metadata["Type"] = "AccessDenied";
			auto &AccessDenied = Data.m_Metadata["AccessDenied"].f_Array();
			for (auto &PermissionSet : pAccessDenied->m_Permissions)
			{
				TCVector<CEJsonSorted> Array;
				for (auto &Permission : PermissionSet)
					Array.f_Insert(Permission);

				AccessDenied.f_Insert(CEJsonSorted(fg_Move(Array)));
			}
		}
		else
			Data.m_Metadata["Type"] = "Normal";

		if (!Internal.m_AuditLogReporter->m_fReportEntries)
			co_return DMibErrorInstance("Invalid report functor");

		co_await Internal.m_AuditLogReporter->m_fReportEntries(fg_Move(LogEntries));

		co_return {};
	}

	void CDistributedAppActor::fs_LogAudit(CDistributedAppAuditParams const &_AuditParams, CStr const &_DefaultCategory)
	{
#if (DMibSysLogSeverities) != 0
		CStr Category = _AuditParams.m_Category;
		if (Category.f_IsEmpty())
			Category = _DefaultCategory;

		NMib::NLog::CSysLogCatScope Scope(NMib::fg_GetSys()->f_GetLogger(), Category);
		CStr UserID = _AuditParams.m_CallingHostInfo.f_GetClaimedUserID();
		CStr UserName = _AuditParams.m_CallingHostInfo.f_GetClaimedUserName();
		CStr Message = _AuditParams.m_Message;

		if (auto *pAccessDenied = _AuditParams.m_ExtraData.f_TryGet<EDistributedAppAuditType_AccessDenied>(); pAccessDenied && !pAccessDenied->m_Permissions.f_IsEmpty())
		{
			TCVector<CStr> PermissionSets;
			for (auto &Set : pAccessDenied->m_Permissions)
				PermissionSets.f_Insert("({})"_f << CStr::fs_Join(Set, " or "));

			if (PermissionSets.f_GetLen() == 1)
				Message += " {}"_f << PermissionSets[0];
			else
				Message += " ({})"_f << CStr::fs_Join(PermissionSets, " and ");
		}

		auto &HostInfo = _AuditParams.m_CallingHostInfo.f_GetHostInfo();

		if (UserName || UserID)
			NMib::NLog::fg_SysLog(DLogLocTag, _AuditParams.m_Severity, "<{}, {} [{}]> {}", HostInfo, UserID, UserName, Message);
		else if (!HostInfo.f_IsEmpty())
			NMib::NLog::fg_SysLog(DLogLocTag, _AuditParams.m_Severity, "<{}> {}", HostInfo, Message);
		else
			NMib::NLog::fg_SysLog(DLogLocTag, _AuditParams.m_Severity, "{}", Message);
#endif
	}

	void CDistributedAppActor::f_Audit(CDistributedAppAuditParams &&_AuditParams)
	{
		auto &Internal = *mp_pInternal;

		{
			DMibLogOperation(DisableDistributedLogReporter); // We already report audit logs separately
			CDistributedAppActor::fs_LogAudit(_AuditParams, mp_Settings.m_AuditCategory);
		}

#if (DMibSysLogSeverities) != 0
		switch (Internal.m_AppType)
		{
		case EDistributedAppType_InProcess:
		case EDistributedAppType_Daemon:
		case EDistributedAppType_Local:
		case EDistributedAppType_ForceLocal:
		case EDistributedAppType_ForceLocalConfigureRemoteCommandLine:
			{
				fp_AuditToDistributedLogger(fg_Move(_AuditParams)) > [](TCAsyncResult<void> &&_Result)
					{
						if (!_Result)
						{
							DMibLogOperation(DisableDistributedLogReporter); // Prevent generating another error
							DMibLogWithCategory(Mib/Concurrency/App, Error, "Failed to log audit message: {}", _Result.f_GetExceptionStr());
						}
					}
				;
			}
			break;
		case EDistributedAppType_CommandLine:
		case EDistributedAppType_DirectCommandLine:
			break;
		case EDistributedAppType_Unknown:
		case EDistributedAppType_Unchanged:
			DMibNeverGetHere;
			break;
		}
#else
		(void)Internal;
#endif
	}

	CCallingHostInfoScope CDistributedAppActor::fp_PopulateCurrentHostInfoIfMissing(CStr const &_Description)
	{
		auto CurrentCallingHostInfo = fg_GetCallingHostInfo();
		CStr FriendlyName;

		if (CurrentCallingHostInfo.f_GetRealHostID().f_IsEmpty())
		{
			// Without the user and computer when nothing has looked them up yet, as in-process-only apps defer the lookup
			CStr LocalName = mp_Settings.m_AppName;
			if (!mp_Settings.m_FriendlyName.f_IsEmpty())
				LocalName = mp_Settings.f_GetCompositeFriendlyName();
			else if (auto Identity = fg_GetLocalHostIdentityIfResolved())
				LocalName = mp_Settings.f_GetCompositeFriendlyName(*Identity);

			if (_Description.f_IsEmpty())
				FriendlyName = fg_Format("{} (Local)", LocalName);
			else
				FriendlyName = fg_Format("{} (Local {})", LocalName, _Description);
		}
		else
		{
			if (!_Description.f_IsEmpty())
				FriendlyName = fg_Format("{} ({})", CurrentCallingHostInfo.f_GetHostInfo().m_FriendlyName, _Description);
			else
				FriendlyName = CurrentCallingHostInfo.f_GetHostInfo().m_FriendlyName;
		}

		return CCallingHostInfoScope
			{
				CCallingHostInfo
				{
					CurrentCallingHostInfo.f_GetDistributionManager() ? CurrentCallingHostInfo.f_GetDistributionManager() : mp_State.m_DistributionManager
					, CurrentCallingHostInfo.f_GetAuthenticationHandler()
					, CurrentCallingHostInfo.f_GetUniqueHostID()
					, CurrentCallingHostInfo.f_GetRealHostID().f_IsEmpty()
					? CHostInfo(mp_State.m_HostID, FriendlyName)
					: CHostInfo(CurrentCallingHostInfo.f_GetHostInfo().m_HostID, FriendlyName)
					, CurrentCallingHostInfo.f_LastExecutionID()
					, CurrentCallingHostInfo.f_GetProtocolVersion()
					, CurrentCallingHostInfo.f_GetClaimedUserID()
					, CurrentCallingHostInfo.f_GetClaimedUserName()
					, CurrentCallingHostInfo.f_GetHost()
					, CurrentCallingHostInfo.f_GetCallPriority()
				}
			}
		;
	}

	NStr::CStr CDistributedAppActor::fp_GetLocalHostname(ELocalSocketFlag _Flags) const
	{
		return mp_Settings.f_GetLocalSocketHostname(_Flags);
	}

	bool CDistributedAppActor::fp_UseAuthenticatedUnixForLocalSockets() const
	{
		// Persisted wsa listens validate support separately during trust-manager initialization.
		return !mp_Settings.m_bTLSForLocalSockets && NNetwork::fg_IsAuthenticatedUnixSupported();
	}

	NWeb::NHTTP::CUrl CDistributedAppActor::fp_GetLocalAddress() const
	{
		return fp_GetLocalAddressForTransport(fp_UseAuthenticatedUnixForLocalSockets());
	}

	NWeb::NHTTP::CUrl CDistributedAppActor::fp_GetLocalAddressForTransport(bool _bAuthenticatedUnix) const
	{
		// Include .wsa before the socket-name length check and hashed fallback.
		auto Flags = _bAuthenticatedUnix ? ELocalSocketFlag::mc_AuthenticatedUnix : ELocalSocketFlag::mc_None;
		return CDistributedAppActor_Settings::fs_GetLocalSocketURL(fp_GetLocalHostname(Flags), Flags);
	}

	// The trust manager runs the returned callback before opening saved listens. Only listens with the UNIX(666): host prefix reach the app's filesystem check.
	CDistributedActorTrustManager::FListensToRemove CDistributedAppActor::fp_GetListensToRemove()
	{
		return [LocalAddress = mp_State.m_LocalAddress, bInProcessCommandLineOnly = mp_Settings.m_bInProcessCommandLineOnly, AppActor = TCWeakActor<CDistributedAppActor>(fg_ThisActor(this))]
			(NContainer::TCMap<CDistributedActorTrustManager_Address, ICDistributedActorTrustManagerDatabase::CListenConfig> const &_ListenConfigs)
			-> TCFuture<NContainer::TCVector<CDistributedActorTrustManager_Address>>
			{
				NContainer::TCMap<CDistributedActorTrustManager_Address, ICDistributedActorTrustManagerDatabase::CListenConfig> Candidates;
				for (auto &ListenConfig : _ListenConfigs)
				{
					auto &Address = _ListenConfigs.fs_GetKey(ListenConfig);
					if (Address.m_URL == LocalAddress && !bInProcessCommandLineOnly)
						continue;

					if (!CDistributedAppActor_Settings::fs_IsLocalSocketHostname(Address.m_URL.f_GetHost()))
						continue;

					Candidates[Address] = ListenConfig;
				}

				if (Candidates.f_IsEmpty())
					return NContainer::TCVector<CDistributedActorTrustManager_Address>();

				auto App = AppActor.f_Lock();
				if (!App)
					return DMibErrorInstance("Distributed app destroyed");

				return App.f_Bind<&CDistributedAppActor::fp_FindUnusedLocalListens>(fg_Move(Candidates)).f_Call();
			}
		;
	}

	// Returns addresses from _Candidates that match this root's command line listens at earlier socket paths. In-process-only mode also includes current paths.
	// Saves one nonzero send window per URL scheme in app state for command line setup to use when adding the replacement.
	auto CDistributedAppActor::fp_FindUnusedLocalListens(NContainer::TCMap<CDistributedActorTrustManager_Address, ICDistributedActorTrustManagerDatabase::CListenConfig> _Candidates)
		-> TCFuture<NContainer::TCVector<CDistributedActorTrustManager_Address>>
	{
		auto &Internal = *mp_pInternal;

		// The destroy of the app takes the pending state load, after which the state database can't be read or saved here
		auto CheckDestroy = co_await f_CheckDestroyedOnResume();

		CDistributedActorTrustManager_Address CurrentAddresses[2];
		for (bool bAuthenticatedUnix : {false, true})
		{
			CurrentAddresses[bAuthenticatedUnix].m_URL = fp_GetLocalAddressForTransport(bAuthenticatedUnix);
			if (!mp_Settings.m_bInProcessCommandLineOnly)
				_Candidates.f_Remove(CurrentAddresses[bAuthenticatedUnix]);
		}

		if (_Candidates.f_IsEmpty())
			co_return {};

		using CListenConfigs = NContainer::TCMap<CDistributedActorTrustManager_Address, ICDistributedActorTrustManagerDatabase::CListenConfig>;

		struct CUnusedListens
		{
			CListenConfigs m_OfRoot;
			CListenConfigs m_ElsewhereWithSocketName; // These listens match the command line socket name and URL form, but their directories have not been identified as this root's.
		};

		// Comparing directory identities requires blocking filesystem calls.
		auto BlockingActorCheckout = fg_BlockingActor();
		auto [ListensOfRoot, ListensElsewhere] = co_await
			(
				g_Dispatch(BlockingActorCheckout) / [Settings = mp_Settings, Candidates = fg_Move(_Candidates)]() -> CUnusedListens
				{
					CUnusedListens UnusedListens;
					for (bool bAuthenticatedUnix : {false, true})
					{
						auto Flags = bAuthenticatedUnix ? ELocalSocketFlag::mc_AuthenticatedUnix : ELocalSocketFlag::mc_None;
						CStr SocketName = CFile::fs_GetFile(Settings.f_GetLocalSocketFileName(Flags, {}));

						for (auto &ListenConfig : Candidates)
						{
							auto &Address = Candidates.fs_GetKey(ListenConfig);

							// To keep each other's base listens, instances sharing a root must resolve their base sockets to the same URLs. Startup treats
							// recognized listens at other URLs as stale. A long enclave name can force a different directory and make live instances remove
							// each other's base listens.
							if (Settings.f_IsLocalSocketListenOfRoot(Address.m_URL, Flags))
								UnusedListens.m_OfRoot[Address] = ListenConfig;
							else if
							(
								CFile::fs_GetFile(Address.m_URL.f_GetHost()) == SocketName
								&& Address.m_URL == CDistributedAppActor_Settings::fs_GetLocalSocketURL(Address.m_URL.f_GetHost(), Flags)
							)
							{
								UnusedListens.m_ElsewhereWithSocketName[Address] = ListenConfig;
							}
						}
					}

					return UnusedListens;
				}
				% "Failed to find local listens left at an earlier socket location"
			)
		;

		// For the remaining candidates, a directory hash from another spelling of this root is indistinguishable from a hash of another root.
		// Remove a candidate only if its URL matches the record for its scheme in app state. If an upgrade changes the root spelling and the previous
		// version did not record the URL, an unidentified listen remains in place.
		if (!ListensElsewhere.f_IsEmpty())
		{
			if (Internal.m_StateLoad.f_IsValid())
				co_await fg_Move(Internal.m_StateLoad);

			if (auto const *pOutsideRoot = mp_State.m_StateDatabase.m_Data.f_GetMember(gc_CommandLineListenOutsideRoot, EJsonType_Object))
			{
				for (auto &ListenConfig : ListensElsewhere)
				{
					auto &Address = ListensElsewhere.fs_GetKey(ListenConfig);
					auto const *pRecorded = pOutsideRoot->f_GetMember(Address.m_URL.f_GetScheme(), EJsonType_String);
					// Command line setup records the URL with f_Encode, so the spellings match as strings.
					if (pRecorded && pRecorded->f_String() == Address.m_URL.f_Encode())
						ListensOfRoot[Address] = ListenConfig;
				}
			}
		}

		NContainer::TCMap<CStr, uint64> RelocatedSendWindowBytes;
		NContainer::TCVector<CDistributedActorTrustManager_Address> AddressesToRemove;
		for (auto &ListenConfig : ListensOfRoot)
		{
			auto &Address = ListensOfRoot.fs_GetKey(ListenConfig);
			// Obsolete command line listens of one scheme were set up by this app with the send window it configures, so any of them carries the
			// window to keep.
			if (ListenConfig.m_SendWindowBytes)
				RelocatedSendWindowBytes[Address.m_URL.f_GetScheme()] = ListenConfig.m_SendWindowBytes;

			AddressesToRemove.f_Insert(Address);
		}

		if (!RelocatedSendWindowBytes.f_IsEmpty())
		{
			// When carrying over a nonzero send window, a state load or save failure stops startup before the trust manager removes any listen.
			// Keep the pending window in app state because persisting the replacement listen here could make trust initialization try to open it
			// before its host has a server certificate.
			if (Internal.m_StateLoad.f_IsValid())
				co_await fg_Move(Internal.m_StateLoad);

			auto &SendWindows = mp_State.m_StateDatabase.m_Data[gc_RelocatedCommandLineListenSendWindow];
			if (!SendWindows.f_IsObject())
				SendWindows = EJsonType_Object;

			for (auto &SendWindowBytes : RelocatedSendWindowBytes)
				SendWindows[RelocatedSendWindowBytes.fs_GetKey(SendWindowBytes)] = int64(SendWindowBytes);

			co_await (mp_State.m_StateDatabase.f_Save() % "Failed to save the send window of a relocated command line listen");
		}

		for (auto &Address : AddressesToRemove)
			DMibLogWithCategory(Mib/Concurrency/App, Info, "Removing local listen '{}' left at an earlier socket location", Address.m_URL.f_Encode());

		co_return fg_Move(AddressesToRemove);
	}

	NContainer::TCMap<NStr::CStr, NStr::CStr> CDistributedAppActor::fp_GetTranslateHostnames() const
	{
		NContainer::TCMap<NStr::CStr, NStr::CStr> TranslateHostnames;
		if (!mp_Settings.m_Enclave.f_IsEmpty())
		{
			// Retained listens for both transports must keep their enclave paths to avoid binding another instance's socket.
			TranslateHostnames[fp_GetLocalHostname(ELocalSocketFlag::mc_None)] = fp_GetLocalHostname(ELocalSocketFlag::mc_EnclaveSpecific);
			TranslateHostnames[fp_GetLocalHostname(ELocalSocketFlag::mc_AuthenticatedUnix)] = fp_GetLocalHostname
				(
					ELocalSocketFlag::mc_EnclaveSpecific | ELocalSocketFlag::mc_AuthenticatedUnix
				)
			;
		}
		return TranslateHostnames;
	}

	TCFuture<void> CDistributedAppActor::fp_SetupListen()
	{
		DMibLogWithCategory(Mib/Concurrency/App, Debug, "Setting up listen config");

		// Deduce primary listen from old config and remove the config
		auto const *pListen = mp_State.m_ConfigDatabase.m_Data.f_GetMember("Listen", EJsonType_Array);
		if (!pListen)
		{
			if (mp_Settings.m_bCanUseLocalListenAsPrimary)
			{
				auto PrimaryListen = co_await mp_State.m_TrustManager(&CDistributedActorTrustManager::f_GetPrimaryListen);
				if (!PrimaryListen)
				{
					CDistributedActorTrustManager_Address LocalListen;
					LocalListen.m_URL = fp_GetLocalAddress();
					(void)co_await mp_State.m_TrustManager(&CDistributedActorTrustManager::f_SetPrimaryListen, LocalListen).f_Wrap();
				}
			}

			co_return {};
		}

		// A copy, since the config can change while this waits.
		auto ListenObjects = pListen->f_Array();

		auto PrimaryListen = co_await mp_State.m_TrustManager(&CDistributedActorTrustManager::f_GetPrimaryListen);
		if (!PrimaryListen)
		{
			CDistributedActorTrustManager_Address LocalListen;
			LocalListen.m_URL = fp_GetLocalAddress();

			// Persisted local entries can retain the other transport after a switch.
			CDistributedActorTrustManager_Address LocalListenAlternate;
			LocalListenAlternate.m_URL = fp_GetLocalAddressForTransport(!fp_UseAuthenticatedUnixForLocalSockets());

			for (auto &Object : ListenObjects)
			{
				if (!Object.f_IsObject())
					continue;

				CDistributedActorTrustManager_Address Address;
				if (auto pAddress = Object.f_GetMember("Address"))
				{
					if (pAddress->f_Type() != EJsonType_String)
						continue;
					if (!Address.m_URL.f_Decode(pAddress->f_String()))
						continue;

					// Stored addresses always carry a lower case scheme
					NStr::CStr const &Scheme = Address.m_URL.f_GetScheme();
					if (Scheme != "wss" && Scheme != "wsa")
						continue;
				}
				else
					continue;

				bool bIsLocal = Address == LocalListen || Address == LocalListenAlternate;
				if (bIsLocal && !mp_Settings.m_bCanUseLocalListenAsPrimary)
					continue;

				// The legacy address list may contain removed listens; f_SetPrimaryListen rejects them.
				if (!co_await mp_State.m_TrustManager(&CDistributedActorTrustManager::f_HasListen, Address))
					continue;

				co_await mp_State.m_TrustManager(&CDistributedActorTrustManager::f_SetPrimaryListen, Address);
				break;
			}
		}

		mp_State.m_ConfigDatabase.m_Data.f_RemoveMember("Listen");
		co_await mp_State.m_ConfigDatabase.f_Save();

		co_return {};
	}

	void CDistributedAppActor::fp_CleanupEnclaveSockets()
	{
		if (mp_Settings.m_Enclave.f_IsEmpty())
			return;

		// In-process-only commands have no command-line listener to sweep; other local listeners must clean up their own sockets.
		if (mp_Settings.m_bInProcessCommandLineOnly)
			return;

		auto BlockingActorCheckout = fg_BlockingActor();
		auto BlockingActor = BlockingActorCheckout.f_Actor();

		// The .wsa suffix can change the fallback directory; scan both transports.
		NContainer::TCVector<NStr::CStr> WildcardPaths;
		NContainer::TCVector<NStr::CStr> StagedWildcardPaths;
		for (auto Flags : {ELocalSocketFlag::mc_EnclaveSpecific, ELocalSocketFlag::mc_EnclaveSpecific | ELocalSocketFlag::mc_AuthenticatedUnix})
		{
			WildcardPaths.f_Insert(mp_Settings.f_GetLocalSocketWildcard(Flags));
			StagedWildcardPaths.f_Insert(mp_Settings.f_GetStagedLocalSocketWildcard(Flags));
		}

		NContainer::TCSet<NStr::CStr> OwnSocketPaths;
		auto fExcludeSocket = [&OwnSocketPaths](CStr const &_Path)
			{
				// Directory enumeration expands rooted Windows paths such as /tmp to include the drive.
				OwnSocketPaths.f_Insert(CFile::fs_GetExpandedPath(_Path));
			}
		;
		fExcludeSocket(mp_Settings.f_GetLocalSocketFileName(ELocalSocketFlag::mc_EnclaveSpecific, mp_Settings.m_Enclave));
		fExcludeSocket(mp_Settings.f_GetLocalSocketFileName(ELocalSocketFlag::mc_EnclaveSpecific | ELocalSocketFlag::mc_AuthenticatedUnix, mp_Settings.m_Enclave));

		// The enclave wildcard also matches the base .wsa socket. Derive its excluded paths with base-instance settings.
		auto BaseSettings = mp_Settings;
		BaseSettings.m_Enclave = NStr::CStr();
		fExcludeSocket(BaseSettings.f_GetLocalSocketFileName(ELocalSocketFlag::mc_None, NStr::CStr()));
		fExcludeSocket(BaseSettings.f_GetLocalSocketFileName(ELocalSocketFlag::mc_AuthenticatedUnix, NStr::CStr()));

		(
			g_Dispatch(BlockingActor) / [WildcardPaths = fg_Move(WildcardPaths), StagedWildcardPaths = fg_Move(StagedWildcardPaths), OwnSocketPaths = fg_Move(OwnSocketPaths)]
			{
				try
				{
					NContainer::TCSet<NStr::CStr> Files;
					NContainer::TCSet<NStr::CStr> StagedFiles;
					for (auto &WildcardPath : WildcardPaths)
					{
						for (auto &File : CFile::fs_FindFiles(WildcardPath, EFileAttrib_File))
						{
							if (!Files.f_FindEqual(File))
								Files.f_Insert(File);
						}
					}

					for (auto &StagedWildcardPath : StagedWildcardPaths)
					{
						for (auto &File : CFile::fs_FindFiles(StagedWildcardPath, EFileAttrib_File))
						{
							if (NSys::NNetwork::fg_IsStagedUnixSocketPath(File) && !StagedFiles.f_FindEqual(File))
								StagedFiles.f_Insert(File);
						}
					}

					for (auto &File : Files)
					{
						// Never touch this instance's own sockets; the listen setup replaces a stale file itself and deleting it here races with bind/chmod
						if (OwnSocketPaths.f_FindEqual(File))
							continue;

						try
						{
							try
							{
								NNetwork::CNetAddress Address = NNetwork::CSocket::fs_ResolveAddress(fg_Format("UNIX:{}", File));
								NNetwork::CSocket Socket;
								Socket.f_Connect(Address, nullptr, 5.0);
							}
							catch (NException::CException const &_Exception)
							{
								(void)_Exception;
								CFile::fs_DeleteFile(File);
								DMibLogWithCategory(Mib/Concurrency/App, Info, "Cleaned up stale enclave socket '{}': {}", File, _Exception);
							}
						}
						catch (NException::CException const &_Exception)
						{
							// Another instance's sweep can delete the same stale socket first
							if (!CFile::fs_FileExists(File))
								continue;

							(void)_Exception;
							DMibLogWithCategory(Mib/Concurrency/App, Error, "Failed to clean up enclave socket '{}': {}", File, _Exception);
						}
					}

					// Nothing connects to a staged file, so only its age tells the leftover of a listener that died before it listened
					// from a listener that is starting
					NTime::CTime Now = NTime::CTime::fs_NowUTC();
					for (auto &File : StagedFiles)
					{
						try
						{
							// On Windows a socket file is a reparse point, which only opens without following it
							if (Now - CFile::fs_GetWriteTimeOnLink(File) < NTime::CTimeSpanConvert::fs_CreateMinuteSpan(5))
								continue;

							CFile::fs_DeleteFile(File);
							DMibLogWithCategory(Mib/Concurrency/App, Info, "Cleaned up stale staged enclave socket '{}'", File);
						}
						catch (NException::CException const &_Exception)
						{
							if (!CFile::fs_FileExists(File))
								continue;

							(void)_Exception;
							DMibLogWithCategory(Mib/Concurrency/App, Error, "Failed to clean up staged enclave socket '{}': {}", File, _Exception);
						}
					}
				}
				catch (NException::CException const &_Exception)
				{
					[[maybe_unused]] auto &Exception = _Exception;
					DMibLogWithCategory(Mib/Concurrency/App, Error, "Failed to clean up enclave sockets: {}", Exception);
				}
			}
		)
		.f_OnResultSet(BlockingActorCheckout.f_MoveResultHandler("Mib/Concurrency/App", "Error cleaning up enclave sockets"));
	}

#ifdef DPlatformFamily_Windows
	void CDistributedAppActor::fp_CleanupOldExecutables()
	{
		auto BlockingActorCheckout = fg_BlockingActor();
		auto BlockingActor = BlockingActorCheckout.f_Actor();

		(
			g_Dispatch(BlockingActor) / []
			{
				try
				{
					for (auto &File : CFile::fs_FindFiles(CFile::fs_GetProgramPath() + "~*.TMP", EFileAttrib_File))
					{
						try
						{
							CFile::fs_DeleteFile(File);
						}
						catch (NException::CException const &)
						{
						}
					}
				}
				catch (NException::CException const &)
				{
				}
			}
		)
		.f_OnResultSet(BlockingActorCheckout.f_MoveResultHandler("Mib/Concurrency/App", "Error cleaning up old executables"));
	}
#endif

	TCFuture<void> CDistributedAppActor::fp_InitializeDistributedTrust()
	{
		auto &Internal = *mp_pInternal;

		DMibLogWithCategory(Mib/Concurrency/App, Debug, "Loading config file and state");

		// When a prefix is set and command line sockets are enabled, validate the selected socket directories, including /tmp fallbacks,
		// before the enclave sweep deletes files there. On POSIX, create missing directories with owner-only mode and grant group and other
		// users search permission after checking each directory's type and owner, before trust initialization reopens saved listens.
		// A listener would otherwise create a missing directory with owner-only permissions.
		bool bPrepareSocketDirectories = !mp_Settings.m_bInProcessCommandLineOnly && !mp_Settings.f_GetLocalSocketPrefixDirectory().f_IsEmpty();
		if (!bPrepareSocketDirectories)
			fp_CleanupEnclaveSockets();
#ifdef DPlatformFamily_Windows
		fp_CleanupOldExecutables();
#endif
		auto OnResume = co_await fg_OnResume
			(
				[&]() -> NException::CExceptionPointer
				{
					if (mp_State.m_bStoppingApp)
					{
						if (mp_Settings.m_bSeparateDistributionManager)
							fg_Move(mp_State.m_DistributionManager).f_Destroy().f_DiscardResult();

						return DMibErrorInstance("Startup aborted");
					}

					return {};
				}
			)
		;

		if (bPrepareSocketDirectories)
		{
			// Both transports are prepared since a listen retained from the other transport reopens too. The app's account must be able to create
			// the directory of each, including a /tmp fallback.
			NContainer::TCSet<NStr::CStr> Directories;
			for (auto Flags : {ELocalSocketFlag::mc_None, ELocalSocketFlag::mc_AuthenticatedUnix})
				Directories.f_Insert(CFile::fs_GetPath(mp_Settings.f_GetLocalSocketFileName(Flags, mp_Settings.m_Enclave)));

			// Destroying the app while the directories are prepared collects the config load that startup awaits below.
			auto CheckDestroyed = co_await f_CheckDestroyedOnResume();

			auto BlockingActorCheckout = fg_BlockingActor();
			co_await
				(
					g_Dispatch(BlockingActorCheckout)
					/ [Directories = fg_Move(Directories)]
					{
						for (auto &Directory : Directories)
							CDistributedAppActor_Settings::fs_PrepareLocalSocketDirectory(Directory);
					}
					% "Failed to prepare the local socket directory"
				)
			;

			fp_CleanupEnclaveSockets();
		}

		// A config load failure must stop startup before trust initialization changes the trust database.
		co_await fg_Move(Internal.m_ConfigLoad);

		DMibLogWithCategory(Mib/Concurrency/App, Debug, "Initializing trust manager");
		NFunction::TCFunctionMovable<NConcurrency::TCActor<NConcurrency::CActorDistributionManager> (CActorDistributionManagerInitSettings const &_Settings)> fManagerFactory;

		if (mp_Settings.m_bSeparateDistributionManager)
		{
			fManagerFactory = [](CActorDistributionManagerInitSettings const &_Settings)
				{
					return fg_ConstructActor<CActorDistributionManager>(_Settings);
				}
			;
		}

		int32 DefaultConcurrency = 1;
		if (auto *pValue = mp_State.m_ConfigDatabase.m_Data.f_GetMember("DefaultConnectionConcurrency", EJsonType_Integer))
			DefaultConcurrency = fg_Clamp(pValue->f_Integer(), 1, 128);

		uint64 DefaultSendWindowBytes = 0;
		if (auto *pValue = mp_State.m_ConfigDatabase.m_Data.f_GetMember("DefaultSendWindow", EJsonType_String))
		{
			NStr::CStr Error;
			if (!fg_ParseSendWindow(pValue->f_String(), DefaultSendWindowBytes, Error))
				DMibLogWithCategory(Mib/Concurrency/App, Warning, "Ignoring DefaultSendWindow '{}': {}", pValue->f_String(), Error);
		}

		fp64 InitialConnectionTimeout = fg_DefaultInitialConnectionTimeout();
		if (auto *pValue = mp_State.m_ConfigDatabase.m_Data.f_GetMember("InitialConnectionTimeout", EJsonType_Float))
			InitialConnectionTimeout = fg_Clamp(pValue->f_Float(), 0.1, 3600.0);

		bool bSupportAuthentication = mp_Settings.m_bSupportUserAuthentication;
		if (auto *pValue = mp_State.m_ConfigDatabase.m_Data.f_GetMember("SupportAuthentication", EJsonType_Boolean))
			bSupportAuthentication = pValue->f_Boolean();

		CDistributedActorTrustManager::COptions Options;

		Options.m_fConstructManager = fg_Move(fManagerFactory);
		Options.m_KeySetting = mp_Settings.m_KeySetting;
		Options.m_MinimumCryptoStrength = mp_Settings.m_MinimumCryptoStrength;
		Options.m_ListenFlags = mp_Settings.m_ListenFlags;
		// Local-only commands normally have no peer that needs a friendly name; resolve it on demand.
		if (mp_Settings.m_bInProcessCommandLineOnly)
		{
			Options.m_fGetFriendlyName = [Settings = mp_Settings]
				{
					return Settings.f_GetCompositeFriendlyName();
				}
			;
		}
		else
			Options.m_FriendlyName = mp_Settings.f_GetCompositeFriendlyName(co_await fg_GetLocalHostIdentity());
		Options.m_Enclave = mp_Settings.m_Enclave;
		Options.m_TranslateHostnames = fp_GetTranslateHostnames();
		Options.m_fListensToRemove = fp_GetListensToRemove();
		Options.m_InitialConnectionTimeout = InitialConnectionTimeout;
		Options.m_bWaitForConnectionsDuringInit = mp_Settings.m_bWaitForRemotes;
		Options.m_DefaultConnectionConcurrency = DefaultConcurrency;
		Options.m_DefaultSendWindowBytes = DefaultSendWindowBytes;
		Options.m_bSupportAuthentication = bSupportAuthentication;
		Options.m_bTimeoutForUnixSockets = mp_Settings.m_bTimeoutForUnixSockets;
		Options.m_ReconnectDelay = mp_Settings.m_ReconnectDelay;

		mp_State.m_TrustManager = fg_ConstructActor<CDistributedActorTrustManager>(Internal.m_TrustManagerDatabase, fg_Move(Options));

		co_await (mp_State.m_TrustManager(&CDistributedActorTrustManager::f_Initialize) % "Failed to initialize trust manager");

		auto [DistributionManager, HostID] = co_await
			(
				(mp_State.m_TrustManager(&CDistributedActorTrustManager::f_GetDistributionManager) + mp_State.m_TrustManager(&CDistributedActorTrustManager::f_GetHostID))
				% "Failed to get distribution manager"
			)
		;

		mp_State.m_DistributionManager = fg_Move(DistributionManager);
		mp_State.m_HostID = fg_Move(HostID);

		// Command line setup needs the loaded state. The listen removal callback may have already consumed the state load future.
		if (Internal.m_StateLoad.f_IsValid())
			co_await fg_Move(Internal.m_StateLoad);

		co_return {};
	}

	TCFuture<void> CDistributedAppActor::fp_Initialize(NEncoding::CEJsonSorted const _Params)
	{
		auto &Internal = *mp_pInternal;

		auto Result = co_await fp_InitializeDistributedTrust().f_Wrap();

		if (!Result)
			Internal.m_DistributedTrustInitResult.f_SetException(DMibErrorInstance("Failed to initialize distributed trust"_f << Result.f_GetExceptionStr()));
		else
			Internal.m_DistributedTrustInitResult.f_SetResult();

		for (auto &StartupResult : Internal.m_DeferredDistributedTrustInit)
			StartupResult.f_SetResult(Internal.m_DistributedTrustInitResult);
		Internal.m_DeferredDistributedTrustInit.f_Clear();

		if (!Result)
			co_return Result.f_GetException();

		co_await ((fp_SetupListen() + fp_SetupAppServerInterface(_Params)) % "Failed to setup listen config or app server interface");

		co_await (fp_SetupCommandLineTrust() % "Failed to setup commmand line trust");

		co_return {};
	}

	TCFuture<void> CDistributedAppActor::fp_WaitForDistributedTrustInitialization()
	{
		auto &Internal = *mp_pInternal;

		if (mp_State.m_TrustManager && mp_State.m_DistributionManager)
			co_return {};

		if (Internal.m_DistributedTrustInitResult.f_IsSet())
		{
			if (!Internal.m_DistributedTrustInitResult)
				co_return Internal.m_DistributedTrustInitResult.f_GetException();
			else
				co_return DMibErrorInstance("Missing trust or distribution manager");
		}

		co_await Internal.m_DeferredDistributedTrustInit.f_Insert().f_Future();

		co_return {};
	}

	namespace
	{
		[[maybe_unused]] ch8 const *fg_GetAppTypeName(EDistributedAppType _AppType)
		{
			switch (_AppType)
			{
			case EDistributedAppType_Unknown: return "unknown";
			case EDistributedAppType_InProcess: return "in process";
			case EDistributedAppType_Daemon: return "as daemon";
			case EDistributedAppType_Local: return "as local";
			case EDistributedAppType_ForceLocal: return "as forced local";
			case EDistributedAppType_ForceLocalConfigureRemoteCommandLine: return "as forced local for remote command line configuration";
			case EDistributedAppType_CommandLine: return "as command line";
			case EDistributedAppType_DirectCommandLine: return "as direct command line";
			case EDistributedAppType_Unchanged: DMibNeverGetHere; break;
			}
			return "invalid app type";
		}
	}

	void CDistributedAppActor::f_LogApplicationInfo()
	{
		// Reading version information maps the executable; avoid that work when the log is compiled out.
#if (DMibSysLogSeverities) & DMibLogSeverity_Info
		CStr ProgramPath = CFile::fs_GetProgramPath();

		NProcess::CVersionInfo VersionInfo;
		try
		{
			NProcess::NPlatform::fg_Process_GetVersionInfo(CFile::fs_GetProgramPathForExecutabelContents(), VersionInfo);

			DMibLogWithCategory
				(
					Mib/Concurrency/App
					, Info
					, "{} running {} in {} {}.{}.{}.{} with pid {} built from {} [{}] at {tc5}"
					, mp_Settings.m_AppName
					, fg_GetAppTypeName(mp_pInternal->m_AppType)
					, CFile::fs_GetFileNoExt(ProgramPath)
					, VersionInfo.m_Major
					, VersionInfo.m_Minor
					, VersionInfo.m_Revision
					, VersionInfo.m_MinorRevision
					, NProcess::NPlatform::fg_Process_GetCurrentUID()
					, VersionInfo.m_GitCommit
					, VersionInfo.m_GitBranch
					, VersionInfo.m_BuildTime.f_ToLocal()
				)
			;
		}
		catch ([[maybe_unused]] NException::CException const &_Exception)
		{
			DMibLogWithCategory
				(
					Mib/Concurrency/App
					, Error
					, "{} running {} in {} with pid {}. Failed to get version info: {}"
					, mp_Settings.m_AppName
					, fg_GetAppTypeName(mp_pInternal->m_AppType)
					, CFile::fs_GetFileNoExt(ProgramPath)
					, NProcess::NPlatform::fg_Process_GetCurrentUID()
					, _Exception
				)
			;
		}
#endif
	}

	void CDistributedAppActor::f_SetAppType(EDistributedAppType _AppType)
	{
		DMibRequire(_AppType != EDistributedAppType_Unknown);

		auto &Internal = *mp_pInternal;

		if (Internal.m_AppType == _AppType || _AppType == EDistributedAppType_Unchanged)
			return;

		Internal.m_AppType = _AppType;

		CStr NewLogDirectory;
		switch (_AppType)
		{
		case EDistributedAppType_InProcess: break;
		case EDistributedAppType_Daemon:
		case EDistributedAppType_Local:
		case EDistributedAppType_ForceLocal:
			NewLogDirectory = mp_Settings.m_RootDirectory + "/Log";
			break;
		case EDistributedAppType_CommandLine:
		case EDistributedAppType_DirectCommandLine:
		case EDistributedAppType_ForceLocalConfigureRemoteCommandLine:
			NewLogDirectory = mp_Settings.m_RootDirectory + "/Log/CommandLine";
			break;
		case EDistributedAppType_Unknown:
		case EDistributedAppType_Unchanged:
			DMibNeverGetHere;
			break;
		}

		if (!NewLogDirectory.f_IsEmpty() && NewLogDirectory != Internal.m_CurrentLogDirectory)
		{
			Internal.m_CurrentLogDirectory = NewLogDirectory;
			fg_GetSys()->f_SetDefaultLogFileDirectory(NewLogDirectory);
		}

		if (_AppType == EDistributedAppType_CommandLine)
			f_LogApplicationInfo();
	}

	TCFuture<NStr::CStr> CDistributedAppActor::f_StartApp(NEncoding::CEJsonSorted const _Params, TCActor<CDistiributedAppLogActor> _LogActor, EDistributedAppType _AppType)
	{
		f_SetAppType(_AppType);

		if (_AppType != EDistributedAppType_CommandLine)
			f_LogApplicationInfo();

		if (mp_State.m_bStoppingApp)
			co_return DMibErrorInstance("Startup aborted");

		auto &Internal = *mp_pInternal;

		mp_State.m_LogActor = _LogActor;

		if (!Internal.m_pInitOnce)
		{
			CStr TrustDatabaseLocation = mp_Settings.m_RootDirectory / ("TrustDatabase.{}"_f << mp_Settings.m_AppName);
			Internal.m_TrustManagerDatabase = fg_ConstructActor<CDistributedActorTrustManagerDatabase_JsonDirectory>(TrustDatabaseLocation);

			Internal.m_pInitOnce = fg_Construct
				(
					g_ActorFunctor / [this, _Params]() -> TCFuture<void>
					{
						return fp_Initialize(_Params);
					}
					, false
				)
			;
		}

		auto InitializeCall = self / [this, _Params]() -> TCFuture<void>
			{
				auto &Internal = *mp_pInternal;

				co_await ((*Internal.m_pInitOnce)() % "Failed to initialize");

				if (mp_State.m_bStoppingApp)
					co_return DMibErrorInstance("Startup aborted");

				if (mp_Settings.m_bCommandLineBeforeAppStart)
					co_await (fp_PublishCommandLine() % "Failed to publish command line");

				DMibLogWithCategory(Mib/Concurrency/App, Debug, "Running specific application startup");

				if (Internal.m_AppType != EDistributedAppType_ForceLocalConfigureRemoteCommandLine)
					co_await (fp_StartApp(_Params) % "Failed to start app");

				if (mp_State.m_bStoppingApp)
					co_return DMibErrorInstance("Startup aborted");

				DMibLogWithCategory(Mib/Concurrency/App, Debug, "Specific application startup finished");

				if (!mp_Settings.m_bCommandLineBeforeAppStart)
					co_await (fp_PublishCommandLine() % "Failed to publish command line");

				co_return {};
			}
		;

		Internal.m_AppStartupResult = co_await fg_Move(InitializeCall).f_Wrap();

		for (auto &StartupResult : Internal.m_DeferredAppStartupResults)
			StartupResult.f_SetResult(Internal.m_AppStartupResult);

		Internal.m_DeferredAppStartupResults.f_Clear();

		if (!Internal.m_AppStartupResult)
		{
			DMibLogWithCategory(Mib/Concurrency/App, Error, "{}", Internal.m_AppStartupResult.f_GetExceptionStr());
			co_return Internal.m_AppStartupResult.f_GetException();
		}

		DMibLogWithCategory(Mib/Concurrency/App, Info, "App startup finished: {}", mp_Settings.m_AppName);
		co_return mp_State.m_HostID;
	}

	TCFuture<CDistributedAppLogReporter::CLogReporter> CDistributedAppActor::f_OpenDefaultLogReporter()
	{
		CDistributedAppLogReporter::CLogInfo LogInfo;

		LogInfo.m_Identifier = "org.malterlib.log.distributedapp";
		LogInfo.m_IdentifierScope = "{} ({})"_f << mp_Settings.m_AppName << mp_Settings.m_RootDirectory;
		LogInfo.m_Name = "Malterlib Distributed App";

		co_return co_await fp_OpenLogReporter(LogInfo);
	}

	void CDistributedAppActor::fp_Construct()
	{
		mp_State.m_AppActor = fg_ThisActor(this);

		auto &Internal = *mp_pInternal;

		Internal.m_pCommandLineSpec = fg_Construct();
		fp_BuildDefaultCommandLine(*Internal.m_pCommandLineSpec, mp_Settings.m_DefaultCommandLineFunctionality);
		if (Internal.m_AppType != EDistributedAppType_ForceLocalConfigureRemoteCommandLine && !fg_DistributedAppThreadLocal().m_bRemoteCommandLineConfigure)
			fp_BuildCommandLine(*Internal.m_pCommandLineSpec);
	}

	TCFuture<void> CDistributedAppActor::f_StopApp()
	{
		DMibLogWithCategory(Mib/Concurrency/App, Info, "App shutting down");

		CLogError LogError("Mib/Concurrency/App");

		// A destroy can begin while the stop waits, when the code that runs the app gives up on the stop, and the stop then ends instead of
		// tearing down what the destroy tears down
		auto CheckDestroyed = co_await f_CheckDestroyedOnResume();

		mp_State.m_bStoppingApp = true;

		if (mp_State.m_DistributionManager)
			co_await mp_State.m_DistributionManager(&CActorDistributionManager::f_PrepareShutdown, mp_Settings.m_HostTimeoutOnShutdown, mp_Settings.m_KillHostsTimeoutOnShutdown);

		co_await fp_StopApp().f_Wrap() > LogError("Failed to stop app");

		auto &Internal = *mp_pInternal;

		if (Internal.m_CommandLinePublication.f_IsValid())
			co_await Internal.m_CommandLinePublication.f_Destroy().f_Wrap() > LogError("Failed to destroy command line publication");

		if (Internal.m_CommandLine)
			co_await fg_Move(Internal.m_CommandLine).f_Destroy().f_Wrap() > LogError("Failed to stop command line interface");

		DMibLogWithCategory(Mib/Concurrency/App, Info, "Specific app successfully stopped, destroying app interface");

		{
			TCFutureVector<void> Destroys;

			if (Internal.m_AppInterfaceClientTrustProxy)
				fg_Move(Internal.m_AppInterfaceClientTrustProxy).f_Destroy() > Destroys;

			if (Internal.m_AppInterfaceClientRegistrationSubscription)
				Internal.m_AppInterfaceClientRegistrationSubscription->f_Destroy() > Destroys;

			if (Internal.m_AppInterfaceClientRegistrationConfigSubscription)
				Internal.m_AppInterfaceClientRegistrationConfigSubscription->f_Destroy() > Destroys;

			Internal.m_AppInteraceServerSubscription.f_Destroy() > Destroys;
			Internal.m_AppInterfaceClientImplementation.f_Destroy() > Destroys;

			co_await fg_AllDone(Destroys).f_Timeout(mp_Settings.m_KillHostsTimeoutOnShutdown + 10.0, "Timed out waiting for destroy of app interface").f_Wrap()
				> LogError("Failed to destroy app interface")
			;
		}

		Internal.m_Permissions.f_Clear();

		DMibLogWithCategory(Mib/Concurrency/App, Info, "App interface destroyed");

		co_return {};
	}

	// The app can set its timeout as it starts, so code that runs the app reads it once the start has ended
	TCFuture<fp64> CDistributedAppActor::f_GetKillHostsTimeoutOnShutdown()
	{
		co_return mp_Settings.m_KillHostsTimeoutOnShutdown;
	}

	TCFuture<void> CDistributedAppActor::fp_Destroy()
	{
		auto &Internal = *mp_pInternal;

#if DMibEnableSafeCheck > 0
		Internal.m_bDestroyCalled = true;
#endif
		CLogError LogError("Mib/Concurrency/App");

		// Drain constructor-started loads even when application initialization never ran.
		if (Internal.m_ConfigLoad.f_IsValid())
			co_await fg_Move(Internal.m_ConfigLoad).f_Wrap() > LogError.f_Warning("Failed to load config database");
		if (Internal.m_StateLoad.f_IsValid())
			co_await fg_Move(Internal.m_StateLoad).f_Wrap() > LogError.f_Warning("Failed to load state database");

		{
			auto Future = fg_Exchange(Internal.m_pCanDestroyAuditLogs, fg_Construct())->f_Future();
			co_await fg_Move(Future).f_Timeout(10.0, "Timeout").f_Wrap() > LogError.f_Warning("Failed to wait for destroy adit logs");
		}

		if (mp_State.m_LogActor)
			co_await mp_State.m_LogActor(&CDistiributedAppLogActor::f_StopDeferring);

		{
			TCFutureVector<void> Destroys;
			if (Internal.m_AppSensorStoreLocalExtraSensorInterfaceSubscription)
				fg_Exchange(Internal.m_AppSensorStoreLocalExtraSensorInterfaceSubscription, nullptr)->f_Destroy() > Destroys;

			if (Internal.m_AppSensorStoreLocalAppServerChangeSubscription)
				fg_Exchange(Internal.m_AppSensorStoreLocalAppServerChangeSubscription, nullptr)->f_Destroy() > Destroys;

			if (Internal.m_AppLogStoreLocalExtraLogInterfaceSubscription)
				fg_Exchange(Internal.m_AppLogStoreLocalExtraLogInterfaceSubscription, nullptr)->f_Destroy() > Destroys;

			if (Internal.m_AppLogStoreLocalAppServerChangeSubscription)
				fg_Exchange(Internal.m_AppLogStoreLocalAppServerChangeSubscription, nullptr)->f_Destroy() > Destroys;

			co_await fg_AllDone(Destroys).f_Wrap() > LogError("Failed to destroy sensor and log store subscriptions");
		}

		{
			TCFutureVector<void> Destroys;

			fg_Move(Internal.m_AppSensorStoreLocalAppServerChangeSequencer).f_Destroy() > Destroys;
			fg_Move(Internal.m_AppLogStoreLocalAppServerChangeSequencer).f_Destroy() > Destroys;

			co_await fg_AllDone(Destroys).f_Wrap() > LogError("Failed to abort app server change sequencers");
		}

		{
			TCFutureVector<void> Destroys;

			for (auto &fOnChangeInterfaceServer : Internal.m_AppInterfaceServerChangeSubscriptions)
				fg_Move(fOnChangeInterfaceServer).f_Destroy() > Destroys;
			co_await fg_AllDone(Destroys).f_Wrap() > LogError("Failed to destroy app interface server change subscriptions");
		}

		{
			TCFutureVector<void> Destroys;

			if (Internal.m_AppSensorStoreLocal)
				Internal.m_AppSensorStoreLocal(&CDistributedAppSensorStoreLocal::f_DestroyRemote) > Destroys;
			if (Internal.m_AppLogStoreLocal)
				Internal.m_AppLogStoreLocal(&CDistributedAppLogStoreLocal::f_DestroyRemote) > Destroys;

			co_await fg_AllDone(Destroys).f_Wrap() > LogError("Failed to destroy remote for local log and sensor store");
		}

		if (mp_State.m_TrustManager)
			co_await fg_TempCopy(mp_State.m_TrustManager).f_Destroy().f_Wrap() > LogError("Failed to destroy trust manager");
		else if (mp_Settings.m_bSeparateDistributionManager && mp_State.m_DistributionManager)
			co_await fg_TempCopy(mp_State.m_DistributionManager).f_Destroy().f_Wrap() > LogError("Failed to destroy distribution manager");

		{
			auto Future = fg_Exchange(Internal.m_pCanDestroyAuditLogs, nullptr)->f_Future();
			co_await fg_Move(Future).f_Timeout(10.0, "Timeout").f_Wrap() > LogError.f_Warning("Failed to wait for destroy adit logs (after trust manager)");
		}

		if (mp_State.m_LogActor)
			co_await mp_State.m_LogActor(&CDistiributedAppLogActor::f_StopDeferring);

		Internal.m_bAuditLogsDestroyed = true;

		if (Internal.m_AuditLogReporter)
		{
			if (Internal.m_AuditLogReporter->m_fReportEntries)
				co_await fg_Move(Internal.m_AuditLogReporter->m_fReportEntries).f_Destroy().f_Wrap() > LogError("Failed to destroy audit log reporter");
			Internal.m_AuditLogReporter.f_Clear();
		}

		{
			TCFutureVector<void> Destroys;

			fg_Move(Internal.m_AuditLogReporterInitSequencer).f_Destroy() > Destroys;

			co_await fg_AllDone(Destroys).f_Wrap() > LogError("Failed to abort audit log init sequencers");
		}

		{
			TCFutureVector<void> Destroys;

			fg_Move(Internal.m_AppSensorStoreLocalInitSequencer).f_Destroy() > Destroys;
			fg_Move(Internal.m_AppLogStoreLocalInitSequencer).f_Destroy() > Destroys;

			co_await fg_AllDone(Destroys).f_Wrap() > LogError("Failed to abort audit sensor and log store sequencers");
		}

		{
			TCFutureVector<void> Destroys;

			if (Internal.m_AppSensorStoreLocal)
				fg_Move(Internal.m_AppSensorStoreLocal).f_Destroy() > Destroys;
			if (Internal.m_AppLogStoreLocal)
				fg_Move(Internal.m_AppLogStoreLocal).f_Destroy() > Destroys;

			co_await fg_AllDone(Destroys).f_Wrap() > LogError("Failed to destroy for local log and sensor store");
		}

		{
			TCFutureVector<void> Destroys;

			fg_Move(mp_State.m_ConfigDatabase).f_Destroy() > Destroys;
			fg_Move(mp_State.m_StateDatabase).f_Destroy() > Destroys;

			co_await fg_AllDone(Destroys).f_Wrap() > LogError("Failed to destroy Json databases");
		}

		if (Internal.m_TrustManagerDatabase)
			co_await fg_Move(Internal.m_TrustManagerDatabase).f_Destroy().f_Wrap() > LogError("Failed to destroy trust manager database");

		if (Internal.m_pInitOnce)
			co_await Internal.m_pInitOnce->f_Destroy().f_Wrap() > LogError("Failed to destroy init once");

		co_return {};
	}

#if DMibEnableSafeCheck > 0
	static constinit NAtomic::TCAtomic<bool> gs_bAppliedLogging{false};
#endif

	CApplyLoggingResults fg_ApplyLoggingOption(NEncoding::CEJsonSorted const &_Params, TCActor<CDistributedAppActor> const &_DistributedLoggingApp)
	{
		DMibFastCheck(!gs_bAppliedLogging.f_Exchange(true));

		TCActor<CDistiributedAppLogActor> LogActor;
		CApplyLoggingResults Results;

#if (DMibEnableTrace > 0) || ((DMibSysLogSeverities) != 0)
		NLog::ESeverity LogSeverities = NLog::ESeverity_All;

		if (auto *pParam = _Params.f_GetMember("LogSeverities", EJsonType_Array))
		{
			LogSeverities = NLog::ESeverity_None;
			for (auto &SeverityName : pParam->f_Array())
				LogSeverities |= NLog::fg_LookupSeverity(SeverityName.f_String());
		}
#endif

#if DMibEnableTrace > 0 && ((DMibSysLogSeverities) != 0)
		if (auto *pParam = _Params.f_GetMember("TraceLogger", EJsonType_Boolean))
		{
			if (!pParam->f_Boolean())
				fg_GetSys()->f_RemoveTraceLogger();
			else if (fg_GetSys()->f_HasTraceLogger())
			{
				fg_GetSys()->f_RemoveTraceLogger();
				fg_GetSys()->f_GetLogger().f_PushGlobalDestination(NLog::CLogToStdErrAnsi(NCommandLine::EAnsiEncodingFlag_None, LogSeverities, true));
			}
		}
#endif
#if (DMibSysLogSeverities) != 0
		if (auto *pParam = _Params.f_GetMember("StdErrLogger", EJsonType_Boolean))
		{
			if (pParam->f_Boolean())
				fg_GetSys()->f_GetLogger().f_PushGlobalDestination(NLog::CLogToStdErrAnsi(NCommandLine::CCommandLineDefaults::fs_ParseAnsiEncodingParams(_Params), LogSeverities, false));
		}

		bool bInstalledLogDispatcher = false;
		if (auto *pParam = _Params.f_GetMember("ConcurrentLogging", EJsonType_Boolean))
		{
			if (pParam->f_Boolean())
			{
				LogActor = fg_Construct(fg_Construct(), "Log Dispatcher");
				bInstalledLogDispatcher = true;
				fg_GetSys()->f_GetLogger().f_SetDispatcher
					(
						[LogActor](NLog::FLogDispatched &&_fToDispatch) noexcept
						{
							fg_Dispatch(LogActor, fg_Move(_fToDispatch)).f_DiscardResult();
						}
					)
				;
			}
		}

		if (_DistributedLoggingApp)
		{
			if (!LogActor)
				LogActor = fg_Construct(fg_Construct(), "Log Actor");

			auto DestinationID = fg_GetSys()->f_GetLogger().f_PushGlobalDestination(CDistributedAppLogDestination(_DistributedLoggingApp, LogActor), false);

			Results.m_CleanupLogging = g_OnScopeExitShared / [DestinationID, bInstalledLogDispatcher]() mutable
				{
					if (bInstalledLogDispatcher)
						fg_GetSys()->f_GetLogger().f_SetDispatcher(nullptr);
					fg_GetSys()->f_GetLogger().f_RemoveGlobalDestination(DestinationID);
				}
			;
		}

		if (auto *pParam = _Params.f_GetMember("ShutdownLogging", EJsonType_Boolean); pParam && pParam->f_Boolean() && LogActor)
			LogActor->f_ConcurrencyManager().f_EnableShutdownLogging(true);

		if (bInstalledLogDispatcher && !Results.m_CleanupLogging)
		{
			Results.m_CleanupLogging = g_OnScopeExitShared / []() mutable
				{
					fg_GetSys()->f_GetLogger().f_SetDispatcher(nullptr);
				}
			;
		}
#endif
		Results.m_LogActor = fg_Move(LogActor);

		return Results;
	}

	void CApplyLoggingResults::f_Destroy(CActorDestroyEventLoop const &_DestroyLoop)
	{
		if (m_CleanupLogging)
		{
			bool bDeleted = m_CleanupLogging.f_Clear();
			DMibFastCheck(bDeleted);
			if (bDeleted)
			{
#if DMibEnableSafeCheck > 0
				gs_bAppliedLogging.f_Exchange(false);
#endif
				if (m_LogActor)
					m_LogActor->f_BlockDestroy(_DestroyLoop);
			}
		}
	}

	auto CRunDistributedAppHelper::f_RunCommandLine
		(
			NFunction::TCFunction<TCActor<CDistributedAppActor> ()> const &_fActorFactory
			, CDistributedAppActor::FMutateCommandLine const &_fMutateCommandLine
			, bool _bStartApp
			, NStorage::TCSharedPointer<CRunLoop> const &_pRunLoop
		)
		-> aint
	{
		m_pRunLoop = _pRunLoop;
		m_ThreadSpawnServer.f_Clear();
		m_ThreadSpawnServer = fg_Construct(m_pRunLoop);

		aint Ret = 1;
		try
		{
			auto CommandLineArgs = fg_GetSys()->f_GetCommandLineArgs();
			bool bRemoteCommandLineConfigure = false;
			bool bRemoteCommandLine = false;

			for (auto &Arg : CommandLineArgs)
			{
				if (Arg == gc_Str<"--remote-command-line-configure">.m_Str || Arg == gc_Str<"--remote-command-line-configure=true">.m_Str)
				{
					bRemoteCommandLineConfigure = true;
					bRemoteCommandLine = true;
					break;
				}
				else if (Arg == gc_Str<"--remote-command-line">.m_Str || Arg == gc_Str<"--remote-command-line=true">.m_Str)
				{
					bRemoteCommandLine = true;
					break;
				}
			}

			{
				auto &ThreadLocal = fg_DistributedAppThreadLocal();
				auto &SuggestedEnclave = ThreadLocal.m_DefaultSettings.m_Enclave;
				auto &bSuggestedWaitForRemotes = ThreadLocal.m_DefaultSettings.m_bWaitForRemotes;
				ThreadLocal.m_bRemoteCommandLine = bRemoteCommandLine;
				ThreadLocal.m_bRemoteCommandLineConfigure = bRemoteCommandLineConfigure;

				auto OldEnclave = SuggestedEnclave;
				SuggestedEnclave = NCryptography::fg_RandomID();

				auto bOldWaitForRemotes = bSuggestedWaitForRemotes;
				bSuggestedWaitForRemotes = false;

				auto Cleanup = g_OnScopeExit / [&]
					{
						SuggestedEnclave = OldEnclave;
						bSuggestedWaitForRemotes = bOldWaitForRemotes;
					}
				;
				m_AppActor = _fActorFactory();
			}
			CDistributedAppActor::FMutateCommandLine fMutateCommandLine;
			if (_fMutateCommandLine)
			{
				// The app actor runs the mutation, and the remote command line state above is local to this thread. The state is
				// only set until the mutation first suspends, so the mutation has to read it before that
				fMutateCommandLine = [_fMutateCommandLine, bRemoteCommandLine, bRemoteCommandLineConfigure]
					(NStorage::TCSharedPointer<CDistributedAppCommandLineSpecification> _pCommandLine, CDistributedAppActor_Settings _Settings) -> TCFuture<void>
					{
						TCFuture<void> MutateFuture;
						{
							auto &ThreadLocal = fg_DistributedAppThreadLocal();
							auto bOldRemoteCommandLine = fg_Exchange(ThreadLocal.m_bRemoteCommandLine, bRemoteCommandLine);
							auto bOldRemoteCommandLineConfigure = fg_Exchange(ThreadLocal.m_bRemoteCommandLineConfigure, bRemoteCommandLineConfigure);
							auto Restore = g_OnScopeExit / [&]
								{
									ThreadLocal.m_bRemoteCommandLine = bOldRemoteCommandLine;
									ThreadLocal.m_bRemoteCommandLineConfigure = bOldRemoteCommandLineConfigure;
								}
							;

							MutateFuture = fg_CallSafe(_fMutateCommandLine, fg_Move(_pCommandLine), fg_Move(_Settings));
						}

						co_await fg_Move(MutateFuture);
						co_return {};
					}
				;
			}

			CDistributedAppCommandLineClient CommandLineClient = m_AppActor(&CDistributedAppActor::f_GetCommandLineClient, m_pRunLoop, fg_Move(fMutateCommandLine)).f_CallSync(m_pRunLoop);

			CommandLineClient.f_SetLazyPreRunDirectCommand
				(
					[&](NEncoding::CEJsonSorted const &_Params, EDistributedAppCommandFlag _Flags)
					{
						if (!(_Flags & EDistributedAppCommandFlag_DontApplyLogging))
							m_ApplyLoggingResults = fg_ApplyLoggingOption(_Params, nullptr);

						EDistributedAppType AppType = EDistributedAppType_DirectCommandLine;

						if (bRemoteCommandLineConfigure)
							AppType = EDistributedAppType_ForceLocalConfigureRemoteCommandLine;
						else if (_Flags & EDistributedAppCommandFlag_RunLocalApp)
							AppType = EDistributedAppType_ForceLocal;

						if (AppType != EDistributedAppType_DirectCommandLine)
						{
							m_AppActor(&CDistributedAppActor::f_StartApp, _Params, m_ApplyLoggingResults.m_LogActor, AppType).f_CallSync(m_pRunLoop);
							m_bStartedApp = true;
						}

						m_AppActor(&CDistributedAppActor::f_SetAppType, EDistributedAppType_DirectCommandLine).f_CallSync(m_pRunLoop);
					}
				)
			;

			CommandLineClient.f_SetLazyStartApp
				(
					[&](NEncoding::CEJsonSorted const &_Params, EDistributedAppCommandFlag _Flags) -> CDistributedAppCommandLineClient::FStopApp
					{
						EDistributedAppType AppType = EDistributedAppType_Unchanged;
						bool bStartLocal = false;

						if (bRemoteCommandLineConfigure)
						{
							AppType = EDistributedAppType_ForceLocalConfigureRemoteCommandLine;
							bStartLocal = true;
						}
						else if (_Flags & EDistributedAppCommandFlag_RunLocalApp)
						{
							AppType = EDistributedAppType_ForceLocal;
							bStartLocal = true;
						}
						else if (_bStartApp)
						{
							AppType = EDistributedAppType_Local;
							bStartLocal = true;
						}
						else
							AppType = EDistributedAppType_CommandLine;

						if (!(_Flags & EDistributedAppCommandFlag_DontApplyLogging))
							m_ApplyLoggingResults = fg_ApplyLoggingOption(_Params, nullptr);

						if (bStartLocal)
						{
							m_AppActor(&CDistributedAppActor::f_StartApp, _Params, m_ApplyLoggingResults.m_LogActor, AppType).f_CallSync(m_pRunLoop);
							m_bStartedApp = true;
						}
						else if (AppType != EDistributedAppType_Unchanged)
							m_AppActor(&CDistributedAppActor::f_SetAppType, AppType).f_CallSync(m_pRunLoop);

						return [this]
							{
								if (m_bStartedApp)
								{
									m_bStartedApp = false;
									m_AppActor(&CDistributedAppActor::f_StopApp).f_CallSync(m_pRunLoop);
									fg_Move(m_AppActor).f_Destroy().f_CallSync(m_pRunLoop);

									return true;
								}
								return false;
							}
						;
					}
				)
			;
			Ret = CommandLineClient.f_RunCommandLine(fg_Move(CommandLineArgs));
		}
		catch (NException::CException const &_Exception)
		{
			DMibConErrOut("{}{\n}", _Exception.f_GetErrorStr());

			Ret = 1;
		}

		return Ret;
	}

	void CRunDistributedAppHelper::f_Stop()
	{
		try
		{
			if (m_bStartedApp)
				m_AppActor(&CDistributedAppActor::f_StopApp).f_CallSync(m_pRunLoop);
		}
		catch (NException::CException const &_Exception)
		{
			DMibConErrOut("Error stopping app: {}{\n}", _Exception.f_GetErrorStr());
		}

		try
		{
			if (m_AppActor)
				m_AppActor->f_BlockDestroy(m_pRunLoop->f_ActorDestroyLoop());
		}
		catch (CExceptionActorAlreadyDestroyed const &)
		{
		}
		catch (CExceptionActorDeleted const &)
		{
		}
		catch (NException::CException const &_Exception)
		{
			DMibConErrOut("Error destroying app: {}{\n}", _Exception.f_GetErrorStr());
		}

		try
		{
			m_ApplyLoggingResults.f_Destroy(m_pRunLoop->f_ActorDestroyLoop());
		}
		catch (NException::CException const &_Exception)
		{
			DMibConErrOut("Error destroying logging: {}{\n}", _Exception.f_GetErrorStr());
		}

		m_ApplyLoggingResults = {};
		m_AppActor.f_Clear();
		m_ThreadSpawnServer.f_Clear();
		m_pRunLoop.f_Clear();
	}

	auto fg_RunApp
		(
			NFunction::TCFunction<TCActor<CDistributedAppActor> ()> const &_fActorFactory
			, CDistributedAppActor::FMutateCommandLine const &_fMutateCommandLine
			, bool _bStartApp
			, TCSharedPointer<CRunLoop> const &_pRunLoop
		)
		-> aint
	{
		TCSharedPointer<CRunLoop> pRunLoop = _pRunLoop;
		if (!pRunLoop)
			pRunLoop = fg_Construct<CDefaultRunLoop>();

		CRunDistributedAppHelper Helper;
		auto Ret = Helper.f_RunCommandLine(_fActorFactory, _fMutateCommandLine, _bStartApp, pRunLoop);
		Helper.f_Stop();

		return Ret;
	}

	extern void fg_Malterlib_CDistributedActorTrustManagerAuthenticationActorPassword_MakeActive();
	extern void fg_Malterlib_CDistributedActorTrustManagerAuthenticationActorU2F_MakeActive();

	void CDistributedAppActor::fp_MakeActive()
	{
		fg_Malterlib_CDistributedActorTrustManagerAuthenticationActorPassword_MakeActive();
		fg_Malterlib_CDistributedActorTrustManagerAuthenticationActorU2F_MakeActive();
	}

#if DMibConfig_Tests_Enable
	TCFuture<CEJsonSorted> CDistributedAppActor::f_Test_Command(NStr::CStr _Command, NEncoding::CEJsonSorted const _Params)
	{
		co_return co_await fp_Test_Command(fg_Move(_Command), fg_Move(fg_RemoveQualifiers(_Params)));
	}

	TCFuture<CEJsonSorted> CDistributedAppActor::fp_Test_Command(NStr::CStr _Command, NEncoding::CEJsonSorted const _Params)
	{
		co_return {};
	}
#endif
}
