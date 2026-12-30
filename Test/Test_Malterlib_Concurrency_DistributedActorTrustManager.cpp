// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#define DMibRuntimeTypeRegistry

#include <Mib/Test/Exception>
#ifdef DPlatformFamily_Windows
#	include <Mib/Core/PlatformSpecific/WindowsUnixPermissions>
#endif

#include <Mib/Concurrency/DistributedActorTrustManager>
#include <Mib/Concurrency/DistributedActorTestHelpers>
#include <Mib/Concurrency/DistributedTrustTestHelpers>
#include <Mib/Concurrency/DistributedActorTrustManagerDatabases/JsonDirectory>
#include <Mib/Concurrency/DistributedActorTrustManagerAuthenticationActor>
#include <Mib/Network/SSL>
#include <Mib/Encoding/JsonShortcuts>
#include <Mib/Concurrency/DistributedActorTrustManagerProxy>
#include <Mib/Concurrency/DistributedApp> // For CCommandLineControl
#include <Mib/Cryptography/Certificate>

using namespace NMib;
using namespace NMib::NConcurrency;
using namespace NMib::NContainer;
using namespace NMib::NStr;
using namespace NMib::NCryptography;
using namespace NMib::NAtomic;
using namespace NMib::NFunction;
using namespace NMib::NTest;
using namespace NMib::NStorage;
using namespace NMib::NNetwork;

#if DMibConfig_Concurrency_DebugSubscriptions
static fp64 gs_Timeout = 60.0 * gc_TimeoutMultiplier * 10.0;
#else
static fp64 gs_Timeout = 60.0 * gc_TimeoutMultiplier;
#endif

namespace NTestTrustManager
{
	struct CAuthenticationActorTestSucceed : public ICDistributedActorTrustManagerAuthenticationActor
	{
		CAuthenticationActorTestSucceed(TCWeakActor<CDistributedActorTrustManager> const &_TrustManager, CStr const &_Name);

		virtual ~CAuthenticationActorTestSucceed() = default;

		TCFuture<CAuthenticationData> f_RegisterFactor(NStr::CStr _UserID, TCSharedPointer<CCommandLineControl> _pCommandLine) override;

		auto f_SignAuthenticationRequest
			(
				TCSharedPointer<CCommandLineControl> _pCommandLine
				, CStr _Description
				, ICDistributedActorAuthenticationHandler::CSignedProperties _SignedProperties
				, TCMap<CStr, CAuthenticationData> _Factors
			)
			-> TCFuture<ICDistributedActorAuthenticationHandler::CResponse> override
		;

		auto f_VerifyAuthenticationResponse
			(
				ICDistributedActorAuthenticationHandler::CResponse _Response
				, ICDistributedActorAuthenticationHandler::CChallenge _Challenge
				, CAuthenticationData _AuthenticationData
			)
			-> TCFuture<CVerifyAuthenticationReturn> override
		;

		TCWeakActor<CDistributedActorTrustManager> const m_TrustManager;
		CStr m_Name;
	};

	CAuthenticationActorTestSucceed::CAuthenticationActorTestSucceed(TCWeakActor<CDistributedActorTrustManager> const &_TrustManager, CStr const &_Name)
		: m_TrustManager(_TrustManager)
		, m_Name(_Name)
	{
	}

	TCFuture<CAuthenticationData> CAuthenticationActorTestSucceed::f_RegisterFactor(NStr::CStr _UserID, TCSharedPointer<CCommandLineControl> _pCommandLine)
	{
		CAuthenticationData Result;
		Result.m_Category = EAuthenticationFactorCategory_None;
		Result.m_Name = m_Name;
		Result.m_PublicData["Public"] = "PublicData1";
		Result.m_PrivateData["Private"] = "PrivateData1";

		co_return fg_Move(Result);
	}

	auto CAuthenticationActorTestSucceed::f_SignAuthenticationRequest
		(
			TCSharedPointer<CCommandLineControl> _pCommandLine
			, CStr _Description
			, ICDistributedActorAuthenticationHandler::CSignedProperties _SignedProperties
			, TCMap<CStr, CAuthenticationData> _Factors
		)
		-> TCFuture<ICDistributedActorAuthenticationHandler::CResponse>
	{
		ICDistributedActorAuthenticationHandler::CResponse Response;
		for (auto const &RegisteredFactor : _Factors)
		{
			Response.m_SignedProperties = _SignedProperties;
			Response.m_Signature.f_Insert((uint8 const *)m_Name.f_GetStr(), m_Name.f_GetLen());
			Response.m_FactorID = _Factors.fs_GetKey(RegisteredFactor);
			Response.m_FactorName = RegisteredFactor.m_Name;
		}

		co_return fg_Move(Response);
	}

	auto CAuthenticationActorTestSucceed::f_VerifyAuthenticationResponse
		(
			ICDistributedActorAuthenticationHandler::CResponse _Response
			, ICDistributedActorAuthenticationHandler::CChallenge _Challenge
			, CAuthenticationData _AuthenticationData
		)
		-> TCFuture<CVerifyAuthenticationReturn>
	{
		co_return CVerifyAuthenticationReturn{bool(_Response.m_Signature == CByteVector((uint8 const *)m_Name.f_GetStr(), m_Name.f_GetLen()))};
	}

	TCFuture<void> DMibWorkaroundUBSanSectionErrors fg_TestIt(TCDistributedActorInterface<CAuthenticationActorTestSucceed> _Value)
	{
		co_return {};
	}

	struct CTestInterfaceConversion : public CActor
	{
		TCFuture<void> f_TestIt(TCDistributedActorInterface<CAuthenticationActorTestSucceed> _Value);

		TCFuture<void> f_TestIt2(TCDistributedActor<CAuthenticationActorTestSucceed> _Value);
	};

	TCFuture<void> CTestInterfaceConversion::f_TestIt(TCDistributedActorInterface<CAuthenticationActorTestSucceed> _Value)
	{
		co_return {};
	}

	TCFuture<void> CTestInterfaceConversion::f_TestIt2(TCDistributedActor<CAuthenticationActorTestSucceed> _Value)
	{
		co_await f_TestIt(fg_TempCopy(_Value));

		co_await f_TestIt(fg_TempCopy(_Value));

		co_return {};
	}

	struct CAuthenticationActorFail : public ICDistributedActorTrustManagerAuthenticationActor
	{
		CAuthenticationActorFail(TCWeakActor<CDistributedActorTrustManager> const &_TrustManager, CStr const &_Name);

		virtual ~CAuthenticationActorFail() = default;

		TCFuture<CAuthenticationData> f_RegisterFactor(NStr::CStr _UserID, TCSharedPointer<CCommandLineControl> _pCommandLine) override;

		auto f_SignAuthenticationRequest
			(
				TCSharedPointer<CCommandLineControl> _pCommandLine
				, CStr _Description
				, ICDistributedActorAuthenticationHandler::CSignedProperties _SignedProperties
				, TCMap<CStr, CAuthenticationData> _Factors
			)
			-> TCFuture<ICDistributedActorAuthenticationHandler::CResponse> override
		;

		auto f_VerifyAuthenticationResponse
			(
				ICDistributedActorAuthenticationHandler::CResponse _Response
				, ICDistributedActorAuthenticationHandler::CChallenge _Challenge
				, CAuthenticationData _AuthenticationData
			)
			-> TCFuture<CVerifyAuthenticationReturn> override
		;

		TCWeakActor<CDistributedActorTrustManager> const m_TrustManager;
		CStr m_Name;
	};

	CAuthenticationActorFail::CAuthenticationActorFail(TCWeakActor<CDistributedActorTrustManager> const &_TrustManager, CStr const &_Name)
		: m_TrustManager(_TrustManager)
		, m_Name(_Name)
	{
	}

	TCFuture<CAuthenticationData> CAuthenticationActorFail::f_RegisterFactor(NStr::CStr _UserID, TCSharedPointer<CCommandLineControl> _pCommandLine)
	{
		CAuthenticationData Result;
		Result.m_Category = EAuthenticationFactorCategory_None;
		Result.m_Name = "Test2";
		Result.m_PublicData["Public"] = "PublicData2";
		Result.m_PrivateData["Private"] = "PrivateData2";

		co_return fg_Move(Result);
	}

	auto CAuthenticationActorFail::f_SignAuthenticationRequest
		(
			TCSharedPointer<CCommandLineControl> _pCommandLine
			, CStr _Description
			, ICDistributedActorAuthenticationHandler::CSignedProperties _SignedProperties
			, TCMap<CStr, CAuthenticationData> _Factors
		)
		-> TCFuture<ICDistributedActorAuthenticationHandler::CResponse>
	{
		ICDistributedActorAuthenticationHandler::CResponse Response;
		for (auto const &RegisteredFactor : _Factors)
		{
			Response.m_SignedProperties = _SignedProperties;
			Response.m_Signature.f_Insert((uint8 const *)m_Name.f_GetStr(), m_Name.f_GetLen());
			Response.m_FactorID = _Factors.fs_GetKey(RegisteredFactor);
			Response.m_FactorName = RegisteredFactor.m_Name;
			break;
		}
		co_return fg_Move(Response);
	}

	auto CAuthenticationActorFail::f_VerifyAuthenticationResponse
		(
			ICDistributedActorAuthenticationHandler::CResponse _Response
			, ICDistributedActorAuthenticationHandler::CChallenge _Challenge
			, CAuthenticationData _AuthenticationData
		)
		-> TCFuture<CVerifyAuthenticationReturn>
	{
		co_return CVerifyAuthenticationReturn{false};
	}

	struct CDistributedActorTrustManagerAuthenticationActorFactoryTest1 : public ICDistributedActorTrustManagerAuthenticationActorFactory
	{
	private:
		CAuthenticationActorInfo operator () (TCActor<CDistributedActorTrustManager> const &_TrustManager) override;
	};

	CAuthenticationActorInfo CDistributedActorTrustManagerAuthenticationActorFactoryTest1::operator () (TCActor<CDistributedActorTrustManager> const &_TrustManager)
	{
		return CAuthenticationActorInfo{fg_ConstructActor<CAuthenticationActorTestSucceed>(_TrustManager, "Test1"), EAuthenticationFactorCategory_None};
	}

	struct CDistributedActorTrustManagerAuthenticationActorFactoryTest2 : public ICDistributedActorTrustManagerAuthenticationActorFactory
	{
	private:
		CAuthenticationActorInfo operator () (TCActor<CDistributedActorTrustManager> const &_TrustManager) override;
	};

	CAuthenticationActorInfo CDistributedActorTrustManagerAuthenticationActorFactoryTest2::operator () (TCActor<CDistributedActorTrustManager> const &_TrustManager)
	{
		return CAuthenticationActorInfo{fg_ConstructActor<CAuthenticationActorFail>(_TrustManager, "Test2"), EAuthenticationFactorCategory_None};
	}

	DMibAuthenticationFactorRegister(CDistributedActorTrustManagerAuthenticationActorFactoryTest1);
	DMibAuthenticationFactorRegister(CDistributedActorTrustManagerAuthenticationActorFactoryTest2);

	struct CDistributedActorTrustManager_Tests : public NMib::NTest::CTest
	{
		struct CTestActor : public CActor
		{
			enum EProtocolVersion : uint32
			{
				EProtocolVersion_Min       = 0x101
				, EProtocolVersion_Current = 0x101
			};

			CTestActor();

			void f_TestVoid();

			uint32 f_Test();

			uint8 f_TestPriority();
		};

		struct CTestActor2 : public CActor
		{
			enum EProtocolVersion : uint32
			{
				EProtocolVersion_Min       = 0x101
				, EProtocolVersion_Current = 0x101
			};

			CTestActor2();

			uint32 f_Test();
		};

		struct CTestActor3 : public CActor
		{
			enum EProtocolVersion : uint32
			{
				EProtocolVersion_Min       = 0x101
				, EProtocolVersion_Current = 0x101
			};

			CTestActor3();

			uint32 f_Test();
		};

		struct CState
		{
			CState
				(
					TCSharedPointer<CDefaultRunLoop> const &_pRunLoop
					, TCFunction<TCActor<ICDistributedActorTrustManagerDatabase> (CStr const &_Name)> const &_fDatabaseFactory
					, TCFunction<void ()> const &_fCleanup
					, CStr const &_NameDistinguish
					, CStr const &_RootDir
				)
			;

			~CState();

			auto f_CreateServerTrustManager(CDistributedActorTrustManager::COptions &&_Options = {.m_ReconnectDelay = 1_ms});

			auto f_CreateClientTrustManager(CDistributedActorTrustManager::COptions &&_Options = {.m_ReconnectDelay = 1_ms});

			TCVector<TCActor<CDistributedActorTrustManager>> m_TrustManagers;
			TCActor<ICDistributedActorTrustManagerDatabase> m_ServerDatabase;
			TCActor<ICDistributedActorTrustManagerDatabase> m_ClientDatabase;
			TCFunction<void ()> m_fCleanup;
			TCSharedPointer<CDefaultRunLoop> m_pRunLoop;
			CStr m_RootDir;
		};

		struct CPermissionTestState
		{
			CPermissionTestState(CState &_State, NStr::CStr const &_SocketName);

			~CPermissionTestState();

			TCActor<CDistributedActorTrustManager> f_CreateServerTrustManager(CState &_State);

			TCActor<CDistributedActorTrustManager> f_CreateClientTrustManager(CState &_State);

			TCActor<CDistributedActorTrustManager> f_InitServerTrustManager();

			TCActor<CDistributedActorTrustManager> f_InitClientTrustManager();

			template <typename tf_CKey, typename tf_CValue, typename ...tfp_CParams>
			void f_CreateMapHelper(TCMap<tf_CKey, tf_CValue> &_Return);

			template <typename tf_CKey, typename tf_CValue, typename ...tfp_CParams>
			void f_CreateMapHelper(TCMap<tf_CKey, tf_CValue> &_Return, tf_CKey &&_First, tfp_CParams && ...p_Params);

			template <typename tf_CKey, typename tf_CValue, typename ...tfp_CParams>
			TCMap<NTraits::TCRemoveReferenceAndQualifiers<tf_CKey>, NTraits::TCRemoveReferenceAndQualifiers<tf_CValue>> f_CreateMap(tf_CKey &&_First, tfp_CParams && ...p_Params);

			template <typename tf_CKey, typename tf_CValue, typename ...tfp_CParams>
			TCMap<tf_CKey, tf_CValue> f_CreateMap(tfp_CParams && ...p_Params);

			static TCMap<CStr, CPermissionRequirements> fs_CreateMap(CStr const &_Permission, CPermissionRequirements const &_Methods);

			template <typename ...tfp_CPermission>
			void f_AddPermissions(tfp_CPermission && ...p_Permissions);

			template <typename ...tfp_CPermission>
			void f_RemovePermissions(tfp_CPermission && ...p_Permissions);

			void f_AddUserPermission(CStr const &_UserID, CStr const &_Permission, CPermissionRequirements const &_Methods = {});

			void f_RemoveUserPermission(CStr const &_UserID, CStr const &_Permission);

			void f_AddHostUserPermission(CStr const &_UserID, CStr const &_Permission, CPermissionRequirements const &_Methods = {});

			void f_RemoveHostUserPermission(CStr const &_UserID, CStr const &_Permission);

			NStr::CStr m_SocketUrl;

			TCSharedPointer<CDefaultRunLoop> m_pRunLoop;

			TCActor<CDistributedActorTrustManager> m_ServerTrustManager;
			TCActor<CDistributedActorTrustManager> m_ClientTrustManager;
			CStr m_ServerHostID;
			CDistributedActorTestHelper m_ServerHelper;
			CDistributedActorTestHelper m_ClientHelper;
			CCallingHostInfo m_ServerHostInfo;

			TCActor<> m_TestActor{fg_Construct()};

			NContainer::TCMap<CPermissionIdentifiers, NContainer::TCMap<NStr::CStr, CPermissionRequirements>> m_ExpectedPermissionsEmpty;
			NContainer::TCMap<CPermissionIdentifiers, NContainer::TCMap<NStr::CStr, CPermissionRequirements>> m_ExpectedPermissions;

			NContainer::TCMap<NStr::CStr, NContainer::TCMap<CPermissionIdentifiers, CDistributedActorTrustManagerInterface::CPermissionInfo>> m_ExpectedEnumPermissionsEmpty;
			NContainer::TCMap<NStr::CStr, NContainer::TCMap<CPermissionIdentifiers, CDistributedActorTrustManagerInterface::CPermissionInfo>> m_ExpectedEnumPermissions;
			NContainer::TCMap<NStr::CStr, NContainer::TCMap<CPermissionIdentifiers, CDistributedActorTrustManagerInterface::CPermissionInfo>> m_ExpectedEnumPermissionsNoHostInfo;
		};

		static CStr fs_GetSocketUrl(CStr const &_SocketName, CStr const &_RootDir);

		void f_DoTests();

	private:
		bool fp_WaitForCondition(TCFunction<bool ()> const &_fPredicate);

		void fp_DoBasicTests
			(
				TCFunction<TCActor<ICDistributedActorTrustManagerDatabase> (CStr const &_Name)> const &_fDatabaseFactory
				, TCFunction<void ()> const &_fCleanup
				, CStr const &_RootDir
			)
		;

		void fp_DoDatabaseConversionTests();

		void fp_DoTests
			(
				TCActor<CDistributedActorTrustManager> const &_ServerTrustManager
				, TCActor<CDistributedActorTrustManager> const &_ClientTrustManager
				, TCSharedPointer<CDefaultRunLoop> const &_pRunLoop
			)
		;
	};

	CDistributedActorTrustManager_Tests::CTestActor::CTestActor()
	{
		DMibPublishActorFunction(CTestActor::f_Test);
		DMibPublishActorFunction(CTestActor::f_TestVoid);
		DMibPublishActorFunction(CTestActor::f_TestPriority);
	}

	void CDistributedActorTrustManager_Tests::CTestActor::f_TestVoid()
	{
	}

	uint32 CDistributedActorTrustManager_Tests::CTestActor::f_Test()
	{
		return 5;
	}

	// Returns the priority of the current incoming call.
	uint8 CDistributedActorTrustManager_Tests::CTestActor::f_TestPriority()
	{
		return fg_GetCallingHostInfo().f_GetCallPriority();
	}

	CDistributedActorTrustManager_Tests::CTestActor2::CTestActor2()
	{
		DMibPublishActorFunction(CTestActor2::f_Test);
	}

	uint32 CDistributedActorTrustManager_Tests::CTestActor2::f_Test()
	{
		return 5;
	}

	CDistributedActorTrustManager_Tests::CTestActor3::CTestActor3()
	{
		DMibPublishActorFunction(CTestActor3::f_Test);
	}

	uint32 CDistributedActorTrustManager_Tests::CTestActor3::f_Test()
	{
		return 5;
	}

	CDistributedActorTrustManager_Tests::CState::CState
		(
			TCSharedPointer<CDefaultRunLoop> const &_pRunLoop
			, TCFunction<TCActor<ICDistributedActorTrustManagerDatabase> (CStr const &_Name)> const &_fDatabaseFactory
			, TCFunction<void ()> const &_fCleanup
			, CStr const &_NameDistinguish
			, CStr const &_RootDir
		)
		: m_fCleanup(_fCleanup)
		, m_pRunLoop(_pRunLoop)
		, m_RootDir(_RootDir)
	{
		if (_fCleanup)
			_fCleanup();
		m_ServerDatabase = _fDatabaseFactory("Server" + _NameDistinguish);
		m_ClientDatabase = _fDatabaseFactory("Client" + _NameDistinguish);
	}

	CDistributedActorTrustManager_Tests::CState::~CState()
	{
		for (auto &Manager : m_TrustManagers)
		{
			if (!Manager->f_IsHolderDestroyed())
				Manager->f_BlockDestroy(m_pRunLoop->f_ActorDestroyLoop());
		}
		m_TrustManagers.f_Clear();

		m_ServerDatabase->f_BlockDestroy(m_pRunLoop->f_ActorDestroyLoop());
		m_ClientDatabase->f_BlockDestroy(m_pRunLoop->f_ActorDestroyLoop());
		if (m_fCleanup)
			m_fCleanup();
	}

	auto CDistributedActorTrustManager_Tests::CState::f_CreateServerTrustManager(CDistributedActorTrustManager::COptions &&_Options)
	{
		CDistributedActorTrustManager::COptions Options(fg_Move(_Options));
		Options.m_fConstructManager = [](CActorDistributionManagerInitSettings const &_Settings)
			{
				return fg_ConstructActor<CActorDistributionManager>(_Settings);
			}
		;
		Options.m_KeySetting = CDistributedActorTestKeySettings{};
		Options.m_MinimumCryptoStrength = NCryptography::ECryptoStrength::mc_EquivalentSymmetric128bit;
		Options.m_ListenFlags = NNetwork::ENetFlag_None;
		Options.m_FriendlyName = "TestServer";
		Options.m_InitialConnectionTimeout = gs_Timeout / 2;
		Options.m_bRetryOnListenFailureDuringInit = false;

		auto Manager = fg_ConstructActor<CDistributedActorTrustManager>(m_ServerDatabase, fg_Move(Options));
		m_TrustManagers.f_Insert(Manager);

		return Manager;
	}

	auto CDistributedActorTrustManager_Tests::CState::f_CreateClientTrustManager(CDistributedActorTrustManager::COptions &&_Options)
	{
		CDistributedActorTrustManager::COptions Options(fg_Move(_Options));
		Options.m_fConstructManager = [](CActorDistributionManagerInitSettings const &_Settings)
			{
				return fg_ConstructActor<CActorDistributionManager>(_Settings);
			}
		;
		Options.m_KeySetting = CDistributedActorTestKeySettings{};
		Options.m_MinimumCryptoStrength = NCryptography::ECryptoStrength::mc_EquivalentSymmetric128bit;
		Options.m_ListenFlags = NNetwork::ENetFlag_None;
		Options.m_FriendlyName = "TestClient";
		Options.m_InitialConnectionTimeout = gs_Timeout / 2;
		Options.m_bRetryOnListenFailureDuringInit = false;

		auto Manager = fg_ConstructActor<CDistributedActorTrustManager>(m_ClientDatabase, fg_Move(Options));
		m_TrustManagers.f_Insert(Manager);

		return Manager;
	}

	CDistributedActorTrustManager_Tests::CPermissionTestState::CPermissionTestState(CState &_State, NStr::CStr const &_SocketName)
		: m_SocketUrl(fs_GetSocketUrl(_SocketName, _State.m_RootDir))
		, m_ServerTrustManager{f_CreateServerTrustManager(_State)}
		, m_ClientTrustManager{f_CreateClientTrustManager(_State)}
		, m_ServerHelper{f_InitServerTrustManager(), _State.m_pRunLoop}
		, m_ClientHelper{f_InitClientTrustManager(), _State.m_pRunLoop}
		, m_ServerHostInfo({}, {}, "", CHostInfo{m_ServerHostID, m_ServerHostID}, "", 0, "TBD", "Test", nullptr, 128)
		, m_pRunLoop(_State.m_pRunLoop)
	{
		m_ExpectedPermissions[CPermissionIdentifiers::fs_GetKeyFromFileNameOld(m_ServerHostID)]["com.malterlib/Test"];
		m_ExpectedEnumPermissions["com.malterlib/Test"][CPermissionIdentifiers::fs_GetKeyFromFileNameOld(m_ServerHostID)].m_HostInfo = CHostInfo(m_ServerHostID, "TestServer");
		m_ExpectedEnumPermissionsNoHostInfo["com.malterlib/Test"][CPermissionIdentifiers::fs_GetKeyFromFileNameOld(m_ServerHostID)];
	}

	CDistributedActorTrustManager_Tests::CPermissionTestState::~CPermissionTestState()
	{
		m_ClientTrustManager->f_BlockDestroy(m_pRunLoop->f_ActorDestroyLoop());
		m_ServerTrustManager->f_BlockDestroy(m_pRunLoop->f_ActorDestroyLoop());
	}

	TCActor<CDistributedActorTrustManager> CDistributedActorTrustManager_Tests::CPermissionTestState::f_CreateServerTrustManager(CState &_State)
	{
		TCActor<CDistributedActorTrustManager> TrustManager = _State.f_CreateServerTrustManager();
		TrustManager(&CDistributedActorTrustManager::f_Initialize).f_CallSync(m_pRunLoop, gs_Timeout);
		return TrustManager;
	}

	TCActor<CDistributedActorTrustManager> CDistributedActorTrustManager_Tests::CPermissionTestState::f_CreateClientTrustManager(CState &_State)
	{
		TCActor<CDistributedActorTrustManager> TrustManager = _State.f_CreateClientTrustManager();
		TrustManager(&CDistributedActorTrustManager::f_Initialize).f_CallSync(m_pRunLoop, gs_Timeout);
		return TrustManager;
	}

	TCActor<CDistributedActorTrustManager> CDistributedActorTrustManager_Tests::CPermissionTestState::f_InitServerTrustManager()
	{
		m_ServerHostID = m_ServerTrustManager(&CDistributedActorTrustManager::f_GetHostID).f_CallSync(m_pRunLoop, gs_Timeout);

		CDistributedActorTrustManager_Address ServerAddress;
		ServerAddress.m_URL = m_SocketUrl;
		if (!m_ServerTrustManager(&CDistributedActorTrustManager::f_HasListen, ServerAddress).f_CallSync(m_pRunLoop, gs_Timeout))
			m_ServerTrustManager(&CDistributedActorTrustManager::f_AddListen, ServerAddress, 0).f_CallSync(m_pRunLoop, gs_Timeout);

		return m_ServerTrustManager;
	}

	TCActor<CDistributedActorTrustManager> CDistributedActorTrustManager_Tests::CPermissionTestState::f_InitClientTrustManager()
	{
		CDistributedActorTrustManager_Address ServerAddress;
		ServerAddress.m_URL = m_SocketUrl;

		if (!m_ClientTrustManager(&CDistributedActorTrustManager::f_HasClientConnection, ServerAddress).f_CallSync(m_pRunLoop, gs_Timeout))
		{
			auto TrustTicket = m_ServerTrustManager(&CDistributedActorTrustManager::f_GenerateConnectionTicket, ServerAddress, nullptr, nullptr).f_CallSync(m_pRunLoop, gs_Timeout);
			m_ClientTrustManager(&CDistributedActorTrustManager::f_AddClientConnection, TrustTicket.m_Ticket, gs_Timeout / 2, -1, 0).f_CallSync(m_pRunLoop, gs_Timeout);
		}

		return m_ClientTrustManager;
	}

	template <typename tf_CKey, typename tf_CValue, typename ...tfp_CParams>
	void CDistributedActorTrustManager_Tests::CPermissionTestState::f_CreateMapHelper(TCMap<tf_CKey, tf_CValue> &_Return)
	{
	}

	template <typename tf_CKey, typename tf_CValue, typename ...tfp_CParams>
	void CDistributedActorTrustManager_Tests::CPermissionTestState::f_CreateMapHelper(TCMap<tf_CKey, tf_CValue> &_Return, tf_CKey &&_First, tfp_CParams && ...p_Params)
	{
		_Return[fg_Forward<tf_CKey>(_First)];
		f_CreateMapHelper<tf_CKey, tf_CValue>(_Return, fg_Forward<tfp_CParams>(p_Params)...);
	}

	template <typename tf_CKey, typename tf_CValue, typename ...tfp_CParams>
	auto CDistributedActorTrustManager_Tests::CPermissionTestState::f_CreateMap(tf_CKey &&_First, tfp_CParams && ...p_Params)
		-> TCMap<NTraits::TCRemoveReferenceAndQualifiers<tf_CKey>, NTraits::TCRemoveReferenceAndQualifiers<tf_CValue>>
	{
		TCMap<NTraits::TCRemoveReferenceAndQualifiers<tf_CKey>, NTraits::TCRemoveReferenceAndQualifiers<tf_CValue>> Return;
		f_CreateMapHelper<NTraits::TCRemoveReferenceAndQualifiers<tf_CKey>, NTraits::TCRemoveReferenceAndQualifiers<tf_CValue>>
			(
				Return
				, fg_Forward<tf_CKey>(_First)
				, fg_Forward<tfp_CParams>(p_Params)...
			)
		;
		return Return;
	}

	template <typename tf_CKey, typename tf_CValue, typename ...tfp_CParams>
	TCMap<tf_CKey, tf_CValue> CDistributedActorTrustManager_Tests::CPermissionTestState::f_CreateMap(tfp_CParams && ...p_Params)
	{
		TCMap<tf_CKey, tf_CValue> Return;
		f_CreateMapHelper<tf_CKey, tf_CValue>(Return, fg_Forward<tfp_CParams>(p_Params)...);
		return Return;
	}

	TCMap<CStr, CPermissionRequirements> CDistributedActorTrustManager_Tests::CPermissionTestState::fs_CreateMap(CStr const &_Permission, CPermissionRequirements const &_Methods)
	{
		TCMap<CStr, CPermissionRequirements> Result;
		Result[_Permission] = _Methods;
		return Result;
	}

	template <typename ...tfp_CPermission>
	void CDistributedActorTrustManager_Tests::CPermissionTestState::f_AddPermissions(tfp_CPermission && ...p_Permissions)
	{
		m_ClientTrustManager
			(
				&CDistributedActorTrustManager::f_AddPermissions
				, CPermissionIdentifiers{m_ServerHostID, ""}
				, f_CreateMap<CStr, CPermissionRequirements>(p_Permissions...)
				, EDistributedActorTrustManagerOrderingFlag_WaitForSubscriptions
			)
			.f_CallSync(m_pRunLoop, gs_Timeout)
		;
	}

	template <typename ...tfp_CPermission>
	void CDistributedActorTrustManager_Tests::CPermissionTestState::f_RemovePermissions(tfp_CPermission && ...p_Permissions)
	{
		m_ClientTrustManager
			(
				&CDistributedActorTrustManager::f_RemovePermissions
				, CPermissionIdentifiers{m_ServerHostID, ""}
				, fg_CreateSet<CStr>(p_Permissions...)
				, EDistributedActorTrustManagerOrderingFlag_WaitForSubscriptions
			)
			.f_CallSync(m_pRunLoop, gs_Timeout)
		;
	}

	void CDistributedActorTrustManager_Tests::CPermissionTestState::f_AddUserPermission(CStr const &_UserID, CStr const &_Permission, CPermissionRequirements const &_Methods)
	{
		m_ClientTrustManager
			(
				&CDistributedActorTrustManager::f_AddPermissions
				, CPermissionIdentifiers{"", _UserID}
				, fs_CreateMap(_Permission, _Methods)
				, EDistributedActorTrustManagerOrderingFlag_WaitForSubscriptions
			)
			.f_CallSync(m_pRunLoop, gs_Timeout)
		;
	}

	void CDistributedActorTrustManager_Tests::CPermissionTestState::f_RemoveUserPermission(CStr const &_UserID, CStr const &_Permission)
	{
		m_ClientTrustManager
			(
				&CDistributedActorTrustManager::f_RemovePermissions
				, CPermissionIdentifiers{"", _UserID}
				, fg_CreateSet<CStr>(_Permission)
				, EDistributedActorTrustManagerOrderingFlag_WaitForSubscriptions
			)
			.f_CallSync(m_pRunLoop, gs_Timeout)
		;
	}

	void CDistributedActorTrustManager_Tests::CPermissionTestState::f_AddHostUserPermission(CStr const &_UserID, CStr const &_Permission, CPermissionRequirements const &_Methods)
	{
		m_ClientTrustManager
			(
				&CDistributedActorTrustManager::f_AddPermissions
				, CPermissionIdentifiers{m_ServerHostID, _UserID}
				, fs_CreateMap(_Permission, _Methods)
				, EDistributedActorTrustManagerOrderingFlag_WaitForSubscriptions
			)
			.f_CallSync(m_pRunLoop, gs_Timeout)
		;
	}

	void CDistributedActorTrustManager_Tests::CPermissionTestState::f_RemoveHostUserPermission(CStr const &_UserID, CStr const &_Permission)
	{
		m_ClientTrustManager
			(
				&CDistributedActorTrustManager::f_RemovePermissions
				, CPermissionIdentifiers{m_ServerHostID, _UserID}
				, fg_CreateSet<CStr>(_Permission)
				, EDistributedActorTrustManagerOrderingFlag_WaitForSubscriptions
			)
			.f_CallSync(m_pRunLoop, gs_Timeout)
		;
	}

	auto fg_RemoveListensBeforeReturning(TCActor<ICDistributedActorTrustManagerDatabase> _Database, TCVector<CDistributedActorTrustManager_Address> _ListensToRemove)
		-> TCFuture<TCVector<CDistributedActorTrustManager_Address>>
	{
		for (auto &Address : _ListensToRemove)
			co_await _Database(&ICDistributedActorTrustManagerDatabase::f_RemoveListenConfig, Address);

		co_return fg_Move(_ListensToRemove);
	}

	TCFuture<void> fg_WriteClientConnections(TCActor<ICDistributedActorTrustManagerDatabase> _Database, CDistributedActorTrustManager_Address _Address, CStr _FriendlyName, umint _nWrites)
	{
		NTime::CStopwatch Stopwatch{true};
		for (umint iWrite = 0; iWrite < _nWrites;)
		{
			ICDistributedActorTrustManagerDatabase::CClientConnection ClientConnection;
			ClientConnection.m_LastFriendlyName = "{} {}"_f << _FriendlyName << iWrite;

			auto Result = co_await _Database(&ICDistributedActorTrustManagerDatabase::f_SetClientConnection, _Address, fg_Move(ClientConnection)).f_Wrap();
			if (!Result)
			{
#ifdef DPlatformFamily_Windows
				// While Windows replaces a file, other processes can find it missing for a moment.
				if (Result.f_GetExceptionStr() == "No client connection for address" && Stopwatch.f_GetTime() < gs_Timeout)
				{
					co_await fg_Timeout(0.001);
					continue;
				}
#endif
				co_return Result.f_GetException();
			}

			++iWrite;
		}

		co_return {};
	}

	CStr CDistributedActorTrustManager_Tests::fs_GetSocketUrl(CStr const &_SocketName, CStr const &_RootDir)
	{
		CStr Path = NNetwork::fg_GetSafeUnixSocketPath(NFile::CFile::fs_GetProgramDirectory() / ("Sockets/TrustManagerPermissions/{}/{}.sock"_f << _RootDir << _SocketName));
		fg_TestAddCleanupPath(Path);
		return NStr::CStr::CFormat("wss://[UNIX(666):{}]/") << Path;
	}

	void CDistributedActorTrustManager_Tests::f_DoTests()
	{
		DMibTestSuite("Interface Conversion") -> TCFuture<void>
		{
			TCDistributedActor<CAuthenticationActorTestSucceed> TestEmpty;

			co_await fg_TestIt(fg_TempCopy(TestEmpty)).f_Timeout(gs_Timeout, "Timeout");

			TCActor<CTestInterfaceConversion> Actor = fg_Construct();
			co_await Actor(&CTestInterfaceConversion::f_TestIt, fg_TempCopy(TestEmpty)).f_Timeout(gs_Timeout, "Timeout");
			co_await Actor(&CTestInterfaceConversion::f_TestIt2, TestEmpty).f_Timeout(gs_Timeout, "Timeout");

			co_return {};
		};

		DMibTestCategory("Database Conversion")
		{
			fp_DoDatabaseConversionTests();
		};

		DMibTestCategory("Tests")
		{
			DMibTestSuite("Dummy Database")
			{
				fp_DoBasicTests
					(
						[](CStr const &_Name)
						{
							return fg_ConstructActor<CTrustManagerDatabaseTestHelper>();
						}
						, []
						{
						}
						, "Basic"
					)
				;
			};
			DMibTestSuite("Json Directory Database")
			{
				CStr BaseDirectory = NFile::CFile::fs_GetProgramDirectory() + "/TestTrustManager/JsonDirectoryDatabase";
				fp_DoBasicTests
					(
						[BaseDirectory](CStr const &_Name)
						{
							return fg_ConstructActor<CDistributedActorTrustManagerDatabase_JsonDirectory>(BaseDirectory + "/" + _Name);
						}
						, [BaseDirectory]
						{
							for (umint iAttempt = 0; iAttempt < 5; ++iAttempt)
							{
								try
								{
									if (NFile::CFile::fs_FileExists(BaseDirectory))
										NFile::CFile::fs_DeleteDirectoryRecursive(BaseDirectory);
									break;
								}
								catch (NFile::CExceptionFile const &)
								{
								}
							}
						}
						, "Json"
					)
				;
			};
			DMibTestSuite("Json Directory Database Shared Writes") -> TCFuture<void>
			{
				// Each database instance serializes its own writes. Separate instances can update the same record concurrently, as command-line clients do.
				CStr BaseDirectory = NFile::CFile::fs_GetProgramDirectory() / "TestTrustManager/JsonDirectoryDatabaseSharedWrites";
				fg_TestAddCleanupPath(BaseDirectory);

				{
					auto BlockingActorCheckout = fg_BlockingActor();
					co_await
						(
							g_Dispatch(BlockingActorCheckout) / [BaseDirectory]
							{
								if (NFile::CFile::fs_FileExists(BaseDirectory))
									NFile::CFile::fs_DeleteDirectoryRecursive(BaseDirectory);
							}
						)
						.f_Timeout(gs_Timeout, "Timed out removing the database directory")
					;
				}

				constexpr umint c_nInstances = 8;
				constexpr umint c_nWrites = 25;

				TCVector<TCActor<ICDistributedActorTrustManagerDatabase>> Databases;
				for (umint iInstance = 0; iInstance < c_nInstances; ++iInstance)
					Databases.f_Insert(fg_ConstructActor<CDistributedActorTrustManagerDatabase_JsonDirectory>(BaseDirectory));

				TCFutureVector<ICDistributedActorTrustManagerDatabase::CBasicConfig> BasicConfigResults;
				for (auto &Database : Databases)
					Database(&ICDistributedActorTrustManagerDatabase::f_GetBasicConfig) > BasicConfigResults;

				co_await fg_AllDone(BasicConfigResults).f_Timeout(gs_Timeout, "Timed out loading the database configurations");

				CDistributedActorTrustManager_Address Address;
				Address.m_URL = "wss://[UNIX(666):/SharedWrites.sock]/";

				ICDistributedActorTrustManagerDatabase::CClientConnection ClientConnection;
				ClientConnection.m_LastFriendlyName = "Server Initial";
				co_await Databases[0](&ICDistributedActorTrustManagerDatabase::f_AddClientConnection, Address, ClientConnection).f_Timeout(gs_Timeout, "Timed out adding client connection");

				TCFutureVector<void> WriteResults;
				for (umint iInstance = 0; iInstance < c_nInstances; ++iInstance)
					fg_WriteClientConnections(Databases[iInstance], Address, "Server {}"_f << iInstance, c_nWrites) > WriteResults;

				co_await fg_AllDone(WriteResults).f_Timeout(gs_Timeout, "Timed out writing client connections");

				// Wait for all writers so every reader should see the same final record.
				TCFutureVector<ICDistributedActorTrustManagerDatabase::CClientConnection> ReadResults;
				for (auto &Database : Databases)
					Database(&ICDistributedActorTrustManagerDatabase::f_GetClientConnection, Address) > ReadResults;

				auto ReadConnections = co_await fg_AllDone(ReadResults).f_Timeout(gs_Timeout, "Timed out reading client connections");

				// Any instance can write last, but its final write must come from the last round.
				CStr LastRoundSuffix = " {}"_f << (c_nWrites - 1);
				umint nUnexpectedReads = 0;
				for (auto &ReadConnection : ReadConnections)
				{
					if
					(
						!ReadConnection.m_LastFriendlyName.f_StartsWith("Server ")
						|| !ReadConnection.m_LastFriendlyName.f_EndsWith(LastRoundSuffix)
						|| ReadConnection.m_LastFriendlyName != ReadConnections[0].m_LastFriendlyName
					)
					{
						++nUnexpectedReads;
					}
				}

				DMibExpect(nUnexpectedReads, ==, 0u);

				auto Connections = co_await Databases[0]
					(&ICDistributedActorTrustManagerDatabase::f_EnumClientConnections, false)
					.f_Timeout(gs_Timeout, "Timed out enumerating client connections")
				;

				DMibExpect(Connections.f_GetLen(), ==, 1u);
				DMibExpectTrue(Connections.f_FindEqual(Address) != nullptr);

				{
					auto BlockingActorCheckout = fg_BlockingActor();
					auto Files = co_await
						(
							g_Dispatch(BlockingActorCheckout) / [BaseDirectory]
							{
								return NFile::CFile::fs_FindFiles(BaseDirectory / "ClientConnections/*");
							}
						)
						.f_Timeout(gs_Timeout, "Timed out listing client connection files")
					;

					DMibExpect(Files.f_GetLen(), ==, 1u);
				}

				co_return {};
			};
		};
	}

	bool CDistributedActorTrustManager_Tests::fp_WaitForCondition(TCFunction<bool ()> const &_fPredicate)
	{
		bool bTimedOut = false;

		NTime::CStopwatch Stopwatch;
		Stopwatch.f_Start();

		while (!_fPredicate())
		{
			NSys::fg_Thread_Sleep(0.01f);
			if (Stopwatch.f_GetTime() > gs_Timeout / 2)
			{
				bTimedOut = true;
				break;
			}
		}

		return bTimedOut;
	}

	void CDistributedActorTrustManager_Tests::fp_DoBasicTests
		(
			TCFunction<TCActor<ICDistributedActorTrustManagerDatabase> (CStr const &_Name)> const &_fDatabaseFactory
			, TCFunction<void ()> const &_fCleanup
			, CStr const &_RootDir
		)
	{
		{
			DMibTestPath("FixtureTeardownOnException");
			CActorRunLoopTestHelper RunLoopHelper;
			TCActor<CDistributedActorTrustManager> Server;
			TCActor<CDistributedActorTrustManager> Client;
			auto Cleanup = g_OnScopeExit / [&]
				{
					for (auto *pManager : {&Server, &Client})
					{
						if (*pManager && !(*pManager)->f_IsHolderDestroyed())
							(*pManager)->f_BlockDestroy(RunLoopHelper.m_pRunLoop->f_ActorDestroyLoop());
					}
				}
			;

			auto fAbort = [&]
				{
					CState State{RunLoopHelper.m_pRunLoop, _fDatabaseFactory, _fCleanup, {}, _RootDir};
					Server = State.f_CreateServerTrustManager();
					Client = State.f_CreateClientTrustManager();
					Server(&CDistributedActorTrustManager::f_Initialize).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
					Client(&CDistributedActorTrustManager::f_Initialize).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);

					DMibError("Abort trust-manager fixture");
				}
			;

			DMibExpectException(fAbort(), DMibErrorInstance("Abort trust-manager fixture"));
			DMibAssertTrue(Server && Client);
			DMibExpectTrue(Server->f_IsHolderDestroyed());
			DMibExpectTrue(Client->f_IsHolderDestroyed());
		}
		{
			DMibTestPath("Listens to remove that throws");
			CActorRunLoopTestHelper RunLoopHelper;

			CState State{RunLoopHelper.m_pRunLoop, _fDatabaseFactory, _fCleanup, {}, _RootDir};

			CDistributedActorTrustManager_Address SavedAddress;
			SavedAddress.m_URL = fs_GetSocketUrl("TrustSavedListen", _RootDir);
			State.m_ServerDatabase(&ICDistributedActorTrustManagerDatabase::f_GetBasicConfig).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
			State.m_ServerDatabase(&ICDistributedActorTrustManagerDatabase::f_AddListenConfig, SavedAddress, ICDistributedActorTrustManagerDatabase::CListenConfig{})
				.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
			;

			CDistributedActorTrustManager::COptions Options{.m_ReconnectDelay = 1_ms};
			Options.m_fListensToRemove = [](TCMap<CDistributedActorTrustManager_Address, ICDistributedActorTrustManagerDatabase::CListenConfig> const &_ListenConfigs)
				-> TCFuture<TCVector<CDistributedActorTrustManager_Address>>
				{
					DMibError("The listener selection callback failed");
				}
			;

			TCActor<CDistributedActorTrustManager> ServerTrustManager = State.f_CreateServerTrustManager(fg_Move(Options));
			DMibExpectException
				(
					ServerTrustManager(&CDistributedActorTrustManager::f_Initialize).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
					, DMibErrorInstanceWrapped
					(
						"Trust manager failed to initialize: Failed to select saved listeners for removal: The listener selection callback failed"
						, NException::CExceptionPointer()
					)
				)
			;
		}
		{
			DMibTestPath("Listens to remove that another instance removed");
			CActorRunLoopTestHelper RunLoopHelper;

			CState State{RunLoopHelper.m_pRunLoop, _fDatabaseFactory, _fCleanup, {}, _RootDir};

			CDistributedActorTrustManager_Address ObsoleteAddress;
			ObsoleteAddress.m_URL = fs_GetSocketUrl("TrustRemovedListen", _RootDir);
			State.m_ServerDatabase(&ICDistributedActorTrustManagerDatabase::f_GetBasicConfig).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
			State.m_ServerDatabase(&ICDistributedActorTrustManagerDatabase::f_AddListenConfig, ObsoleteAddress, ICDistributedActorTrustManagerDatabase::CListenConfig{})
				.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
			;

			// Simulate another instance removing a listener after the trust manager has listed the saved addresses.
			CDistributedActorTrustManager::COptions Options{.m_ReconnectDelay = 1_ms};
			Options.m_fListensToRemove = [Database = State.m_ServerDatabase]
				(TCMap<CDistributedActorTrustManager_Address, ICDistributedActorTrustManagerDatabase::CListenConfig> const &_ListenConfigs)
				-> TCFuture<TCVector<CDistributedActorTrustManager_Address>>
				{
					TCVector<CDistributedActorTrustManager_Address> ListensToRemove;
					for (auto &ListenConfig : _ListenConfigs)
						ListensToRemove.f_Insert(_ListenConfigs.fs_GetKey(ListenConfig));

					return fg_RemoveListensBeforeReturning(Database, fg_Move(ListensToRemove));
				}
			;

			TCActor<CDistributedActorTrustManager> ServerTrustManager = State.f_CreateServerTrustManager(fg_Move(Options));
			ServerTrustManager(&CDistributedActorTrustManager::f_Initialize).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
			DMibExpectTrue(ServerTrustManager(&CDistributedActorTrustManager::f_EnumListens).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout).f_IsEmpty());
		}
		{
			DMibTestPath("Basic");
			CActorRunLoopTestHelper RunLoopHelper;

			CState State{RunLoopHelper.m_pRunLoop, _fDatabaseFactory, _fCleanup, {}, _RootDir};

			{
				DMibTestPath("Initial");
				TCActor<CDistributedActorTrustManager> ServerTrustManager = State.f_CreateServerTrustManager();
				TCActor<CDistributedActorTrustManager> ClientTrustManager = State.f_CreateClientTrustManager();

				CStr ServerHostID = ServerTrustManager(&CDistributedActorTrustManager::f_GetHostID).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				CStr ClientHostID = ClientTrustManager(&CDistributedActorTrustManager::f_GetHostID).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);

				CDistributedActorTrustManager_Address ServerAddress;
				ServerAddress.m_URL = fs_GetSocketUrl("TrustBasic", _RootDir);
				ServerTrustManager(&CDistributedActorTrustManager::f_AddListen, ServerAddress, 0).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				DMibExpectTrue(ServerTrustManager(&CDistributedActorTrustManager::f_HasListen, ServerAddress).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout));

				auto AllListens = ServerTrustManager(&CDistributedActorTrustManager::f_EnumListens).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				NContainer::TCMap<CDistributedActorTrustManager_Address, CDistributedActorTrustManager::CListenInfo> ExpectedListens;
				ExpectedListens[ServerAddress];
				DMibExpect(AllListens, ==, ExpectedListens);

				auto TrustTicket = ServerTrustManager(&CDistributedActorTrustManager::f_GenerateConnectionTicket, ServerAddress, nullptr, nullptr)
					.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
				;

				ClientTrustManager(&CDistributedActorTrustManager::f_AddClientConnection, TrustTicket.m_Ticket, gs_Timeout / 2, -1, 0).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				DMibExpectTrue
					(
						ClientTrustManager(&CDistributedActorTrustManager::f_HasClientConnection, TrustTicket.m_Ticket.m_ServerAddress).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
					)
				;

				auto AllClientConnections = ClientTrustManager(&CDistributedActorTrustManager::f_EnumClientConnections).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				NContainer::TCMap<CDistributedActorTrustManager_Address, CDistributedActorTrustManager::CClientConnectionInfo> ExpectedClientConnections;
				{
					auto &ExpectedHostInfo = ExpectedClientConnections[TrustTicket.m_Ticket.m_ServerAddress];
					ExpectedHostInfo.m_HostInfo.m_FriendlyName = "TestServer";
					ExpectedHostInfo.m_HostInfo.m_HostID = ServerHostID;
					ExpectedHostInfo.m_ConnectionConcurrency = -1;
				}
				DMibExpect(AllClientConnections, ==, ExpectedClientConnections);

				{
					DMibTestPath("SendWindow");

					ClientTrustManager(&CDistributedActorTrustManager::f_SetClientConnectionSendWindow, TrustTicket.m_Ticket.m_ServerAddress, uint64(20) << 20)
						.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
					;

					auto Connections = ClientTrustManager(&CDistributedActorTrustManager::f_EnumClientConnections).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
					auto *pConnection = Connections.f_FindEqual(TrustTicket.m_Ticket.m_ServerAddress);
					DMibExpectTrue(pConnection != nullptr);
					if (pConnection)
						DMibExpect(pConnection->m_SendWindowBytes, ==, uint64(20) << 20);
					ExpectedClientConnections[TrustTicket.m_Ticket.m_ServerAddress].m_SendWindowBytes = uint64(20) << 20;
					DMibExpect(Connections, ==, ExpectedClientConnections);

					ServerTrustManager(&CDistributedActorTrustManager::f_SetListenSendWindow, ServerAddress, uint64(4) << 20).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);

					auto Listens = ServerTrustManager(&CDistributedActorTrustManager::f_EnumListens).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
					ExpectedListens[ServerAddress].m_SendWindowBytes = uint64(4) << 20;
					DMibExpect(Listens, ==, ExpectedListens);
					DMibExpectTrue(ServerTrustManager(&CDistributedActorTrustManager::f_HasListen, ServerAddress).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout));
				}

				fp_DoTests(ServerTrustManager, ClientTrustManager, RunLoopHelper.m_pRunLoop);

				DMibExpectTrue(ServerTrustManager(&CDistributedActorTrustManager::f_HasClient, ClientHostID).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout));

				auto AllClients = ServerTrustManager(&CDistributedActorTrustManager::f_EnumClients).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				NContainer::TCMap<CStr, CHostInfo> ExpectedClients;
				{
					auto &ExpectedHostInfo = ExpectedClients[ClientHostID];
					ExpectedHostInfo.m_FriendlyName = "TestClient";
					ExpectedHostInfo.m_HostID = ClientHostID;
				}
				DMibExpect(AllClients, ==, ExpectedClients);

				ClientTrustManager->f_BlockDestroy(RunLoopHelper.m_pRunLoop->f_ActorDestroyLoop());
				ServerTrustManager->f_BlockDestroy(RunLoopHelper.m_pRunLoop->f_ActorDestroyLoop());
			}

			{
				DMibTestPath("From database");

				TCActor<CDistributedActorTrustManager> ServerTrustManager = State.f_CreateServerTrustManager();

				CDistributedActorTrustManager_Address ServerAddress;
				ServerAddress.m_URL = fs_GetSocketUrl("TrustBasic", _RootDir);
				DMibExpectTrue(ServerTrustManager(&CDistributedActorTrustManager::f_HasListen, ServerAddress).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout));

				TCActor<CDistributedActorTrustManager> ClientTrustManager = State.f_CreateClientTrustManager();

				fp_DoTests(ServerTrustManager, ClientTrustManager, RunLoopHelper.m_pRunLoop);

				ClientTrustManager->f_BlockDestroy(RunLoopHelper.m_pRunLoop->f_ActorDestroyLoop());
				ServerTrustManager->f_BlockDestroy(RunLoopHelper.m_pRunLoop->f_ActorDestroyLoop());
			}

			{
				DMibTestPath("Change listen");
				TCActor<CDistributedActorTrustManager> ServerTrustManager = State.f_CreateServerTrustManager();

				CDistributedActorTrustManager_Address ServerAddress;
				ServerAddress.m_URL = fs_GetSocketUrl("TrustBasicChanged", _RootDir);
				ServerTrustManager(&CDistributedActorTrustManager::f_AddListen, ServerAddress, 0).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);

				CDistributedActorTrustManager_Address OldServerAddress;
				OldServerAddress.m_URL = fs_GetSocketUrl("TrustBasic", _RootDir);

				ServerTrustManager(&CDistributedActorTrustManager::f_RemoveListen, OldServerAddress).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);

				TCActor<CDistributedActorTrustManager> ClientTrustManager = State.f_CreateClientTrustManager();

				ClientTrustManager(&CDistributedActorTrustManager::f_AddAdditionalClientConnection, ServerAddress, -1, 0).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				ClientTrustManager(&CDistributedActorTrustManager::f_RemoveClientConnection, OldServerAddress, false).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);

				fp_DoTests(ServerTrustManager, ClientTrustManager, RunLoopHelper.m_pRunLoop);

				ClientTrustManager->f_BlockDestroy(RunLoopHelper.m_pRunLoop->f_ActorDestroyLoop());
				ServerTrustManager->f_BlockDestroy(RunLoopHelper.m_pRunLoop->f_ActorDestroyLoop());
			}

			{
				DMibTestPath("Remove client");
				CStr HostID;
				{
					TCActor<CDistributedActorTrustManager> ClientTrustManager = State.f_CreateClientTrustManager();
					HostID = ClientTrustManager(&CDistributedActorTrustManager::f_GetHostID).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
					ClientTrustManager->f_BlockDestroy(RunLoopHelper.m_pRunLoop->f_ActorDestroyLoop());
				}
				TCActor<CDistributedActorTrustManager> ServerTrustManager = State.f_CreateServerTrustManager();

				ServerTrustManager(&CDistributedActorTrustManager::f_RemoveClient, HostID).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);

				TCActor<CDistributedActorTrustManager> ClientTrustManager = State.f_CreateClientTrustManager();

				auto ConnectionState = ClientTrustManager(&CDistributedActorTrustManager::f_GetConnectionState).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);

				DMibAssertFalse(ConnectionState.m_Hosts.f_IsEmpty());
				DMibAssertFalse(ConnectionState.m_Hosts.f_FindAny()->m_Addresses.f_IsEmpty());

				auto &Address = *ConnectionState.m_Hosts.f_FindAny()->m_Addresses.f_FindAny();

				DMibAssertTrue(Address.m_States.f_GetLen() == 1);

				auto &ConcurrentConnectionState = Address.m_States[0];

				DMibExpectFalse(ConcurrentConnectionState.m_bConnected);
				DMibExpect(ConcurrentConnectionState.m_Error, !=, "");

				DMibExpectExceptionType(fp_DoTests(ServerTrustManager, ClientTrustManager, RunLoopHelper.m_pRunLoop), NException::CException);

				ClientTrustManager->f_BlockDestroy(RunLoopHelper.m_pRunLoop->f_ActorDestroyLoop());
				ServerTrustManager->f_BlockDestroy(RunLoopHelper.m_pRunLoop->f_ActorDestroyLoop());
			}
		}
		{
			DMibTestPath("Remove client while connected");
			CActorRunLoopTestHelper RunLoopHelper;

			CState State{RunLoopHelper.m_pRunLoop, _fDatabaseFactory, _fCleanup, {}, _RootDir};

			TCActor<CDistributedActorTrustManager> ServerTrustManager = State.f_CreateServerTrustManager();
			TCActor<CDistributedActorTrustManager> ClientTrustManager = State.f_CreateClientTrustManager();

			CDistributedActorTrustManager_Address ServerAddress;
			ServerAddress.m_URL = fs_GetSocketUrl("TrustRemoveClient", _RootDir);
			ServerTrustManager(&CDistributedActorTrustManager::f_AddListen, ServerAddress, 0).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);

			auto TrustTicket = ServerTrustManager(&CDistributedActorTrustManager::f_GenerateConnectionTicket, ServerAddress, nullptr, nullptr)
				.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
			;

			ClientTrustManager(&CDistributedActorTrustManager::f_AddClientConnection, TrustTicket.m_Ticket, gs_Timeout / 2, -1, 0).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);

			fp_DoTests(ServerTrustManager, ClientTrustManager, RunLoopHelper.m_pRunLoop);

			auto HostID = ClientTrustManager(&CDistributedActorTrustManager::f_GetHostID).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
			ServerTrustManager(&CDistributedActorTrustManager::f_RemoveClient, HostID).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);

			// The server can finish removing the client before the client records the disconnect and error
			CDistributedActorTrustManager::CConnectionState ConnectionState;
			bool bTimedOut = fp_WaitForCondition
				(
					[&]
					{
						ConnectionState = ClientTrustManager(&CDistributedActorTrustManager::f_GetConnectionState).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);

						auto *pHost = ConnectionState.m_Hosts.f_FindAny();
						if (!pHost)
							return false;

						auto *pAddress = pHost->m_Addresses.f_FindAny();
						if (!pAddress || pAddress->m_States.f_GetLen() != 1)
							return false;

						auto &State = pAddress->m_States[0];

						return !State.m_bConnected && !State.m_Error.f_IsEmpty();
					}
				)
			;

			DMibExpectFalse(bTimedOut);
			DMibAssertFalse(ConnectionState.m_Hosts.f_IsEmpty());
			DMibAssertFalse(ConnectionState.m_Hosts.f_FindAny()->m_Addresses.f_IsEmpty());

			auto &Address = *ConnectionState.m_Hosts.f_FindAny()->m_Addresses.f_FindAny();

			DMibAssertTrue(Address.m_States.f_GetLen() == 1);

			auto &ConcurrentConnectionState = Address.m_States[0];

			DMibExpectFalse(ConcurrentConnectionState.m_bConnected);
			DMibExpect(ConcurrentConnectionState.m_Error, !=, "");

			DMibExpectExceptionType(fp_DoTests(ServerTrustManager, ClientTrustManager, RunLoopHelper.m_pRunLoop), NException::CException);

			ClientTrustManager->f_BlockDestroy(RunLoopHelper.m_pRunLoop->f_ActorDestroyLoop());
			ServerTrustManager->f_BlockDestroy(RunLoopHelper.m_pRunLoop->f_ActorDestroyLoop());
		}
		{
			DMibTestPath("Disconnects");
			CActorRunLoopTestHelper RunLoopHelper;

			CState State{RunLoopHelper.m_pRunLoop, _fDatabaseFactory, _fCleanup, {}, _RootDir};

			TCActor<CDistributedActorTrustManager> ServerTrustManager = State.f_CreateServerTrustManager();
			TCActor<CDistributedActorTrustManager> ClientTrustManager = State.f_CreateClientTrustManager();

			CDistributedActorTrustManager_Address ServerAddress;
			ServerAddress.m_URL = fs_GetSocketUrl("TrustRemoveDisconnects", _RootDir);
			ServerTrustManager(&CDistributedActorTrustManager::f_AddListen, ServerAddress, 0).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);

			{
				auto TrustTicket = ServerTrustManager(&CDistributedActorTrustManager::f_GenerateConnectionTicket, ServerAddress, nullptr, nullptr)
					.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
				;
				ClientTrustManager(&CDistributedActorTrustManager::f_AddClientConnection, TrustTicket.m_Ticket, gs_Timeout / 2, -1, 0).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
			}

			CDistributedActorTestHelper ServerHelper{ServerTrustManager, RunLoopHelper.m_pRunLoop};
			CDistributedActorTestHelper ClientHelper{ClientTrustManager, RunLoopHelper.m_pRunLoop};

			ServerHelper.f_Publish<CTestActor>(ServerHelper.f_GetManager()->f_ConstructActor<CTestActor>(), "com.malterlib/Test");
			CStr Subscription = ClientHelper.f_Subscribe("com.malterlib/Test");

			TCDistributedActor<CTestActor> Actor = ClientHelper.f_GetRemoteActor<CTestActor>(Subscription);

			TCActor<CSeparateThreadActor> DispatchActor = fg_ConstructActor<CSeparateThreadActor>(fg_Construct("Dispatch"));

			CStr DispatchError;
			TCAtomic<umint> nCalls = 0;
			TCAtomic<umint> nPriorityCalls = 0;
			TCAtomic<bool> bPriorityError = false;
			TCAtomic<bool> bAbort = false;
			auto Cleanup = g_OnScopeExit / [&]
				{
					bAbort = true;
				}
			;
			fg_Dispatch
				(
					DispatchActor
					, [&]
					{
						while (!bAbort.f_Load())
						{
							try
							{
								// Interleave normal calls with priority calls
								Actor.f_CallActor(&CTestActor::f_Test)().f_CallSync(gs_Timeout / 2);
								++nCalls;

								// High priority call
								{
									CPriorityScope HighPriority(CPriorityScope::mc_PriorityHigh);
									uint8 Priority = Actor.f_CallActor(&CTestActor::f_TestPriority)().f_CallSync(gs_Timeout / 2);
									if (Priority != 64)
										bPriorityError = true;
									++nPriorityCalls;
								}

								// Low priority call
								{
									CPriorityScope LowPriority(CPriorityScope::mc_PriorityLow);
									uint8 Priority = Actor.f_CallActor(&CTestActor::f_TestPriority)().f_CallSync(gs_Timeout / 2);
									if (Priority != 192)
										bPriorityError = true;
									++nPriorityCalls;
								}
							}
							catch (NException::CException const &_Exception)
							{
								DispatchError = _Exception.f_GetErrorStr();
								break;
							}
						}
					}
				)
				.f_DiscardResult()
			;

			{
				umint ExpectedCalls = nCalls.f_Load() + 10;
				bool bTimedOutPreDisconnect = fp_WaitForCondition
					(
						[&]
						{
							return nCalls.f_Load() >= ExpectedCalls;
						}
					)
				;

				DMibExpectFalse(bTimedOutPreDisconnect);
			}

			bool bTimedOut = false;

			for (umint iReconnect = 0; iReconnect < 4 && !bTimedOut; ++iReconnect)
			{
				ClientTrustManager(&CDistributedActorTrustManager::f_RemoveClientConnection, ServerAddress, true).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);

				umint ExpectedCalls = nCalls.f_Load() + 10;

				auto TrustTicket = ServerTrustManager(&CDistributedActorTrustManager::f_GenerateConnectionTicket, ServerAddress, nullptr, nullptr)
					.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
				;
				ClientTrustManager(&CDistributedActorTrustManager::f_AddClientConnection, TrustTicket.m_Ticket, gs_Timeout / 2, -1, 0).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);

				bTimedOut = fp_WaitForCondition
					(
						[&]
						{
							return nCalls.f_Load() >= ExpectedCalls;
						}
					)
				;
			}

			bAbort = true;
			DispatchActor->f_BlockDestroy(RunLoopHelper.m_pRunLoop->f_ActorDestroyLoop());

			DMibExpect(DispatchError, ==, "");
			DMibExpect(nCalls, >, 1u);
			DMibExpect(nPriorityCalls, >, 1u);
			DMibExpectFalse(bPriorityError.f_Load());
			DMibExpectFalse(bTimedOut);

			ServerTrustManager->f_BlockDestroy(RunLoopHelper.m_pRunLoop->f_ActorDestroyLoop());
			ClientTrustManager->f_BlockDestroy(RunLoopHelper.m_pRunLoop->f_ActorDestroyLoop());
		}
		{
			// The client restarts while the server is not listening, so the result of its first connect from the database is handled
			// after the connection has been removed, whether the connect failed and retries or reached the server again
			DMibTestPath("Removed During Initial Connect");
			CActorRunLoopTestHelper RunLoopHelper;

			CState State{RunLoopHelper.m_pRunLoop, _fDatabaseFactory, _fCleanup, {}, _RootDir};

			TCActor<CDistributedActorTrustManager> ServerTrustManager = State.f_CreateServerTrustManager();
			TCActor<CDistributedActorTrustManager> ClientTrustManager = State.f_CreateClientTrustManager();

			CDistributedActorTrustManager_Address ServerAddress;
			ServerAddress.m_URL = fs_GetSocketUrl("TrustRemoveInitial", _RootDir);
			ServerTrustManager(&CDistributedActorTrustManager::f_AddListen, ServerAddress, 0).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);

			{
				auto TrustTicket = ServerTrustManager(&CDistributedActorTrustManager::f_GenerateConnectionTicket, ServerAddress, nullptr, nullptr)
					.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
				;
				ClientTrustManager(&CDistributedActorTrustManager::f_AddClientConnection, TrustTicket.m_Ticket, gs_Timeout / 2, -1, 0).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
			}

			ServerTrustManager(&CDistributedActorTrustManager::f_RemoveListen, ServerAddress).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
			ClientTrustManager->f_BlockDestroy(RunLoopHelper.m_pRunLoop->f_ActorDestroyLoop());

			ClientTrustManager = State.f_CreateClientTrustManager({.m_ReconnectDelay = 1_ms, .m_bWaitForConnectionsDuringInit = false});
			ClientTrustManager(&CDistributedActorTrustManager::f_RemoveClientConnection, ServerAddress, false).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);

			ServerTrustManager(&CDistributedActorTrustManager::f_AddListen, ServerAddress, 0).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);

			// Returns once the result of the first connect has been handled
			ClientTrustManager(&CDistributedActorTrustManager::f_WaitForInitialConnection).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);

			auto Connections = ClientTrustManager(&CDistributedActorTrustManager::f_EnumClientConnections).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
			DMibExpectTrue(Connections.f_IsEmpty());

			ServerTrustManager->f_BlockDestroy(RunLoopHelper.m_pRunLoop->f_ActorDestroyLoop());
			ClientTrustManager->f_BlockDestroy(RunLoopHelper.m_pRunLoop->f_ActorDestroyLoop());
		}
		{
			DMibTestPath("Broken Connections");
			CActorRunLoopTestHelper RunLoopHelper;

			CState State{RunLoopHelper.m_pRunLoop, _fDatabaseFactory, _fCleanup, {}, _RootDir};

			TCActor<CDistributedActorTrustManager> ServerTrustManager = State.f_CreateServerTrustManager();
			TCActor<CDistributedActorTrustManager> ClientTrustManager = State.f_CreateClientTrustManager();

			CDistributedActorTrustManager_Address ServerAddress;
			ServerAddress.m_URL = fs_GetSocketUrl("TrustBrokenConnections", _RootDir);
			ServerTrustManager(&CDistributedActorTrustManager::f_AddListen, ServerAddress, 0).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);

			{
				auto TrustTicket = ServerTrustManager(&CDistributedActorTrustManager::f_GenerateConnectionTicket, ServerAddress, nullptr, nullptr)
					.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
				;
				ClientTrustManager(&CDistributedActorTrustManager::f_AddClientConnection, TrustTicket.m_Ticket, gs_Timeout / 2, 10, 0).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
			}

			CDistributedActorTestHelper ServerHelper{ServerTrustManager, RunLoopHelper.m_pRunLoop};
			CDistributedActorTestHelper ClientHelper{ClientTrustManager, RunLoopHelper.m_pRunLoop};

			ServerHelper.f_Publish<CTestActor>(ServerHelper.f_GetManager()->f_ConstructActor<CTestActor>(), "com.malterlib/Test");
			CStr Subscription = ClientHelper.f_Subscribe("com.malterlib/Test");

			TCDistributedActor<CTestActor> Actor = ClientHelper.f_GetRemoteActor<CTestActor>(Subscription);

			TCActor<CSeparateThreadActor> DispatchActor = fg_ConstructActor<CSeparateThreadActor>(fg_Construct("Dispatch"));

			ClientTrustManager(&CDistributedActorTrustManager::f_Debug_BreakClientConnection, ServerAddress, 0.1, ESocketDebugFlag_StopProcessing)
				.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
			;
			ServerTrustManager(&CDistributedActorTrustManager::f_Debug_BreakListenConnections, ServerAddress, 0.1, ESocketDebugFlag_StopProcessing)
				.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
			;

			CStr DispatchError;
			TCAtomic<umint> nCalls = 0;
			TCAtomic<umint> nPriorityCalls = 0;
			TCAtomic<bool> bPriorityError = false;
			TCAtomic<bool> bAbort = false;
			auto Cleanup = g_OnScopeExit / [&]
				{
					bAbort = true;
				}
			;
			fg_Dispatch
				(
					DispatchActor
					, [&]
					{
						while (!bAbort.f_Load())
						{
							try
							{
								// Interleave normal calls with priority calls
								Actor.f_CallActor(&CTestActor::f_Test)().f_CallSync(gs_Timeout / 2);
								++nCalls;

								// High priority call
								{
									CPriorityScope HighPriority(CPriorityScope::mc_PriorityHigh);
									uint8 Priority = Actor.f_CallActor(&CTestActor::f_TestPriority)().f_CallSync(gs_Timeout / 2);
									if (Priority != 64)
										bPriorityError = true;
									++nPriorityCalls;
								}

								// Low priority call
								{
									CPriorityScope LowPriority(CPriorityScope::mc_PriorityLow);
									uint8 Priority = Actor.f_CallActor(&CTestActor::f_TestPriority)().f_CallSync(gs_Timeout / 2);
									if (Priority != 192)
										bPriorityError = true;
									++nPriorityCalls;
								}
							}
							catch (NException::CException const &_Exception)
							{
								DispatchError = _Exception.f_GetErrorStr();
								break;
							}
						}
					}
				)
				.f_DiscardResult()
			;

			bool bTimedOut = false;

			for (umint iBreak = 0; iBreak < 2 && !bTimedOut; ++iBreak)
			{
				ClientTrustManager
					(
						&CDistributedActorTrustManager::f_Debug_BreakClientConnection
						, ServerAddress
						, fp64(0.05) + NMisc::fg_GetRandomFloat() * fp64(0.1)
						, ESocketDebugFlag_StopProcessing
					)
					.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
				;
				ServerTrustManager
					(
						&CDistributedActorTrustManager::f_Debug_BreakListenConnections
						, ServerAddress
						, fp64(0.05) + NMisc::fg_GetRandomFloat() * fp64(0.1)
						, ESocketDebugFlag_StopProcessing
					)
					.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
				;

				umint ExpectedCalls = nCalls.f_Load() + 2;
				bTimedOut = fp_WaitForCondition
					(
						[&]
						{
							return nCalls.f_Load() >= ExpectedCalls;
						}
					)
				;
			}

			bAbort = true;
			DispatchActor->f_BlockDestroy(RunLoopHelper.m_pRunLoop->f_ActorDestroyLoop());

			DMibExpect(DispatchError, ==, "");
			DMibExpect(nCalls, >, 1u);
			DMibExpect(nPriorityCalls, >, 1u);
			DMibExpectFalse(bPriorityError.f_Load());
			DMibExpectFalse(bTimedOut);

			ServerTrustManager->f_BlockDestroy(RunLoopHelper.m_pRunLoop->f_ActorDestroyLoop());
			ClientTrustManager->f_BlockDestroy(RunLoopHelper.m_pRunLoop->f_ActorDestroyLoop());
		}
		{
			DMibTestPath("Host Cleanup");
			for (umint iHost = 0; iHost < 2; ++iHost)
			{
				DMibTestPath(iHost == 0 ? "Server" : "Client");

				CActorRunLoopTestHelper RunLoopHelper;

				CState State{RunLoopHelper.m_pRunLoop, _fDatabaseFactory, _fCleanup, {}, _RootDir};

				TCActor<CDistributedActorTrustManager> ServerTrustManager = State.f_CreateServerTrustManager();
				TCActor<CDistributedActorTrustManager> ClientTrustManager = State.f_CreateClientTrustManager();

				CDistributedActorTrustManager_Address ServerAddress;
				ServerAddress.m_URL = fs_GetSocketUrl("TrustHostCleanup", _RootDir);
				ServerTrustManager(&CDistributedActorTrustManager::f_AddListen, ServerAddress, 0).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);

				CHostInfo HostInfo;
				{
					auto TrustTicket = ServerTrustManager(&CDistributedActorTrustManager::f_GenerateConnectionTicket, ServerAddress, nullptr, nullptr)
						.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
					;
					HostInfo = ClientTrustManager(&CDistributedActorTrustManager::f_AddClientConnection, TrustTicket.m_Ticket, gs_Timeout / 2, -1, 0)
						.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
					;
				}

				CDistributedActorTestHelper ServerHelper{ServerTrustManager, RunLoopHelper.m_pRunLoop};
				CDistributedActorTestHelper ClientHelper{ClientTrustManager, RunLoopHelper.m_pRunLoop};

				ServerHelper.f_Publish<CTestActor>(ServerHelper.f_GetManager()->f_ConstructActor<CTestActor>(), "com.malterlib/Test");
				CStr Subscription = ClientHelper.f_Subscribe("com.malterlib/Test");

				TCDistributedActor<CTestActor> Actor = ClientHelper.f_GetRemoteActor<CTestActor>(Subscription);

				TCActor<CSeparateThreadActor> DispatchActor = fg_ConstructActor<CSeparateThreadActor>(fg_Construct("Dispatch"));

				CStr DispatchError;
				TCAtomic<umint> nCalls = 0;
				TCAtomic<umint> nPriorityCalls = 0;
				TCAtomic<bool> bPriorityError = false;
				TCAtomic<bool> bAbort = false;
				TCAtomic<bool> bHasError = false;
				auto Cleanup = g_OnScopeExit / [&]
					{
						bAbort = true;
					}
				;
				fg_Dispatch
					(
						DispatchActor
						, [&]
						{
							while (!bAbort.f_Load())
							{
								try
								{
									// Interleave normal calls with priority calls
									Actor.f_CallActor(&CTestActor::f_Test)().f_CallSync(gs_Timeout / 6);
									++nCalls;

									// High priority call
									{
										CPriorityScope HighPriority(CPriorityScope::mc_PriorityHigh);
										uint8 Priority = Actor.f_CallActor(&CTestActor::f_TestPriority)().f_CallSync(gs_Timeout / 6);
										if (Priority != 64)
											bPriorityError = true;
										++nPriorityCalls;
									}

									// Low priority call
									{
										CPriorityScope LowPriority(CPriorityScope::mc_PriorityLow);
										uint8 Priority = Actor.f_CallActor(&CTestActor::f_TestPriority)().f_CallSync(gs_Timeout / 6);
										if (Priority != 192)
											bPriorityError = true;
										++nPriorityCalls;
									}
								}
								catch (NException::CException const &_Exception)
								{
									DispatchError = _Exception.f_GetErrorStr();
									bHasError = true;
									break;
								}
							}
						}
					)
					.f_DiscardResult()
				;

				umint ExpectedCalls = nCalls.f_Load() + 2;
				bool bTimedOut = fp_WaitForCondition
					(
						[&]
						{
							return nCalls.f_Load() >= ExpectedCalls;
						}
					)
				;
				ServerTrustManager(&CDistributedActorTrustManager::f_Debug_SetListenServerBroken, ServerAddress, true).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				ClientTrustManager(&CDistributedActorTrustManager::f_Debug_BreakClientConnection, ServerAddress, 0.1, ESocketDebugFlag_StopProcessing)
					.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
				;
				ServerTrustManager(&CDistributedActorTrustManager::f_Debug_BreakListenConnections, ServerAddress, 0.1, ESocketDebugFlag_StopProcessing)
					.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
				;

				// Keep setup and connection handshakes outside the short host-retention window.
				auto const &CleanupManager = iHost == 0 ? ServerHelper.f_GetManager() : ClientHelper.f_GetManager();
				CleanupManager(&CActorDistributionManager::f_Debug_SetHostTimeouts, fp64(500_ms), fp64(500_ms)).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);

				bool bTimedOut2;
				if (iHost == 1)
				{
					bTimedOut2 = fp_WaitForCondition
						(
							[&]
							{
								return bHasError.f_Load();
							}
						)
					;
				}
				else
				{
					bTimedOut2 = fp_WaitForCondition
						(
							[&]
							{
								auto DebugStats = ServerTrustManager(&CDistributedActorTrustManager::f_GetConnectionsDebugStats).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
								return DebugStats.m_DebugStats.m_Hosts.f_IsEmpty();
							}
						)
					;
				}

				ServerTrustManager(&CDistributedActorTrustManager::f_Debug_SetListenServerBroken, ServerAddress, false).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);

				if (iHost == 0)
				{
					bTimedOut2 = fp_WaitForCondition
						(
							[&]
							{
								return bHasError.f_Load();
							}
						)
					;
				}

				bAbort = true;
				DispatchActor->f_BlockDestroy(RunLoopHelper.m_pRunLoop->f_ActorDestroyLoop());

				DMibTest
					(
						DMibExpr(DispatchError) == DMibExpr(("Remote host '{} [TestServer]' no longer running: Host inactivity (0.5 s)"_f << HostInfo.m_HostID).f_GetStr())
						|| DMibExpr(DispatchError) == DMibExpr(("Remote host '{} [TestServer]' no longer running: Identify with new execution ID"_f << HostInfo.m_HostID).f_GetStr())
					)
				;
				DMibExpect(nCalls, >, 1u);
				DMibExpect(nPriorityCalls, >, 1u);
				DMibExpectFalse(bPriorityError.f_Load());
				DMibExpectFalse(bTimedOut);
				DMibExpectFalse(bTimedOut2);

				ServerTrustManager->f_BlockDestroy(RunLoopHelper.m_pRunLoop->f_ActorDestroyLoop());
				ClientTrustManager->f_BlockDestroy(RunLoopHelper.m_pRunLoop->f_ActorDestroyLoop());
			}
		}
		{
			DMibTestPath("Security");
			CActorRunLoopTestHelper RunLoopHelper;

			CState State{RunLoopHelper.m_pRunLoop, _fDatabaseFactory, _fCleanup, {}, _RootDir};

			TCActor<CDistributedActorTrustManager> ServerTrustManager = State.f_CreateServerTrustManager();
			TCActor<CDistributedActorTrustManager> ClientTrustManager = State.f_CreateClientTrustManager();

			CDistributedActorTrustManager_Address ServerAddress;
			ServerAddress.m_URL = fs_GetSocketUrl("TrustSecurity", _RootDir);
			ServerTrustManager(&CDistributedActorTrustManager::f_AddListen, ServerAddress, 0).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);

			{
				auto TrustTicket = ServerTrustManager(&CDistributedActorTrustManager::f_GenerateConnectionTicket, ServerAddress, nullptr, nullptr)
					.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
				;
				ClientTrustManager(&CDistributedActorTrustManager::f_AddClientConnection, TrustTicket.m_Ticket, gs_Timeout / 2, -1, 0).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);

				ClientTrustManager(&CDistributedActorTrustManager::f_RemoveClientConnection, ServerAddress, true).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);

				// Check that you cannot reuse old ticket
				DMibExpectExceptionType
					(
						ClientTrustManager(&CDistributedActorTrustManager::f_AddClientConnection, TrustTicket.m_Ticket, gs_Timeout / 2, -1, 0)
						.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
						, NException::CException
					)
				;

				// Check that you can add trust to server, even with old client in database
				TrustTicket = ServerTrustManager(&CDistributedActorTrustManager::f_GenerateConnectionTicket, ServerAddress, nullptr, nullptr)
					.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
				;
				ClientTrustManager(&CDistributedActorTrustManager::f_AddClientConnection, TrustTicket.m_Ticket, gs_Timeout / 2, -1, 0).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
			}

			{
				DMibTestPath("Before fraudulent try");
				fp_DoTests(ServerTrustManager, ClientTrustManager, RunLoopHelper.m_pRunLoop);
			}

			TCActor<ICDistributedActorTrustManagerDatabase> Client2Database = _fDatabaseFactory("Client2");
			Client2Database(&ICDistributedActorTrustManagerDatabase::f_GetBasicConfig).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);

			{
				NDistributedActorTrustManagerDatabase::CBasicConfig BasicConfig;
				BasicConfig.m_HostID = ClientTrustManager(&CDistributedActorTrustManager::f_GetHostID).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);

				CCertificateOptions Options;
				Options.m_KeySetting = CDistributedActorTestKeySettings{};
				Options.m_CommonName = fg_Format("Malterlib Distributed Actors Root - {}", BasicConfig.m_HostID).f_Left(64);
				auto &Extension = Options.m_Extensions["MalterlibHostID"].f_Insert();
				Extension.m_bCritical = false;
				Extension.m_Value = BasicConfig.m_HostID;

				CCertificateSignOptions SignOptions;
				SignOptions.m_Days = 100 * 365;

				CCertificate::fs_GenerateSelfSignedCertAndKey(Options, BasicConfig.m_CACertificate, BasicConfig.m_CAPrivateKey, SignOptions);

				Client2Database(&ICDistributedActorTrustManagerDatabase::f_SetBasicConfig, BasicConfig).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
			}

			CDistributedActorTrustManager::COptions Options{.m_ReconnectDelay = 1_ms};
			Options.m_fConstructManager = [](CActorDistributionManagerInitSettings const &_Settings)
				{
					return fg_ConstructActor<CActorDistributionManager>(_Settings);
				}
			;
			Options.m_KeySetting = CDistributedActorTestKeySettings{};
			Options.m_MinimumCryptoStrength = NCryptography::ECryptoStrength::mc_EquivalentSymmetric128bit;
			Options.m_ListenFlags = NNetwork::ENetFlag_None;
			Options.m_FriendlyName = "ClientTrustManager2";

			TCActor<CDistributedActorTrustManager> Client2TrustManager = fg_ConstructActor<CDistributedActorTrustManager>(Client2Database, fg_Move(Options));
			State.m_TrustManagers.f_Insert(Client2TrustManager);

			auto TrustTicket2 = ServerTrustManager(&CDistributedActorTrustManager::f_GenerateConnectionTicket, ServerAddress, nullptr, nullptr)
				.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
			;
			// Test fraudulent client add
			DMibExpectExceptionType
				(
					Client2TrustManager(&CDistributedActorTrustManager::f_AddClientConnection, TrustTicket2.m_Ticket, gs_Timeout / 2, -1, 0).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
					, NException::CException
				)
			;

			{
				DMibTestPath("After fraudulent try");
				fp_DoTests(ServerTrustManager, ClientTrustManager, RunLoopHelper.m_pRunLoop);
			}
			Client2TrustManager->f_BlockDestroy(RunLoopHelper.m_pRunLoop->f_ActorDestroyLoop());
			Client2Database->f_BlockDestroy(RunLoopHelper.m_pRunLoop->f_ActorDestroyLoop());
			ClientTrustManager->f_BlockDestroy(RunLoopHelper.m_pRunLoop->f_ActorDestroyLoop());
			ServerTrustManager->f_BlockDestroy(RunLoopHelper.m_pRunLoop->f_ActorDestroyLoop());
		}
		{
			DMibTestPath("Multiple Enclaves");
			CActorRunLoopTestHelper RunLoopHelper;

			CState State{RunLoopHelper.m_pRunLoop, _fDatabaseFactory, _fCleanup, {}, _RootDir};

			TCActor<CDistributedActorTrustManager> ServerTrustManager = State.f_CreateServerTrustManager();
			TCActor<CDistributedActorTrustManager> ClientTrustManager = State.f_CreateClientTrustManager();

			CDistributedActorTrustManager_Address ServerAddress;
			ServerAddress.m_URL = fs_GetSocketUrl("TrustMultipleEnclaves", _RootDir);
			ServerTrustManager(&CDistributedActorTrustManager::f_AddListen, ServerAddress, 0).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);

			{
				auto TrustTicket = ServerTrustManager(&CDistributedActorTrustManager::f_GenerateConnectionTicket, ServerAddress, nullptr, nullptr)
					.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
				;
				ClientTrustManager(&CDistributedActorTrustManager::f_AddClientConnection, TrustTicket.m_Ticket, gs_Timeout / 2, -1, 0).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
			}
			CDistributedActorTestHelper ServerHelper{ServerTrustManager, RunLoopHelper.m_pRunLoop};
			CDistributedActorTestHelper ClientHelper{ClientTrustManager, RunLoopHelper.m_pRunLoop};

			ServerHelper.f_Publish<CTestActor>(ServerHelper.f_GetManager()->f_ConstructActor<CTestActor>(), "com.malterlib/Test");
			CStr Subscription = ClientHelper.f_Subscribe("com.malterlib/Test");
			TCDistributedActor<CTestActor> Actor = ClientHelper.f_GetRemoteActor<CTestActor>(Subscription);

#if defined(DMibSanitizerEnabled_Thread)
			umint nEnclaves = 8;
#else
			umint nEnclaves = 128;
#endif
			TCVector<TCActor<CDistributedActorTrustManager>> ClientTrustManagers;
			for (umint iEnclave = 0; iEnclave < nEnclaves; ++iEnclave)
			{
				CDistributedActorTrustManager::COptions Options{.m_ReconnectDelay = 1_ms};
				Options.m_Enclave = NCryptography::fg_RandomID();
				ClientTrustManagers.f_Insert() = State.f_CreateClientTrustManager(fg_Move(Options));
			}

			TCLinkedList<CDistributedActorTestHelper> ClientHelpers;
			TCLinkedList<TCDistributedActor<CTestActor>> ClientActors;

			for (auto &ClientManager : ClientTrustManagers)
			{
				auto &ClientHelper = ClientHelpers.f_Insert(fg_Construct(ClientManager, RunLoopHelper.m_pRunLoop));

				CStr Subscription = ClientHelper.f_Subscribe("com.malterlib/Test");
				ClientActors.f_Insert(ClientHelper.f_GetRemoteActor<CTestActor>(Subscription));
			}

			TCFutureVector<uint32> Results;

			Actor.f_CallActor(&CTestActor::f_Test)() > Results;

			for (auto &ClientActor : ClientActors)
				ClientActor.f_CallActor(&CTestActor::f_Test)() > Results;

			auto ResultsVector = fg_AllDoneWrapped(Results).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout / 6);
			for (auto &Result : ResultsVector)
				DMibExpect(*Result, ==, 5)(ETestFlag_Aggregated);

			ServerTrustManager->f_BlockDestroy(RunLoopHelper.m_pRunLoop->f_ActorDestroyLoop());
			ClientTrustManager->f_BlockDestroy(RunLoopHelper.m_pRunLoop->f_ActorDestroyLoop());
			ClientActors.f_Clear();
			ClientHelpers.f_Clear();
			for (auto &ClientManager : ClientTrustManagers)
				ClientManager->f_BlockDestroy(RunLoopHelper.m_pRunLoop->f_ActorDestroyLoop());
		}
		static constexpr auto c_WaitForSubscriptions = EDistributedActorTrustManagerOrderingFlag_WaitForSubscriptions;
		{
			DMibTestPath("Subscriptions");
			CActorRunLoopTestHelper RunLoopHelper;

			CState State{RunLoopHelper.m_pRunLoop, _fDatabaseFactory, _fCleanup, {}, _RootDir};

			TCActor<CDistributedActorTrustManager> ServerTrustManager = State.f_CreateServerTrustManager();
			TCActor<CDistributedActorTrustManager> ClientTrustManager = State.f_CreateClientTrustManager();

			CStr ServerHostID = ServerTrustManager(&CDistributedActorTrustManager::f_GetHostID).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);

			CDistributedActorTrustManager_Address ServerAddress;
			ServerAddress.m_URL = fs_GetSocketUrl("TrustSubscriptions", _RootDir);
			ServerTrustManager(&CDistributedActorTrustManager::f_AddListen, ServerAddress, 0).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);

			{
				auto TrustTicket = ServerTrustManager(&CDistributedActorTrustManager::f_GenerateConnectionTicket, ServerAddress, nullptr, nullptr)
					.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
				;
				ClientTrustManager(&CDistributedActorTrustManager::f_AddClientConnection, TrustTicket.m_Ticket, gs_Timeout / 2, -1, 0).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
			}

			CDistributedActorTestHelper ServerHelper{ServerTrustManager, RunLoopHelper.m_pRunLoop};
			CDistributedActorTestHelper ClientHelper{ClientTrustManager, RunLoopHelper.m_pRunLoop};

			TCSet<CStr> ServerHosts;
			ServerHosts[ServerHostID];

			TCSet<CStr> Published;

			{
				DMibTestPath("Namespace names");

				auto fPublish = [&](CStr const &_Namespace)
					{
						auto Publication = ServerHelper.f_Publish<CTestActor>(ServerHelper.f_GetManager()->f_ConstructActor<CTestActor>(), _Namespace);
						ServerHelper.f_Unpublish(Publication);
					}
				;

				DMibExpectException(fPublish("Test$55"), DMibErrorInstance("Invalid namespace name"));
				fPublish("Test/55");

				auto fSubscribe = [&](CStr const &_Namespace)
					{
						auto Subscription = ClientHelper.f_Subscribe(_Namespace, 0);
						ServerHelper.f_Unsubscribe(Subscription);
					}
				;

				DMibExpectException(fSubscribe("Test$55"), DMibErrorInstance("Invalid namespace name"));
				fSubscribe("Test/55");

				auto fSubscribeTrusted = [&](CStr const &_Namespace)
					{
						auto Subscription = ClientTrustManager
							(
								&CDistributedActorTrustManager::f_SubscribeTrustedActors<CTestActor>
								, _Namespace
								, RunLoopHelper.m_HelperActor
								, 0
								, TCLimitsInt<uint32>::mc_Max
							)
							.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
						;

						Subscription.f_Destroy().f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
					}
				;

				DMibExpectException(fSubscribeTrusted("Test$55"), DMibErrorInstance("Invalid namespace name"));
				fSubscribeTrusted("Test/55");

				auto fAllowNamespace = [&](CStr const &_Namespace)
					{
						ClientTrustManager(&CDistributedActorTrustManager::f_AllowHostsForNamespace, _Namespace, ServerHosts, c_WaitForSubscriptions)
							.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
						;
					}
				;
				auto fDisallowNamespace = [&](CStr const &_Namespace)
					{
						ClientTrustManager(&CDistributedActorTrustManager::f_DisallowHostsForNamespace, _Namespace, ServerHosts, c_WaitForSubscriptions)
							.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
						;
					}
				;

				DMibExpectException(fAllowNamespace("Test$55"), DMibErrorInstance("Invalid namespace name"));
				DMibExpectException(fDisallowNamespace("Test$55"), DMibErrorInstance("Invalid namespace name"));
				fAllowNamespace("Test/55");
				fDisallowNamespace("Test/55");

				fg_Dispatch
					(
						RunLoopHelper.m_HelperActor
						, []
						{
						}
					)
					.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
				;
			}
			{
				DMibTestPath("General");
				auto TrustedSubscription = ClientTrustManager
					(
						&CDistributedActorTrustManager::f_SubscribeTrustedActors<CTestActor>
						, "com.malterlib/Test"
						, RunLoopHelper.m_HelperActor
						, 0
						, TCLimitsInt<uint32>::mc_Max
					)
					.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
				;
				{
					DMibTestPath("Before publish");
					DMibAssert(TrustedSubscription.m_Actors.f_GetLen(), ==, 0);
				}
				Published[ServerHelper.f_Publish<CTestActor>(ServerHelper.f_GetManager()->f_ConstructActor<CTestActor>(), "com.malterlib/Test")];
				CStr Subscription = ClientHelper.f_Subscribe("com.malterlib/Test");

				// Make sure that queue has been processed on test actor
				fg_Dispatch
					(
						RunLoopHelper.m_HelperActor
						, []
						{
						}
					)
					.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
				;
				{
					DMibTestPath("After publish");
					DMibAssert(TrustedSubscription.m_Actors.f_GetLen(), ==, 0);
				}

				NContainer::TCMap<CStr, CDistributedActorTrustManager::CNamespacePermissions> ExpectedAllowedEnum;
				{
					auto &Host = ExpectedAllowedEnum["com.malterlib/Test"].m_AllowedHosts[ServerHostID];
					Host.m_HostID = ServerHostID;
					Host.m_FriendlyName = "TestServer";
				}
				NContainer::TCMap<CStr, CDistributedActorTrustManager::CNamespacePermissions> ExpectedAllowedEnumEmpty;

				ClientTrustManager(&CDistributedActorTrustManager::f_AllowHostsForNamespace, "com.malterlib/Test", ServerHosts, c_WaitForSubscriptions)
					.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
				;
				fg_Dispatch
					(
						RunLoopHelper.m_HelperActor
						, []
						{
						}
					)
					.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
				;
				{
					DMibTestPath("After allow");
					DMibAssert(TrustedSubscription.m_Actors.f_GetLen(), ==, 1);
					auto AllowedEnum = ClientTrustManager(&CDistributedActorTrustManager::f_EnumNamespacePermissions, true).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
					DMibExpect(AllowedEnum, ==, ExpectedAllowedEnum);
				}

				ClientTrustManager(&CDistributedActorTrustManager::f_AllowHostsForNamespace, "com.malterlib/Test", ServerHosts, c_WaitForSubscriptions)
					.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
				;
				{
					DMibTestPath("After allow again");
					DMibAssert(TrustedSubscription.m_Actors.f_GetLen(), ==, 1);
					auto AllowedEnum = ClientTrustManager(&CDistributedActorTrustManager::f_EnumNamespacePermissions, true).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
					DMibExpect(AllowedEnum, ==, ExpectedAllowedEnum);
				}

				{
					TCSet<CStr> NonExistantHosts;
					NonExistantHosts["NonHost"];
					ClientTrustManager(&CDistributedActorTrustManager::f_AllowHostsForNamespace, "com.malterlib/Test", NonExistantHosts, c_WaitForSubscriptions)
						.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
					;
					ClientTrustManager(&CDistributedActorTrustManager::f_DisallowHostsForNamespace, "com.malterlib/Test", NonExistantHosts, c_WaitForSubscriptions)
						.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
					;
				}

				ClientTrustManager(&CDistributedActorTrustManager::f_DisallowHostsForNamespace, "com.malterlib/Test", ServerHosts, c_WaitForSubscriptions)
					.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
				;
				fg_Dispatch
					(
						RunLoopHelper.m_HelperActor
						, []
						{
						}
					)
					.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
				;
				{
					DMibTestPath("After disallow");
					DMibAssert(TrustedSubscription.m_Actors.f_GetLen(), ==, 0);
					auto AllowedEnum = ClientTrustManager(&CDistributedActorTrustManager::f_EnumNamespacePermissions, true).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
					NContainer::TCMap<CStr, CDistributedActorTrustManager::CNamespacePermissions> ExpectedAllowedEnum;
					{
						auto &Host = ExpectedAllowedEnum["com.malterlib/Test"].m_DisallowedHosts[ServerHostID];
						Host.m_HostID = ServerHostID;
						Host.m_FriendlyName = "TestServer";
					}
					DMibExpect(AllowedEnum, ==, ExpectedAllowedEnum);
				}

				TrustedSubscription.f_Destroy().f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);

				{
					DMibTestPath("After clear subscription");
					auto AllowedEnum = ClientTrustManager(&CDistributedActorTrustManager::f_EnumNamespacePermissions, true).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
					DMibExpect(AllowedEnum, ==, ExpectedAllowedEnumEmpty);
				}

				ClientTrustManager(&CDistributedActorTrustManager::f_AllowHostsForNamespace, "com.malterlib/Test", ServerHosts, c_WaitForSubscriptions)
					.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
				;
				{
					DMibTestPath("After allow without subscription");
					auto AllowedEnum = ClientTrustManager(&CDistributedActorTrustManager::f_EnumNamespacePermissions, true).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
					DMibExpect(AllowedEnum, ==, ExpectedAllowedEnum);
				}

				{
					TCSet<CStr> NonExistantHosts;
					NonExistantHosts["NonHost"];
					ClientTrustManager(&CDistributedActorTrustManager::f_DisallowHostsForNamespace, "com.malterlib/Test", NonExistantHosts, c_WaitForSubscriptions)
						.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
					;
				}
				{
					DMibTestPath("After nonexistant disallow");
					auto AllowedEnum = ClientTrustManager(&CDistributedActorTrustManager::f_EnumNamespacePermissions, true).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
					DMibExpect(AllowedEnum, ==, ExpectedAllowedEnum);
				}

				ClientTrustManager(&CDistributedActorTrustManager::f_DisallowHostsForNamespace, "com.malterlib/Test", ServerHosts, c_WaitForSubscriptions)
					.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
				;
				// Test disallow without namespace
				ClientTrustManager(&CDistributedActorTrustManager::f_DisallowHostsForNamespace, "com.malterlib/Test", ServerHosts, c_WaitForSubscriptions)
					.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
				;
				{
					DMibTestPath("After double disallow");
					auto AllowedEnum = ClientTrustManager(&CDistributedActorTrustManager::f_EnumNamespacePermissions, true).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
					DMibExpect(AllowedEnum, ==, ExpectedAllowedEnumEmpty);
				}
				TrustedSubscription.f_Destroy().f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
			}
			{
				DMibTestPath("Double");
				Published[ServerHelper.f_Publish<CTestActor>(ServerHelper.f_GetManager()->f_ConstructActor<CTestActor>(), "com.malterlib/Test")];
				ClientTrustManager(&CDistributedActorTrustManager::f_AllowHostsForNamespace, "com.malterlib/Test", ServerHosts, c_WaitForSubscriptions)
					.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
				;

				CStr Subscription0 = ClientHelper.f_Subscribe("com.malterlib/Test", Published.f_GetLen());
				auto TrustedSubscription0 = ClientTrustManager
					(
						&CDistributedActorTrustManager::f_SubscribeTrustedActors<CTestActor>
						, "com.malterlib/Test"
						, RunLoopHelper.m_HelperActor
						, 0
						, TCLimitsInt<uint32>::mc_Max
					)
					.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
				;
				auto TrustedSubscription1 = ClientTrustManager
					(
						&CDistributedActorTrustManager::f_SubscribeTrustedActors<CTestActor>
						, "com.malterlib/Test"
						, RunLoopHelper.m_HelperActor
						, 0
						, TCLimitsInt<uint32>::mc_Max
					)
					.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
				;
				{
					DMibTestPath("After subscribe");
					DMibExpect(TrustedSubscription0.m_Actors.f_GetLen(), ==, 2);
					DMibExpect(TrustedSubscription1.m_Actors.f_GetLen(), ==, 2);
				}
				TrustedSubscription0.f_Destroy().f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				TrustedSubscription1.f_Destroy().f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
			}
			auto fWaitForSubscribed = [&](auto &_Subscription, umint _nSubScribed)
				{
					NTime::CStopwatch Stopwatch{true};
					umint nSubscribed = 0;
					while (Stopwatch.f_GetTime() < 10.0)
					{
						nSubscribed = fg_Dispatch
							(
								RunLoopHelper.m_HelperActor
								, [&]
								{
									return _Subscription.m_Actors.f_GetLen();
								}
							)
							.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
						;
						if (nSubscribed == _nSubScribed)
							break;
					}
					return nSubscribed;
				}
			;
			{
				DMibTestPath("Concurrent subscribe");
				ClientTrustManager(&CDistributedActorTrustManager::f_AllowHostsForNamespace, "com.malterlib/Test", ServerHosts, c_WaitForSubscriptions)
					.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
				;

				CStr Subscription0 = ClientHelper.f_Subscribe("com.malterlib/Test", Published.f_GetLen());
				auto Subscriptions =
					(
						ClientTrustManager
						(
							&CDistributedActorTrustManager::f_SubscribeTrustedActors<CTestActor>
							, "com.malterlib/Test"
							, RunLoopHelper.m_HelperActor
							, 0
							, TCLimitsInt<uint32>::mc_Max
						)
						+ ClientTrustManager
						(
							&CDistributedActorTrustManager::f_SubscribeTrustedActors<CTestActor>
							, "com.malterlib/Test"
							, RunLoopHelper.m_HelperActor
							, 0
							, TCLimitsInt<uint32>::mc_Max
						)
					)
					.f_CallSync()
				;
				auto &TrustedSubscription0 = fg_Get<0>(Subscriptions);
				auto &TrustedSubscription1 = fg_Get<1>(Subscriptions);
				{
					DMibTestPath("After subscribe");
					DMibExpect(TrustedSubscription0.m_Actors.f_GetLen(), ==, 2);
					DMibExpect(TrustedSubscription1.m_Actors.f_GetLen(), ==, 2);
				}
				TrustedSubscription0.f_Destroy().f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				TrustedSubscription1.f_Destroy().f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
			}
			{
				DMibTestPath("Publish while subscribed");
				ClientTrustManager(&CDistributedActorTrustManager::f_AllowHostsForNamespace, "com.malterlib/Test", ServerHosts, c_WaitForSubscriptions)
					.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
				;

				CStr Subscription0 = ClientHelper.f_Subscribe("com.malterlib/Test", Published.f_GetLen());
				auto TrustedSubscription0 = ClientTrustManager
					(
						&CDistributedActorTrustManager::f_SubscribeTrustedActors<CTestActor>
						, "com.malterlib/Test"
						, RunLoopHelper.m_HelperActor
						, 0
						, TCLimitsInt<uint32>::mc_Max
					)
					.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
				;
				{
					DMibTestPath("After subscribe");
					DMibExpect(TrustedSubscription0.m_Actors.f_GetLen(), ==, 2);
				}
				CStr NewPublish = ServerHelper.f_Publish<CTestActor>(ServerHelper.f_GetManager()->f_ConstructActor<CTestActor>(), "com.malterlib/Test");
				Published[NewPublish];
				DMibExpect(fWaitForSubscribed(TrustedSubscription0, 3), ==, 3);

				{
					DMibTestPath("2 types");
					auto TrustedSubscription2 = ClientTrustManager
						(
							&CDistributedActorTrustManager::f_SubscribeTrustedActors<CTestActor2>
							, "com.malterlib/Test"
							, RunLoopHelper.m_HelperActor
							, 0
							, TCLimitsInt<uint32>::mc_Max
						)
						.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
					;
					CStr NewPublish2 = ServerHelper.f_Publish<CTestActor2>(ServerHelper.f_GetManager()->f_ConstructActor<CTestActor2>(), "com.malterlib/Test");
					DMibExpect(fWaitForSubscribed(TrustedSubscription2, 1), ==, 1);
					ServerHelper.f_Unpublish(NewPublish2);
					DMibExpect(fWaitForSubscribed(TrustedSubscription2, 0), ==, 0);
					TrustedSubscription2.f_Destroy().f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				}
				{
					DMibTestPath("2 types no sub unpublish");
					auto TrustedSubscription2 = ClientTrustManager
						(
							&CDistributedActorTrustManager::f_SubscribeTrustedActors<CTestActor2>
							, "com.malterlib/Test"
							, RunLoopHelper.m_HelperActor
							, 0
							, TCLimitsInt<uint32>::mc_Max
						)
						.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
					;
					CStr NewPublish2 = ServerHelper.f_Publish<CTestActor2>(ServerHelper.f_GetManager()->f_ConstructActor<CTestActor2>(), "com.malterlib/Test");
					CStr Subscription = ClientHelper.f_Subscribe("com.malterlib/Test", Published.f_GetLen() + 1);
					DMibExpectTrue(ClientHelper.f_GetRemoteActor<CTestActor2>(Subscription));
					fg_Dispatch
						(
							RunLoopHelper.m_HelperActor
							, []
							{
							}
						)
						.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
					;
					DMibExpect(fWaitForSubscribed(TrustedSubscription2, 1), ==, 1);
					TrustedSubscription2.f_Destroy().f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
					ServerHelper.f_Unpublish(NewPublish2);
					NTime::CStopwatch Stopwatch{true};
					while (Stopwatch.f_GetTime() < 10.0)
					{
						if (!ClientHelper.f_GetRemoteActor<CTestActor2>(Subscription))
							break;
					}
					DMibExpect(fWaitForSubscribed(TrustedSubscription2, 0), ==, 0);
					fg_Dispatch
						(
							RunLoopHelper.m_HelperActor
							, []
							{
							}
						)
						.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
					;
					ClientHelper.f_Unsubscribe(Subscription);
				}
				{
					DMibTestPath("2 types not allowed");
					auto TrustedSubscription2 = ClientTrustManager
						(
							&CDistributedActorTrustManager::f_SubscribeTrustedActors<CTestActor2>
							, "com.malterlib/Test2"
							, RunLoopHelper.m_HelperActor
							, 0
							, TCLimitsInt<uint32>::mc_Max
						)
						.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
					;
					auto TrustedSubscription3 = ClientTrustManager
						(
							&CDistributedActorTrustManager::f_SubscribeTrustedActors<CTestActor>
							, "com.malterlib/Test2"
							, RunLoopHelper.m_HelperActor
							, 0
							, TCLimitsInt<uint32>::mc_Max
						)
						.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
					;
					CStr NewPublish2 = ServerHelper.f_Publish<CTestActor2>(ServerHelper.f_GetManager()->f_ConstructActor<CTestActor2>(), "com.malterlib/Test2");
					CStr NewPublish3 = ServerHelper.f_Publish<CTestActor>(ServerHelper.f_GetManager()->f_ConstructActor<CTestActor>(), "com.malterlib/Test2");
					CStr Subscription = ClientHelper.f_Subscribe("com.malterlib/Test2", 2);
					DMibExpectTrue(ClientHelper.f_GetRemoteActor<CTestActor2>(Subscription) && ClientHelper.f_GetRemoteActor<CTestActor>(Subscription));
					fg_Dispatch
						(
							RunLoopHelper.m_HelperActor
							, []
							{
							}
						)
						.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
					;
					ServerHelper.f_Unpublish(NewPublish2);
					ServerHelper.f_Unpublish(NewPublish3);
					NTime::CStopwatch Stopwatch{true};
					while (Stopwatch.f_GetTime() < 10.0)
					{
						if (!ClientHelper.f_GetRemoteActor<CTestActor2>(Subscription) && !ClientHelper.f_GetRemoteActor<CTestActor>(Subscription))
							break;
					}
					DMibExpectTrue(!ClientHelper.f_GetRemoteActor<CTestActor2>(Subscription) && !ClientHelper.f_GetRemoteActor<CTestActor>(Subscription));
					fg_Dispatch
						(
							RunLoopHelper.m_HelperActor
							, []
							{
							}
						)
						.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
					;
					ClientHelper.f_Unsubscribe(Subscription);
					TrustedSubscription2.f_Destroy().f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
					TrustedSubscription3.f_Destroy().f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				}

				ServerHelper.f_Unpublish(NewPublish);
				Published.f_Remove(NewPublish);
				DMibExpect(fWaitForSubscribed(TrustedSubscription0, 2), ==, 2);
				auto ToUnpublish = *Published.f_FindSmallest();
				ServerHelper.f_Unpublish(ToUnpublish);
				Published.f_Remove(ToUnpublish);
				DMibExpect(fWaitForSubscribed(TrustedSubscription0, 1), ==, 1);
				ToUnpublish = *Published.f_FindSmallest();
				ServerHelper.f_Unpublish(ToUnpublish);
				Published.f_Remove(ToUnpublish);
				DMibExpect(fWaitForSubscribed(TrustedSubscription0, 0), ==, 0);
				TrustedSubscription0.f_Destroy().f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
			}
			{
				DMibTestPath("2 hosts no sub");
				CState State2{RunLoopHelper.m_pRunLoop, _fDatabaseFactory, nullptr, "2", _RootDir};
				TCActor<CDistributedActorTrustManager> ServerTrustManager2 = State2.f_CreateServerTrustManager();
				CDistributedActorTestHelper ServerHelper2{ServerTrustManager, RunLoopHelper.m_pRunLoop};
				{
					CDistributedActorTrustManager_Address ServerAddress;
					ServerAddress.m_URL = fs_GetSocketUrl("Trust2HostsNoSub", _RootDir);
					ServerTrustManager2(&CDistributedActorTrustManager::f_AddListen, ServerAddress, 0).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);

					auto TrustTicket = ServerTrustManager2(&CDistributedActorTrustManager::f_GenerateConnectionTicket, ServerAddress, nullptr, nullptr)
						.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
					;
					ClientTrustManager(&CDistributedActorTrustManager::f_AddClientConnection, TrustTicket.m_Ticket, gs_Timeout / 2, -1, 0).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				}
				CStr ServerHostID2 = ServerTrustManager2(&CDistributedActorTrustManager::f_GetHostID).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				TCSet<CStr> ServerHosts2;
				ServerHosts2[ServerHostID];

				ClientTrustManager(&CDistributedActorTrustManager::f_AllowHostsForNamespace, "com.malterlib/Test3", ServerHosts, c_WaitForSubscriptions)
					.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
				;
				ClientTrustManager(&CDistributedActorTrustManager::f_AllowHostsForNamespace, "com.malterlib/Test3", ServerHosts2, c_WaitForSubscriptions)
					.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
				;
				auto TrustedSubscription2 = ClientTrustManager
					(
						&CDistributedActorTrustManager::f_SubscribeTrustedActors<CTestActor2>
						, "com.malterlib/Test3"
						, RunLoopHelper.m_HelperActor
						, 0
						, TCLimitsInt<uint32>::mc_Max
					)
					.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
				;
				CStr NewPublish2 = ServerHelper.f_Publish<CTestActor2>(ServerHelper.f_GetManager()->f_ConstructActor<CTestActor2>(), "com.malterlib/Test3");
				CStr NewPublish3 = ServerHelper2.f_Publish<CTestActor2>(ServerHelper2.f_GetManager()->f_ConstructActor<CTestActor2>(), "com.malterlib/Test3");
				CStr Subscription = ClientHelper.f_Subscribe("com.malterlib/Test3", 2);
				DMibExpectTrue(ClientHelper.f_GetRemoteActor<CTestActor2>(Subscription));
				ServerHelper.f_Unpublish(NewPublish2);
				ServerHelper2.f_Unpublish(NewPublish3);
				NTime::CStopwatch Stopwatch{true};
				while (Stopwatch.f_GetTime() < 10.0)
				{
					if (!ClientHelper.f_GetRemoteActor<CTestActor2>(Subscription))
						break;
				}
				DMibExpectFalse(ClientHelper.f_GetRemoteActor<CTestActor2>(Subscription));
				ClientTrustManager(&CDistributedActorTrustManager::f_DisallowHostsForNamespace, "com.malterlib/Test3", ServerHosts, c_WaitForSubscriptions)
					.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
				;
				ServerTrustManager2->f_BlockDestroy(RunLoopHelper.m_pRunLoop->f_ActorDestroyLoop());
				TrustedSubscription2.f_Destroy().f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
			}
			{
				DMibTestPath("Subscribe stress");
				TCFutureVector<TCOptional<TCFuture<TCTrustedActorSubscription<CTestActor>>>> Dispatches;
				TCFutureVector<TCTrustedActorSubscription<CTestActor>> SubscribesFutures;
#if DMibConfig_RefCountDebugging || defined(DMibSanitizerEnabled_Thread)
				constexpr umint c_nLoops = 100;
#elif DMibConfig_Concurrency_DebugSubscriptions
				constexpr umint c_nLoops = 10000;
#else
				constexpr umint c_nLoops = 100000;
#endif
				SubscribesFutures.f_SetLen(c_nLoops);
				Dispatches.f_SetLen(c_nLoops);

				DMibLog(Info, "Starting Stress {}", c_nLoops);

				for (umint iLoop = 0; iLoop < c_nLoops; ++iLoop)
				{
					fg_ConcurrentDispatch
						(
							[ClientTrustManager, HelperActor = RunLoopHelper.m_HelperActor] -> TCOptional<TCFuture<TCTrustedActorSubscription<CTestActor>>>
							{
								return ClientTrustManager.f_Bind<&CDistributedActorTrustManager::f_SubscribeTrustedActors<CTestActor>>
									(
										"com.malterlib/Test"
										, HelperActor
										, 0
										, TCLimitsInt<uint32>::mc_Max
									)
									.f_Call()
								;
							}
						)
						> Dispatches
					;
				}

				for (auto &Dispatch : fg_AllDone(Dispatches).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout))
					fg_Move(*Dispatch) > SubscribesFutures;

				fg_Dispatch
					(
						RunLoopHelper.m_HelperActor
						, []
						{
						}
					)
					.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
				;
				ClientTrustManager(&CDistributedActorTrustManager::f_AllowHostsForNamespace, "com.malterlib/Test", ServerHosts, c_WaitForSubscriptions)
					.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
				;
				ClientTrustManager(&CDistributedActorTrustManager::f_DisallowHostsForNamespace, "com.malterlib/Test", ServerHosts, c_WaitForSubscriptions)
					.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
				;
				auto Subscribes = fg_AllDone(SubscribesFutures).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				TCFutureVector<void> Destroys;
				for (auto &Subscribe : Subscribes)
					fg_Move(Subscribe).f_Destroy() > Destroys;
				fg_AllDone(Destroys).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);

				DMibLog(Info, "Ending Stress {}", c_nLoops);
			}
			{
				DMibTestPath("Notifications");
				TCSharedPointer<NAtomic::TCAtomic<umint>> pActorCount = fg_Construct(umint(0));
				CStr Published = ServerHelper.f_Publish<CTestActor>(ServerHelper.f_GetManager()->f_ConstructActor<CTestActor>(), "com.malterlib/Test");
				CStr Subscription0 = ClientHelper.f_Subscribe("com.malterlib/Test");
				TCSharedPointer<TCTrustedActorSubscription<CTestActor>> pTrustedSubscription0 = fg_Construct
					(
						ClientTrustManager
						(
							&CDistributedActorTrustManager::f_SubscribeTrustedActors<CTestActor>
							, "com.malterlib/Test"
							, RunLoopHelper.m_HelperActor
							, 0
							, TCLimitsInt<uint32>::mc_Max
						)
						.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
					)
				;
				{
					DMibTestPath("After subscribe");
					DMibExpect(pTrustedSubscription0->m_Actors.f_GetLen(), ==, 0);
				}
				TCSharedPointer<bool> pExited = fg_Construct(false);
				auto Cleanup = g_OnScopeExit / [&]
					{
						*pExited = true;
					}
				;
				fg_Dispatch
					(
						[pTrustedSubscription0, pActorCount, pExited]() -> TCFuture<void>
						{
							auto OnResume = co_await fg_OnResume
								(
									[pExited]() -> NException::CExceptionPointer
									{
										if (*pExited)
											return DMibErrorInstance("Aborted");
										return {};
									}
								)
							;

							co_await pTrustedSubscription0->f_OnActor
								(
									g_ActorFunctor / [pActorCount](TCDistributedActor<CTestActor> _Actor, CTrustedActorInfo _ActorInfo) -> TCFuture<void>
									{
										++*pActorCount;

										co_return {};
									}
									, g_ActorFunctor / [pActorCount](TCWeakDistributedActor<CActor> _Actor, CTrustedActorInfo _ActorInfo) -> TCFuture<void>
									{
										--*pActorCount;

										co_return {};
									}
								)
							;

							co_return {};
						}
					)
					.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
				;

				ClientTrustManager(&CDistributedActorTrustManager::f_AllowHostsForNamespace, "com.malterlib/Test", ServerHosts, c_WaitForSubscriptions)
					.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
				;
				fg_Dispatch
					(
						RunLoopHelper.m_HelperActor
						, []
						{
						}
					)
					.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
				;

				{
					DMibTestPath("After allow");
					DMibExpect(pTrustedSubscription0->m_Actors.f_GetLen(), ==, 1);
					DMibExpect(pActorCount->f_Load(), ==, 1);
				}

				ClientTrustManager(&CDistributedActorTrustManager::f_DisallowHostsForNamespace, "com.malterlib/Test", ServerHosts, c_WaitForSubscriptions)
					.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
				;
				fg_Dispatch
					(
						RunLoopHelper.m_HelperActor
						, []
						{
						}
					)
					.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
				;

				{
					DMibTestPath("After disallow");
					DMibExpect(pTrustedSubscription0->m_Actors.f_GetLen(), ==, 0);
					DMibExpect(pActorCount->f_Load(), ==, 0);
				}
				pTrustedSubscription0->f_Destroy().f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
			}

			ClientTrustManager->f_BlockDestroy(RunLoopHelper.m_pRunLoop->f_ActorDestroyLoop());
			ServerTrustManager->f_BlockDestroy(RunLoopHelper.m_pRunLoop->f_ActorDestroyLoop());
		}
		{
			DMibTestPath("Permissions");
			CActorRunLoopTestHelper RunLoopHelper;

			CState State{RunLoopHelper.m_pRunLoop, _fDatabaseFactory, _fCleanup, {}, _RootDir};

			CPermissionTestState TestState{State, "Permissions"};

			{
				DMibTestPath("General");
				auto TrustedSubscription = TestState.m_ClientTrustManager
					(
						&CDistributedActorTrustManager::f_SubscribeToPermissions
						, fg_CreateVector<CStr>("com.malterlib/Test", "com.malterlib/Test2")
						, TestState.m_TestActor
					)
					.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
				;
				{
					DMibTestPath("Before add permission");
					auto &Permissions = TrustedSubscription.f_GetPermissions();
					DMibAssert(Permissions, ==, TestState.m_ExpectedPermissionsEmpty);
					DMibAssertFalse
						(
							TrustedSubscription.f_HasPermission("Before add permission", {"com.malterlib/Test"}, TestState.m_ServerHostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
						)
					;
					auto EnumPermissions = TestState.m_ClientTrustManager(&CDistributedActorTrustManager::f_EnumPermissions, true)
						.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
						.m_Permissions
					;
					DMibAssert(EnumPermissions, ==, TestState.m_ExpectedEnumPermissionsEmpty);
					auto EnumPermissionsNoHostInfo = TestState.m_ClientTrustManager(&CDistributedActorTrustManager::f_EnumPermissions, false)
						.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
						.m_Permissions
					;
					DMibAssert(EnumPermissionsNoHostInfo, ==, TestState.m_ExpectedEnumPermissionsEmpty);
				}

				TestState.f_AddPermissions("com.malterlib/Test");
				TestState.f_AddPermissions("com.malterlib/Test");
				{
					DMibTestPath("After add permission");
					auto &Permissions = TrustedSubscription.f_GetPermissions();
					DMibAssert(Permissions, ==, TestState.m_ExpectedPermissions);
					DMibAssertTrue
						(
							TrustedSubscription.f_HasPermission("After add permission", {"com.malterlib/Test"}, TestState.m_ServerHostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
						)
					;
					auto EnumPermissions = TestState.m_ClientTrustManager(&CDistributedActorTrustManager::f_EnumPermissions, true)
						.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
						.m_Permissions
					;
					DMibAssert(EnumPermissions, ==, TestState.m_ExpectedEnumPermissions);
					auto EnumPermissionsNoHostInfo = TestState.m_ClientTrustManager(&CDistributedActorTrustManager::f_EnumPermissions, false)
						.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
						.m_Permissions
					;
					DMibAssert(EnumPermissionsNoHostInfo, ==, TestState.m_ExpectedEnumPermissionsNoHostInfo);
				}

				TestState.f_RemovePermissions("com.malterlib/Test");
				TestState.f_RemovePermissions("com.malterlib/Test");
				{
					DMibTestPath("After remove permission");
					auto &Permissions = TrustedSubscription.f_GetPermissions();
					DMibAssert(Permissions, ==, TestState.m_ExpectedPermissionsEmpty);
					DMibAssertFalse
						(
							TrustedSubscription.f_HasPermission("After remove permission", {"com.malterlib/Test"}, TestState.m_ServerHostInfo)
							.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
						)
					;
					auto EnumPermissions = TestState.m_ClientTrustManager(&CDistributedActorTrustManager::f_EnumPermissions, true)
						.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
						.m_Permissions
					;
					DMibAssert(EnumPermissions, ==, TestState.m_ExpectedEnumPermissionsEmpty);
					auto EnumPermissionsNoHostInfo = TestState.m_ClientTrustManager(&CDistributedActorTrustManager::f_EnumPermissions, false)
						.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
						.m_Permissions
					;
					DMibAssert(EnumPermissionsNoHostInfo, ==, TestState.m_ExpectedEnumPermissionsEmpty);
				}

				TestState.f_AddPermissions("com.malterlib/Test", "com.malterlib/Test2");
				{
					DMibTestPath("After add double permissions");
					[[maybe_unused]] auto &Permissions = TrustedSubscription.f_GetPermissions();
					DMibAssertTrue
						(
							TrustedSubscription.f_HasPermission("After add double permissions", {"com.malterlib/Test"}, TestState.m_ServerHostInfo)
							.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
						)
					;
					DMibAssertTrue
						(
							TrustedSubscription.f_HasPermission("After add double permissions", {"com.malterlib/Test2"}, TestState.m_ServerHostInfo)
							.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
						)
					;
				}
				TestState.f_RemovePermissions("com.malterlib/Test");
				TestState.f_RemovePermissions("com.malterlib/Test");
				TestState.f_RemovePermissions("com.malterlib/Test2");
				{
					DMibTestPath("After remove double permission");
					auto &Permissions = TrustedSubscription.f_GetPermissions();
					DMibAssert(Permissions, ==, TestState.m_ExpectedPermissionsEmpty);
				}
				TestState.f_AddPermissions("com.malterlib/Test3");
				{
					DMibTestPath("After add irrelevant permission");
					auto &Permissions = TrustedSubscription.f_GetPermissions();
					DMibAssert(Permissions, ==, TestState.m_ExpectedPermissionsEmpty);
				}
				TestState.f_RemovePermissions("com.malterlib/Test3");
			}
			{
				DMibTestPath("Double wildcards");
				auto TrustedSubscription = TestState.m_ClientTrustManager
					(
						&CDistributedActorTrustManager::f_SubscribeToPermissions
						, fg_CreateVector<CStr>("*", "*", "com.malterlib/Test*")
						, TestState.m_TestActor
					)
					.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
				;

				TestState.f_AddPermissions("com.malterlib/Test", "com.malterlib/Test2");
				{
					DMibTestPath("After add double permissions");
					[[maybe_unused]] auto &Permissions = TrustedSubscription.f_GetPermissions();
					DMibAssertTrue
						(
							TrustedSubscription.f_HasPermission("After add double permissions", {"com.malterlib/Test"}, TestState.m_ServerHostInfo)
							.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
						)
					;
					DMibAssertTrue
						(
							TrustedSubscription.f_HasPermission("After add double permissions", {"com.malterlib/Test2"}, TestState.m_ServerHostInfo)
							.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
						)
					;
				}
				TestState.f_RemovePermissions("com.malterlib/Test");
				TestState.f_RemovePermissions("com.malterlib/Test");
				TestState.f_RemovePermissions("com.malterlib/Test2");
				{
					DMibTestPath("After remove double permission");
					auto &Permissions = TrustedSubscription.f_GetPermissions();
					DMibAssert(Permissions, ==, TestState.m_ExpectedPermissionsEmpty);
				}
			}
			{
				DMibTestPath("Notifications");
				auto TrustedSubscription = TestState.m_ClientTrustManager
					(
						&CDistributedActorTrustManager::f_SubscribeToPermissions
						, fg_CreateVector<CStr>("*", "*", "com.malterlib/Test*")
						, TestState.m_TestActor
					)
					.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
				;

				TCSharedPointer<NAtomic::TCAtomic<umint>> pPermissionCount = fg_Construct(umint(0));
				TrustedSubscription.f_OnPermissionsAdded
					(
						g_ActorFunctorWeak / [pPermissionCount](CPermissionIdentifiers _Identity, TCMap<CStr, CPermissionRequirements> _PermissionsAdded) -> TCFuture<void>
						{
							pPermissionCount->f_FetchAdd(_PermissionsAdded.f_GetLen());

							co_return {};
						}
					)
				;
				TrustedSubscription.f_OnPermissionsRemoved
					(
						g_ActorFunctorWeak / [pPermissionCount](CPermissionIdentifiers _Identity, TCSet<CStr> _Permissions) -> TCFuture<void>
						{
							pPermissionCount->f_FetchSub(_Permissions.f_GetLen());

							co_return {};
						}
					)
				;

				TestState.f_AddPermissions("com.malterlib/Test", "com.malterlib/Test2");
				{
					DMibTestPath("After add double permissions");
					DMibExpectTrue
						(
							TrustedSubscription.f_HasPermission("After add double permissions", {"com.malterlib/Test"}, TestState.m_ServerHostInfo)
							.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
						)
					;
					DMibExpectTrue
						(
							TrustedSubscription.f_HasPermission("After add double permissions", {"com.malterlib/Test2"}, TestState.m_ServerHostInfo)
							.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
						)
					;
					DMibExpect(pPermissionCount->f_Load(), ==, 2);
				}
				TestState.f_RemovePermissions("com.malterlib/Test");
				TestState.f_RemovePermissions("com.malterlib/Test");
				TestState.f_RemovePermissions("com.malterlib/Test2");
				{
					DMibTestPath("After remove double permission");
					auto &Permissions = TrustedSubscription.f_GetPermissions();
					DMibAssert(Permissions, ==, TestState.m_ExpectedPermissionsEmpty);
					DMibExpect(pPermissionCount->f_Load(), ==, 0);
				}
			}
			{
				DMibTestPath("Registered permissions");
				TestState.f_AddPermissions("com.malterlib/Test");
				{
					DMibTestPath("After add permission");
					auto EnumPermissions = TestState.m_ClientTrustManager(&CDistributedActorTrustManager::f_EnumPermissions, true)
						.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
						.m_Permissions
					;
					DMibAssert(EnumPermissions, ==, TestState.m_ExpectedEnumPermissions);
					auto EnumPermissionsNoHostInfo = TestState.m_ClientTrustManager(&CDistributedActorTrustManager::f_EnumPermissions, false)
						.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
						.m_Permissions
					;
					DMibAssert(EnumPermissionsNoHostInfo, ==, TestState.m_ExpectedEnumPermissionsNoHostInfo);
				}

				TestState.m_ClientTrustManager(&CDistributedActorTrustManager::f_RegisterPermissions, fg_CreateSet<CStr>("com.malterlib/Test5"))
					.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
				;
				{
					DMibTestPath("After register permission");
					auto EnumPermissions = TestState.m_ClientTrustManager(&CDistributedActorTrustManager::f_EnumPermissions, true)
						.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
						.m_Permissions
					;
					auto ExpectedEnumPermissions2 = TestState.m_ExpectedEnumPermissions;
					ExpectedEnumPermissions2["com.malterlib/Test5"];
					DMibAssert(EnumPermissions, ==, ExpectedEnumPermissions2);
					auto EnumPermissionsNoHostInfo = TestState.m_ClientTrustManager(&CDistributedActorTrustManager::f_EnumPermissions, false)
						.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
						.m_Permissions
					;
					auto ExpectedEnumPermissionsNoHostInfo2 = TestState.m_ExpectedEnumPermissionsNoHostInfo;
					ExpectedEnumPermissionsNoHostInfo2["com.malterlib/Test5"];
					DMibAssert(EnumPermissionsNoHostInfo, ==, ExpectedEnumPermissionsNoHostInfo2);
				}

				TestState.m_ClientTrustManager(&CDistributedActorTrustManager::f_UnregisterPermissions, fg_CreateSet<CStr>("com.malterlib/Test5"))
					.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
				;
				{
					DMibTestPath("After unregister permission");
					auto EnumPermissions = TestState.m_ClientTrustManager(&CDistributedActorTrustManager::f_EnumPermissions, true)
						.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
						.m_Permissions
					;
					DMibAssert(EnumPermissions, ==, TestState.m_ExpectedEnumPermissions);
					auto EnumPermissionsNoHostInfo = TestState.m_ClientTrustManager(&CDistributedActorTrustManager::f_EnumPermissions, false)
						.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
						.m_Permissions
					;
					DMibAssert(EnumPermissionsNoHostInfo, ==, TestState.m_ExpectedEnumPermissionsNoHostInfo);
				}
				TestState.f_RemovePermissions("com.malterlib/Test");
			}
		}
		{
			DMibTestPath("Permissions Database");
			CActorRunLoopTestHelper RunLoopHelper;

			CState State{RunLoopHelper.m_pRunLoop, _fDatabaseFactory, _fCleanup, {}, _RootDir};
			{
				DMibTestPath("Setup");
				CPermissionTestState TestState{State, "PermissionsDatabase"};
				auto TrustedSubscription = TestState.m_ClientTrustManager
					(
						&CDistributedActorTrustManager::f_SubscribeToPermissions
						, fg_CreateVector<CStr>("com.malterlib/Test*")
						, TestState.m_TestActor
					)
					.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
				;
				TestState.f_AddPermissions("com.malterlib/Test", "com.malterlib/Test2", "com.malterlib/Test3");
				DMibAssertTrue(TrustedSubscription.f_HasPermission("Setup", {"com.malterlib/Test"}, TestState.m_ServerHostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout));
				DMibAssertTrue(TrustedSubscription.f_HasPermission("Setup", {"com.malterlib/Test2"}, TestState.m_ServerHostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout));
				DMibAssertTrue(TrustedSubscription.f_HasPermission("Setup", {"com.malterlib/Test3"}, TestState.m_ServerHostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout));
			}
			{
				DMibTestPath("After Reload");
				CPermissionTestState TestState{State, "PermissionsDatabase"};
				auto TrustedSubscription = TestState.m_ClientTrustManager
					(
						&CDistributedActorTrustManager::f_SubscribeToPermissions
						, fg_CreateVector<CStr>("com.malterlib/Test*")
						, TestState.m_TestActor
					)
					.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
				;
				DMibAssertTrue(TrustedSubscription.f_HasPermission("After Reload", {"com.malterlib/Test"}, TestState.m_ServerHostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout));
				DMibAssertTrue(TrustedSubscription.f_HasPermission("After Reload", {"com.malterlib/Test2"}, TestState.m_ServerHostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout));
				DMibAssertTrue(TrustedSubscription.f_HasPermission("After Reload", {"com.malterlib/Test3"}, TestState.m_ServerHostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout));

				TestState.f_RemovePermissions("com.malterlib/Test2", "com.malterlib/Test3");

				{
					DMibTestPath("After Remove");
					DMibAssertTrue(TrustedSubscription.f_HasPermission("After Remove", {"com.malterlib/Test"}, TestState.m_ServerHostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout));
					DMibAssertFalse
						(
							TrustedSubscription.f_HasPermission("After Remove", {"com.malterlib/Test2"}, TestState.m_ServerHostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
						)
					;
					DMibAssertFalse
						(
							TrustedSubscription.f_HasPermission("After Remove", {"com.malterlib/Test3"}, TestState.m_ServerHostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
						)
					;
				}
			}
			{
				DMibTestPath("After Remove Reload");
				CPermissionTestState TestState{State, "PermissionsDatabase"};
				auto TrustedSubscription = TestState.m_ClientTrustManager
					(
						&CDistributedActorTrustManager::f_SubscribeToPermissions
						, fg_CreateVector<CStr>("com.malterlib/Test*")
						, TestState.m_TestActor
					)
					.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
				;
				DMibAssertTrue
					(
						TrustedSubscription.f_HasPermission("After Remove Reload", {"com.malterlib/Test"}, TestState.m_ServerHostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
					)
				;
				DMibAssertFalse
					(
						TrustedSubscription.f_HasPermission("After Remove Reload", {"com.malterlib/Test2"}, TestState.m_ServerHostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
					)
				;
				DMibAssertFalse
					(
						TrustedSubscription.f_HasPermission("After Remove Reload", {"com.malterlib/Test3"}, TestState.m_ServerHostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
					)
				;
			}
		}
		{
			DMibTestPath("User Database");
			CActorRunLoopTestHelper RunLoopHelper;

			using CMetadata = TCMap<CStr, NEncoding::CEJsonSorted>;
			using CKeys = TCSet<CStr>;
			TCSharedPointer<CCommandLineControl> pCommandLine;
			CState State{RunLoopHelper.m_pRunLoop, _fDatabaseFactory, _fCleanup, {}, _RootDir};
			CStr const ID1 = "2YAzJPcR2K5QMbJYP";
			CStr const ID2 = "DPYQEvAqw4RQhXRYe";
			CStr const ID3 = "JNsXrbgP3dL6xuFXm";
			CStr const ID4 = "Tao5Dmb6FpMzTCQyD";
			CStr const ID5 = "RSZFNPB5mFEANtCNd";
			TCOptional<NStr::CStr> UnsetUserName;

			CMetadata Empty;
			CMetadata Metadata2{{"Key", "Value"}};
			CMetadata Metadata3{{"Key2", "FunkyStuff"}};
			Metadata3["Key1"] = _=
				{
					"Key1"_= "NewValue1"
					, "Key2"_= "Value2"
				}
			;
			CMetadata Metadata4{{"Key0", "Value0"}};
			Metadata4["Key1"] = "Value1";

			TCSet<CStr> NoRemove;
			{
				DMibTestPath("Initial");
				CPermissionTestState TestState{State, "UserDatabase"};

				TestState.m_ServerTrustManager(&CDistributedActorTrustManager::f_AddUser, ID1, "User1").f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				TestState.m_ServerTrustManager(&CDistributedActorTrustManager::f_AddUser, ID2, "User2").f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				TestState.m_ServerTrustManager(&CDistributedActorTrustManager::f_AddUser, ID3, "User3").f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				TestState.m_ServerTrustManager(&CDistributedActorTrustManager::f_AddUser, ID4, "User4").f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);

				DMibExpectException
					(
						TestState.m_ServerTrustManager(&CDistributedActorTrustManager::f_AddUser, ID1, "User1 again").f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
						, DMibErrorInstance("User '2YAzJPcR2K5QMbJYP' already exists")
					)
				;
				DMibExpectException
					(
						TestState.m_ServerTrustManager(&CDistributedActorTrustManager::f_AddUser, "**COOL**", "Invalid ID").f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
						, DMibErrorInstance("Invalid user ID")
					)
				;

				auto AllUsers = TestState.m_ServerTrustManager(&CDistributedActorTrustManager::f_EnumUsers, true).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);

				DMibExpect(AllUsers.f_GetLen(), ==, 4);
				DMibExpect(AllUsers[ID1].m_UserName, ==, "User1");
				DMibExpect(AllUsers[ID2].m_UserName, ==, "User2");
				DMibExpect(AllUsers[ID3].m_UserName, ==, "User3");
				DMibExpect(AllUsers[ID4].m_UserName, ==, "User4");

				auto OptionalUserInfo1 = TestState.m_ServerTrustManager(&CDistributedActorTrustManager::f_TryGetUser, ID1).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				DMibExpectTrue(OptionalUserInfo1);
				DMibExpect(OptionalUserInfo1->m_UserName, ==, "User1");
				DMibExpectFalse(TestState.m_ServerTrustManager(&CDistributedActorTrustManager::f_TryGetUser, "NotInDB").f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout));

				TestState.m_ServerTrustManager(&CDistributedActorTrustManager::f_SetUserInfo, ID2, UnsetUserName, NoRemove, Metadata2).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				TestState.m_ServerTrustManager(&CDistributedActorTrustManager::f_SetUserInfo, ID3, UnsetUserName, NoRemove, Metadata3).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				TestState.m_ServerTrustManager(&CDistributedActorTrustManager::f_SetUserInfo, ID4, UnsetUserName, NoRemove, Metadata4).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				DMibExpectException
					(
						TestState.m_ServerTrustManager(&CDistributedActorTrustManager::f_SetUserInfo, "**COOL**", UnsetUserName, NoRemove, Metadata4)
						.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
						, DMibErrorInstance("Invalid user ID")
					)
				;
				DMibExpectException
					(
						TestState.m_ServerTrustManager(&CDistributedActorTrustManager::f_SetUserInfo, "1234567890", UnsetUserName, NoRemove, Metadata4)
						.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
						, DMibErrorInstance("User '1234567890' does not exist")
					)
				;

				AllUsers = TestState.m_ServerTrustManager(&CDistributedActorTrustManager::f_EnumUsers, true).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				DMibExpectTrue(AllUsers[ID1].m_Metadata.f_IsEmpty());
				DMibExpect(AllUsers[ID2].m_Metadata, ==, Metadata2);
				DMibExpect(AllUsers[ID3].m_Metadata, ==, Metadata3);
				DMibExpect(AllUsers[ID4].m_Metadata, ==, Metadata4);
			}
			{
				DMibTestPath("From database");
				CPermissionTestState TestState{State, "UserDatabase"};

				auto AllUsers = TestState.m_ServerTrustManager(&CDistributedActorTrustManager::f_EnumUsers, true).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);

				DMibExpect(AllUsers.f_GetLen(), ==, 4);
				DMibExpect(AllUsers[ID1].m_UserName, ==, "User1");
				DMibExpect(AllUsers[ID2].m_UserName, ==, "User2");
				DMibExpect(AllUsers[ID3].m_UserName, ==, "User3");
				DMibExpect(AllUsers[ID4].m_UserName, ==, "User4");
				DMibExpectTrue(AllUsers[ID1].m_Metadata.f_IsEmpty());
				DMibExpect(AllUsers[ID2].m_Metadata, ==, Metadata2);
				DMibExpect(AllUsers[ID3].m_Metadata, ==, Metadata3);
				DMibExpect(AllUsers[ID4].m_Metadata, ==, Metadata4);
			}
			auto fGetNames = [&](TCActor<CDistributedActorTrustManager> &_Actor, CStr const &_ID) -> TCSet<CStr>
				{
					auto const &Factors = _Actor(&CDistributedActorTrustManager::f_EnumUserAuthenticationFactors, _ID).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
					TCSet<CStr> Results;
					for (auto const &Factor : Factors)
						Results[Factor.m_Name];
					return Results;
				}
			;
			{
				DMibTestPath("Register Authentication");
				CPermissionTestState TestState{State, "UserDatabase"};

				auto Factors = TestState.m_ServerTrustManager(&CDistributedActorTrustManager::f_EnumAuthenticationActors).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				DMibExpect(Factors.f_GetLen(), >=, 2u);
				DMibExpectTrue(!!Factors.f_FindEqual("Test1"));
				DMibExpectTrue(!!Factors.f_FindEqual("Test2"));

				TestState.m_ServerTrustManager(&CDistributedActorTrustManager::f_RegisterUserAuthenticationFactor, pCommandLine, ID1, "Test1")
					.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
				;
				TestState.m_ServerTrustManager(&CDistributedActorTrustManager::f_RegisterUserAuthenticationFactor, pCommandLine, ID1, "Test1")
					.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
				;
				TestState.m_ServerTrustManager(&CDistributedActorTrustManager::f_RegisterUserAuthenticationFactor, pCommandLine, ID2, "Test2")
					.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
				;
				TestState.m_ServerTrustManager(&CDistributedActorTrustManager::f_RegisterUserAuthenticationFactor, pCommandLine, ID3, "Test1")
					.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
				;
				TestState.m_ServerTrustManager(&CDistributedActorTrustManager::f_RegisterUserAuthenticationFactor, pCommandLine, ID3, "Test2")
					.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
				;

				DMibExpect
					(
						TestState.m_ServerTrustManager(&CDistributedActorTrustManager::f_EnumUserAuthenticationFactors, ID1).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout).f_GetLen()
						, ==
						, 2
					)
				;
				DMibExpect(fGetNames(TestState.m_ServerTrustManager, ID1), ==, TCSet<CStr>{"Test1"});
				DMibExpect(fGetNames(TestState.m_ServerTrustManager, ID2), ==, TCSet<CStr>{"Test2"});
				DMibExpect(fGetNames(TestState.m_ServerTrustManager, ID3), ==, (TCSet<CStr>{"Test1", "Test2"}));
				DMibExpect(fGetNames(TestState.m_ServerTrustManager, ID4), ==, TCSet<CStr>{});
			}
			{
				DMibTestPath("Export/Import");
				CPermissionTestState TestState{State, "UserDatabase"};

				auto Exported1 = fg_ExportUser(TestState.m_ServerTrustManager, ID1, true).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				auto Exported2 = fg_ExportUser(TestState.m_ServerTrustManager, ID2, true).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				auto Exported3 = fg_ExportUser(TestState.m_ServerTrustManager, ID3, true).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				auto Exported4 = fg_ExportUser(TestState.m_ServerTrustManager, ID4, true).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);

				fg_ImportUser(TestState.m_ClientTrustManager, Exported1).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				fg_ImportUser(TestState.m_ClientTrustManager, Exported2).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				fg_ImportUser(TestState.m_ClientTrustManager, Exported3).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				fg_ImportUser(TestState.m_ClientTrustManager, Exported4).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);

				auto AllUsers = TestState.m_ClientTrustManager(&CDistributedActorTrustManager::f_EnumUsers, true).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);

				DMibExpect(AllUsers.f_GetLen(), ==, 4);
				DMibExpect(AllUsers[ID1].m_UserName, ==, "User1");
				DMibExpect(AllUsers[ID2].m_UserName, ==, "User2");
				DMibExpect(AllUsers[ID3].m_UserName, ==, "User3");
				DMibExpect(AllUsers[ID4].m_UserName, ==, "User4");
				DMibExpectTrue(AllUsers[ID1].m_Metadata.f_IsEmpty());
				DMibExpect(AllUsers[ID2].m_Metadata, ==, Metadata2);
				DMibExpect(AllUsers[ID3].m_Metadata, ==, Metadata3);
				DMibExpect(AllUsers[ID4].m_Metadata, ==, Metadata4);

				DMibExpect
					(
						TestState.m_ClientTrustManager(&CDistributedActorTrustManager::f_EnumUserAuthenticationFactors, ID1).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout).f_GetLen()
						, ==
						, 2
					)
				;
				DMibExpect(fGetNames(TestState.m_ClientTrustManager, ID1), ==, TCSet<CStr>{"Test1"});
				DMibExpect(fGetNames(TestState.m_ClientTrustManager, ID2), ==, TCSet<CStr>{"Test2"});
				DMibExpect(fGetNames(TestState.m_ClientTrustManager, ID3), ==, (TCSet<CStr>{"Test1", "Test2"}));
				DMibExpect(fGetNames(TestState.m_ClientTrustManager, ID4), ==, TCSet<CStr>{});

				//
				// Importing should add new stuff to the existing user and not overwrite a factor with private stuff with one with only public stuff
				//
				// Export a new user
				TestState.m_ServerTrustManager(&CDistributedActorTrustManager::f_AddUser, ID5, "User5").f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				auto Exported5 = fg_ExportUser(TestState.m_ServerTrustManager, ID5, false).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				fg_ImportUser(TestState.m_ClientTrustManager, Exported5).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				auto SingleUser1 = TestState.m_ClientTrustManager(&CDistributedActorTrustManager::f_TryGetUser, ID5).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				DMibExpectTrue(SingleUser1);
				DMibExpect(SingleUser1->m_UserName, ==, "User5");
				DMibExpectTrue(SingleUser1->m_Metadata.f_IsEmpty());

				// Make sure we can add metadata to existing user
				CMetadata Metadata5{{"Key5", "Value5"}};
				TestState.m_ServerTrustManager(&CDistributedActorTrustManager::f_SetUserInfo, ID5, UnsetUserName, NoRemove, Metadata5).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				Exported5 = fg_ExportUser(TestState.m_ServerTrustManager, ID5, false).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				fg_ImportUser(TestState.m_ClientTrustManager, Exported5).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				SingleUser1 = TestState.m_ClientTrustManager(&CDistributedActorTrustManager::f_TryGetUser, ID5).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				DMibExpect(SingleUser1->m_Metadata, ==, Metadata5);

				// Remove metadata, export again, and check that it wasn't removed on the client side
				TestState.m_ServerTrustManager(&CDistributedActorTrustManager::f_SetUserInfo, ID5, UnsetUserName, CKeys{"Key5"}, CMetadata{})
					.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
				;
				Exported5 = fg_ExportUser(TestState.m_ServerTrustManager, ID5, false).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				fg_ImportUser(TestState.m_ClientTrustManager, Exported5).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				auto SingleUser2 = TestState.m_ClientTrustManager(&CDistributedActorTrustManager::f_TryGetUser, ID5).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				DMibExpectTrue(SingleUser2);
				DMibExpect(SingleUser2->m_Metadata, ==, Metadata5);

				// Add authentication factor and export with private data
				TestState.m_ServerTrustManager(&CDistributedActorTrustManager::f_RegisterUserAuthenticationFactor, pCommandLine, ID5, "Test1")
					.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
				;
				TestState.m_ServerTrustManager(&CDistributedActorTrustManager::f_RegisterUserAuthenticationFactor, pCommandLine, ID5, "Test2")
					.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
				;
				Exported5 = fg_ExportUser(TestState.m_ServerTrustManager, ID5, true).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				fg_ImportUser(TestState.m_ClientTrustManager, Exported5).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				auto Factors1 = TestState.m_ClientTrustManager(&CDistributedActorTrustManager::f_EnumUserAuthenticationFactors, ID5).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				int nNonEmpty1 = 0;
				for (auto &Factor : Factors1)
					nNonEmpty1 += !Factor.m_PrivateData.f_IsEmpty();

				DMibExpect(nNonEmpty1, ==, Factors1.f_GetLen());

				// Add two more, this time only export public data, check all factors exported two still have private data
				TestState.m_ServerTrustManager(&CDistributedActorTrustManager::f_RegisterUserAuthenticationFactor, pCommandLine, ID5, "Test1")
					.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
				;
				TestState.m_ServerTrustManager(&CDistributedActorTrustManager::f_RegisterUserAuthenticationFactor, pCommandLine, ID5, "Test2")
					.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
				;
				Exported5 = fg_ExportUser(TestState.m_ServerTrustManager, ID5, false).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				fg_ImportUser(TestState.m_ClientTrustManager, Exported5).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				auto Factors2 = TestState.m_ClientTrustManager(&CDistributedActorTrustManager::f_EnumUserAuthenticationFactors, ID5).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				int nNonEmpty2 = 0;
				for (auto &Factor : Factors2)
					nNonEmpty2 += !Factor.m_PrivateData.f_IsEmpty();
				DMibExpect(nNonEmpty2, ==, 2);
				DMibExpect(Factors2.f_GetLen(), ==, 4);

				// Export private data this time, check that all factors exported now have private data
				Exported5 = fg_ExportUser(TestState.m_ServerTrustManager, ID5, true).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				fg_ImportUser(TestState.m_ClientTrustManager, Exported5).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				auto Factors3 = TestState.m_ClientTrustManager(&CDistributedActorTrustManager::f_EnumUserAuthenticationFactors, ID5).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				int nNonEmpty3 = 0;
				for (auto &Factor : Factors3)
					nNonEmpty3 += !Factor.m_PrivateData.f_IsEmpty();
				DMibExpect(nNonEmpty3, ==, 4);
				DMibExpect(Factors3.f_GetLen(), ==, 4);

				// Cleanup on the client side
				DMibTestMark;
				TestState.m_ClientTrustManager(&CDistributedActorTrustManager::f_RemoveUser, ID1).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				DMibTestMark;
				TestState.m_ClientTrustManager(&CDistributedActorTrustManager::f_RemoveUser, ID2).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				DMibTestMark;
				TestState.m_ClientTrustManager(&CDistributedActorTrustManager::f_RemoveUser, ID3).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				DMibTestMark;
				TestState.m_ClientTrustManager(&CDistributedActorTrustManager::f_RemoveUser, ID4).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				DMibTestMark;
				TestState.m_ClientTrustManager(&CDistributedActorTrustManager::f_RemoveUser, ID5).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				DMibTestMark;
				TestState.m_ServerTrustManager(&CDistributedActorTrustManager::f_SetUserInfo, ID5, UnsetUserName, NoRemove, Metadata5).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				DMibTestMark;
			}
			{
				DMibTestPath("Basic testing of the trust proxy");
				CPermissionTestState TestState{State, "UserDatabase"};
				CDistributedActorTrustManagerProxy::CPermissions Permissions;
				Permissions.m_Permissions = CDistributedActorTrustManagerProxy::EPermission_All;

				CDistributedActorTestHelper ServerHelper{TestState.m_ServerTrustManager, RunLoopHelper.m_pRunLoop};
				CDistributedActorTestHelper ClientHelper{TestState.m_ClientTrustManager, RunLoopHelper.m_pRunLoop};

				TCActor<CDistributedActorTrustManagerInterface> ServerProxy = ServerHelper.f_GetManager()->f_ConstructActor<CDistributedActorTrustManagerProxy>
					(
						TestState.m_ServerTrustManager
						, Permissions
					)
				;
				TCActor<CDistributedActorTrustManagerInterface> ClientProxy = ClientHelper.f_GetManager()->f_ConstructActor<CDistributedActorTrustManagerProxy>
					(
						TestState.m_ClientTrustManager
						, Permissions
					)
				;

				auto Exported5 = fg_ExportUser(ServerProxy, ID5, true).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				fg_ImportUser(ClientProxy, Exported5).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);

				auto AllUsers = ClientProxy(&CDistributedActorTrustManagerInterface::f_EnumUsers, true).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				DMibExpect(AllUsers.f_GetLen(), ==, 1);
				DMibExpect(AllUsers[ID5].m_UserName, ==, "User5");
				DMibExpect
					(
						TestState.m_ClientTrustManager(&CDistributedActorTrustManager::f_EnumUserAuthenticationFactors, ID5).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout).f_GetLen()
						, ==
						, 4
					)
				;

				ClientProxy
					(
						&CDistributedActorTrustManagerInterface::f_AddUserAuthenticationFactor
						, ID5
						, "AjPPPXBWJMB8PfZiC"
						, CAuthenticationData{EAuthenticationFactorCategory_Knowledge, "Junk"}
					)
					.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
				;
				DMibExpect(ClientProxy(&CDistributedActorTrustManagerInterface::f_EnumUserAuthenticationFactors, ID5).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout).f_GetLen(), ==, 5);
				ClientProxy(&CDistributedActorTrustManagerInterface::f_RemoveUserAuthenticationFactor, ID5, "AjPPPXBWJMB8PfZiC").f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				DMibExpect(ClientProxy(&CDistributedActorTrustManagerInterface::f_EnumUserAuthenticationFactors, ID5).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout).f_GetLen(), ==, 5 - 1);

				ClientProxy(&CDistributedActorTrustManagerInterface::f_AddUser, ID1, "User1").f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				DMibExpectTrue(ClientProxy(&CDistributedActorTrustManagerInterface::f_TryGetUser, ID1).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout));
				DMibExpect(ClientProxy(&CDistributedActorTrustManagerInterface::f_EnumUsers, true).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout).f_GetLen(), ==, 2);
				ClientProxy(&CDistributedActorTrustManagerInterface::f_RemoveUser, ID1).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				DMibExpectFalse(ClientProxy(&CDistributedActorTrustManagerInterface::f_TryGetUser, ID1).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout));

				ClientProxy(&CDistributedActorTrustManagerInterface::f_SetUserInfo, ID5, UnsetUserName, CKeys{"Key5"}, CMetadata{}).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);

				// Cleanup
				TestState.m_ClientTrustManager(&CDistributedActorTrustManager::f_RemoveUser, ID5).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				TestState.m_ServerTrustManager(&CDistributedActorTrustManager::f_RemoveUser, ID5).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
			}
			{
				DMibTestPath("Set userinfo and remove metadata");
				CPermissionTestState TestState{State, "UserDatabase"};

				TCOptional<NStr::CStr> SetUserName{"NewUser1"};
				CMetadata UnsetMetadata;
				CMetadata SetMetadata;
				SetMetadata["Key1"] = "NewValue";
				SetMetadata["Key2"] = "Value2";
				TestState.m_ServerTrustManager(&CDistributedActorTrustManager::f_SetUserInfo, ID1, SetUserName, CKeys{}, UnsetMetadata).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				TestState.m_ServerTrustManager(&CDistributedActorTrustManager::f_SetUserInfo, ID4, UnsetUserName, CKeys{}, SetMetadata).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				TestState.m_ServerTrustManager(&CDistributedActorTrustManager::f_SetUserInfo, ID2, UnsetUserName, CKeys{"Key"}, CMetadata{}).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				TestState.m_ServerTrustManager(&CDistributedActorTrustManager::f_SetUserInfo, ID3, UnsetUserName, CKeys{"Key1"}, CMetadata{})
					.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
				;

				Metadata3.f_Remove("Key1");
				SetMetadata["Key0"] = "Value0";
				auto AllUsers = TestState.m_ServerTrustManager(&CDistributedActorTrustManager::f_EnumUsers, true).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				DMibExpect(AllUsers[ID1].m_UserName, ==, "NewUser1");
				DMibExpect(AllUsers[ID2].m_UserName, ==, "User2");
				DMibExpect(AllUsers[ID3].m_UserName, ==, "User3");
				DMibExpect(AllUsers[ID4].m_UserName, ==, "User4");
				DMibExpectTrue(AllUsers[ID1].m_Metadata.f_IsEmpty());
				DMibExpectTrue(AllUsers[ID2].m_Metadata.f_IsEmpty());
				DMibExpect(AllUsers[ID3].m_Metadata, ==, Metadata3);
				DMibExpect(AllUsers[ID4].m_Metadata, ==, SetMetadata);

				DMibExpectException
					(
						TestState.m_ServerTrustManager(&CDistributedActorTrustManager::f_SetUserInfo, ID2, UnsetUserName, CKeys{"Key"}, CMetadata{})
						.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
						, DMibErrorInstance("Key 'Key' does not exist")
					)
				;
			}
			{
				DMibTestPath("Unregister Authentication");
				CPermissionTestState TestState{State, "UserDatabase"};
				TCSharedPointer<CCommandLineControl> pCommandLine;

				auto Factors = TestState.m_ServerTrustManager(&CDistributedActorTrustManager::f_EnumUserAuthenticationFactors, ID1).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				for (auto &Factor : Factors)
				{
					TestState.m_ServerTrustManager(&CDistributedActorTrustManager::f_RemoveUserAuthenticationFactor, ID1, Factors.fs_GetKey(Factor))
						.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
					;
				}
				Factors = TestState.m_ServerTrustManager(&CDistributedActorTrustManager::f_EnumUserAuthenticationFactors, ID2).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				for (auto &Factor : Factors)
				{
					TestState.m_ServerTrustManager(&CDistributedActorTrustManager::f_RemoveUserAuthenticationFactor, ID2, Factors.fs_GetKey(Factor))
						.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
					;
				}
				Factors = TestState.m_ServerTrustManager(&CDistributedActorTrustManager::f_EnumUserAuthenticationFactors, ID3).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				for (auto &Factor : Factors)
				{
					TestState.m_ServerTrustManager(&CDistributedActorTrustManager::f_RemoveUserAuthenticationFactor, ID3, Factors.fs_GetKey(Factor))
						.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
					;
				}

				DMibExpect(fGetNames(TestState.m_ServerTrustManager, ID1), ==, TCSet<CStr>{});
				DMibExpect(fGetNames(TestState.m_ServerTrustManager, ID2), ==, TCSet<CStr>{});
				DMibExpect(fGetNames(TestState.m_ServerTrustManager, ID3), ==, TCSet<CStr>{});
				DMibExpect(fGetNames(TestState.m_ServerTrustManager, ID4), ==, TCSet<CStr>{});
			}
			{
				DMibTestPath("Remove user");
				CPermissionTestState TestState{State, "UserDatabase"};

				TestState.m_ServerTrustManager(&CDistributedActorTrustManager::f_RemoveUser, ID2).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				TestState.m_ServerTrustManager(&CDistributedActorTrustManager::f_RemoveUser, ID4).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);

				auto AllUsers = TestState.m_ServerTrustManager(&CDistributedActorTrustManager::f_EnumUsers, true).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);

				DMibExpect(AllUsers.f_GetLen(), ==, 2);
				DMibExpect("NewUser1", ==, AllUsers[ID1].m_UserName);
				DMibExpect("User3", ==, AllUsers[ID3].m_UserName);

				DMibExpectException
					(
						TestState.m_ServerTrustManager(&CDistributedActorTrustManager::f_RemoveUser, ID2).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
						, DMibErrorInstance("No user with ID 'DPYQEvAqw4RQhXRYe'")
					)
				;
			}
		}
		{
			DMibTestPath("Permissions for HostID+UserID combos");
			CActorRunLoopTestHelper RunLoopHelper;

			CStr const ID1 = "2YAzJPcR2K5QMbJYP";
			CStr const ID2 = "DPYQEvAqw4RQhXRYe";
			CStr const ID3 = "JNsXrbgP3dL6xuFXm";
			CStr const ID4 = "Tao5Dmb6FpMzTCQyD";
			CStr const ID5 = "RSZFNPB5mFEANtCNd";

			CState State{RunLoopHelper.m_pRunLoop, _fDatabaseFactory, _fCleanup, {}, _RootDir};
			{
				DMibTestPath("Basic HostID+UserID permission checks");
				CPermissionTestState TestState{State, "PermissionsCombos"};

				TestState.m_ClientTrustManager(&CDistributedActorTrustManager::f_AddUser, ID1, "User1").f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				TestState.m_ClientTrustManager(&CDistributedActorTrustManager::f_AddUser, ID2, "User2").f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				TestState.m_ClientTrustManager(&CDistributedActorTrustManager::f_AddUser, ID3, "User3").f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				TestState.m_ClientTrustManager(&CDistributedActorTrustManager::f_AddUser, ID4, "User4").f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);

				TestState.f_AddPermissions("com.malterlib/Host");
				TestState.f_AddUserPermission(ID1, "com.malterlib/User1");
				TestState.f_AddUserPermission(ID2, "com.malterlib/User2");
				TestState.f_AddUserPermission(ID1, "com.malterlib/User12");
				TestState.f_AddUserPermission(ID2, "com.malterlib/User12");
				TestState.f_AddHostUserPermission(ID3, "com.malterlib/HostUser3");
				TestState.f_AddHostUserPermission(ID4, "com.malterlib/HostUser4");
				TestState.f_AddHostUserPermission(ID3, "com.malterlib/HostUser34");
				TestState.f_AddHostUserPermission(ID4, "com.malterlib/HostUser34");

				//This doesn't make sense, but you can do it
				TestState.f_AddHostUserPermission(ID4, "com.malterlib/ThreeWay");
				TestState.f_AddUserPermission(ID4, "com.malterlib/ThreeWay");
				TestState.f_AddPermissions("com.malterlib/ThreeWay");

				auto HostID = TestState.m_ServerHostID;
				auto Permissions = TestState.m_ClientTrustManager(&CDistributedActorTrustManager::f_EnumPermissions, true).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout).m_Permissions;

				DMibAssertTrue(Permissions.f_GetLen() == 8);
				DMibAssertTrue(Permissions["com.malterlib/Host"].f_GetLen() == 1);
				DMibAssertTrue(!!Permissions["com.malterlib/Host"].f_FindEqual(CPermissionIdentifiers(HostID, "")));

				DMibAssertTrue(Permissions["com.malterlib/User1"].f_GetLen() == 1);
				DMibAssertTrue(!!Permissions["com.malterlib/User1"].f_FindEqual(CPermissionIdentifiers("", ID1)));

				DMibAssertTrue(Permissions["com.malterlib/User2"].f_GetLen() == 1);
				DMibAssertTrue(!!Permissions["com.malterlib/User2"].f_FindEqual(CPermissionIdentifiers("", ID2)));

				DMibAssertTrue(Permissions["com.malterlib/User12"].f_GetLen() == 2);
				DMibAssertTrue(!!Permissions["com.malterlib/User12"].f_FindEqual(CPermissionIdentifiers("", ID1)));
				DMibAssertTrue(!!Permissions["com.malterlib/User12"].f_FindEqual(CPermissionIdentifiers("", ID2)));

				DMibAssertTrue(Permissions["com.malterlib/HostUser3"].f_GetLen() == 1);
				DMibAssertTrue(!!Permissions["com.malterlib/HostUser3"].f_FindEqual(CPermissionIdentifiers(HostID, ID3)));

				DMibAssertTrue(Permissions["com.malterlib/HostUser4"].f_GetLen() == 1);
				DMibAssertTrue(!!Permissions["com.malterlib/HostUser4"].f_FindEqual(CPermissionIdentifiers(HostID, ID4)));

				DMibAssertTrue(Permissions["com.malterlib/HostUser34"].f_GetLen() == 2);
				DMibAssertTrue(!!Permissions["com.malterlib/HostUser34"].f_FindEqual(CPermissionIdentifiers(HostID, ID3)));
				DMibAssertTrue(!!Permissions["com.malterlib/HostUser34"].f_FindEqual(CPermissionIdentifiers(HostID, ID4)));

				DMibAssertTrue(Permissions["com.malterlib/ThreeWay"].f_GetLen() == 3);
				DMibAssertTrue(!!Permissions["com.malterlib/ThreeWay"].f_FindEqual(CPermissionIdentifiers(HostID, "")));
				DMibAssertTrue(!!Permissions["com.malterlib/ThreeWay"].f_FindEqual(CPermissionIdentifiers(HostID, ID4)));
				DMibAssertTrue(!!Permissions["com.malterlib/ThreeWay"].f_FindEqual(CPermissionIdentifiers("", ID4)));

				{
					DMibTestPath("Remove 1st");

					TestState.f_RemoveHostUserPermission(ID4, "com.malterlib/ThreeWay");
					Permissions = TestState.m_ClientTrustManager(&CDistributedActorTrustManager::f_EnumPermissions, true).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout).m_Permissions;
					DMibAssertTrue(Permissions["com.malterlib/ThreeWay"].f_GetLen() == 2);
					DMibAssertTrue(!!Permissions["com.malterlib/ThreeWay"].f_FindEqual(CPermissionIdentifiers(HostID, "")));
					DMibAssertTrue(!!Permissions["com.malterlib/ThreeWay"].f_FindEqual(CPermissionIdentifiers("", ID4)));
				}
				{
					DMibTestPath("Remove 2nd");

					TestState.f_RemoveUserPermission(ID4, "com.malterlib/ThreeWay");
					Permissions = TestState.m_ClientTrustManager(&CDistributedActorTrustManager::f_EnumPermissions, true).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout).m_Permissions;
					DMibAssertTrue(Permissions["com.malterlib/ThreeWay"].f_GetLen() == 1);
					DMibAssertTrue(!!Permissions["com.malterlib/ThreeWay"].f_FindEqual(CPermissionIdentifiers(HostID, "")));
				}
				{
					DMibTestPath("Remove 3rd");

					TestState.f_RemovePermissions("com.malterlib/ThreeWay");
					Permissions = TestState.m_ClientTrustManager(&CDistributedActorTrustManager::f_EnumPermissions, true).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout).m_Permissions;
					DMibAssertTrue(Permissions.f_GetLen() == 7);
				}

				auto TrustedSubscription = TestState.m_ClientTrustManager
					(
						&CDistributedActorTrustManager::f_SubscribeToPermissions
						, fg_CreateVector<CStr>("com.malterlib/*")
						, TestState.m_TestActor
					)
					.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
				;

				auto fHostInfo = [&Info = TestState.m_ServerHostInfo](CStr const &_UserID, CStr const &_HostID = "")
					{
						return CCallingHostInfo
							(
								Info.f_GetDistributionManager()
								, Info.f_GetAuthenticationHandler()
								, Info.f_GetUniqueHostID()
								, _HostID ? CHostInfo(_HostID, _HostID) : Info.f_GetHostInfo()
								, Info.f_LastExecutionID()
								, Info.f_GetProtocolVersion()
								, _UserID
								, "Test"
								, Info.f_GetHost()
								, Info.f_GetCallPriority()
							)
						;
					}
				;

				// Test the simplest form of permission checking: f_HasPermission - true if any permission matches
				{
					DMibTestPath("Test ID1 f_HasPermission");
					auto HostInfo = fHostInfo(ID1);

					// These should all be true if we have permission for one or more of the permissions in the vector
					DMibAssertTrue(TrustedSubscription.f_HasPermission("Setup", {"com.malterlib/Host"}, HostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout));
					DMibAssertTrue(TrustedSubscription.f_HasPermission("Setup", {"com.malterlib/User1"}, HostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout));
					DMibAssertTrue(TrustedSubscription.f_HasPermission("Setup", {"com.malterlib/Host", "com.malterlib/User1"}, HostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout));
					DMibAssertTrue(TrustedSubscription.f_HasPermission("Setup", {"com.malterlib/Host", "com.malterlib/User2"}, HostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout));
					DMibAssertTrue(TrustedSubscription.f_HasPermission("Setup", {"com.malterlib/User1", "com.malterlib/User2"}, HostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout));
					DMibAssertTrue(TrustedSubscription.f_HasPermission("Setup", {"com.malterlib/User1", "com.malterlib/Nomatch"}, HostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout));
					DMibAssertTrue(TrustedSubscription.f_HasPermission("Setup", {"com.malterlib/Nomatch", "com.malterlib/User1"}, HostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout));
					// But we must have permission for at least one
					DMibAssertFalse(TrustedSubscription.f_HasPermission("Setup", {"com.malterlib/User2"}, HostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout));
					DMibAssertFalse(TrustedSubscription.f_HasPermission("Setup", {"com.malterlib/Nomatch"}, HostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout));
					DMibAssertFalse
						(
							TrustedSubscription.f_HasPermission("Setup", {"com.malterlib/User2", "com.malterlib/HostUser3"}, HostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
						)
					;
				}
				{
					DMibTestPath("Test ID3 f_HasPermission");
					auto HostInfo = fHostInfo(ID3);

					DMibAssertTrue(TrustedSubscription.f_HasPermission("Setup", {"com.malterlib/Host"}, HostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout));
					DMibAssertTrue(TrustedSubscription.f_HasPermission("Setup", {"com.malterlib/HostUser3"}, HostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout));
					DMibAssertTrue(TrustedSubscription.f_HasPermission("Setup", {"com.malterlib/User1", "com.malterlib/Host"}, HostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout));
					DMibAssertTrue
						(
							TrustedSubscription.f_HasPermission("Setup", {"com.malterlib/User1", "com.malterlib/HostUser3"}, HostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
						)
					;

					DMibAssertFalse(TrustedSubscription.f_HasPermission("Setup", {"com.malterlib/HostUser4"}, HostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout));
				}

				{
					DMibTestPath("Test ID1 f_HasPermission, other host");
					auto HostInfo = fHostInfo(ID1, ID5);

					// We no longer have the host based permissions
					DMibAssertTrue(TrustedSubscription.f_HasPermission("Setup", {"com.malterlib/User1"}, HostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout));
					DMibAssertTrue(TrustedSubscription.f_HasPermission("Setup", {"com.malterlib/Host", "com.malterlib/User1"}, HostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout));
					DMibAssertTrue(TrustedSubscription.f_HasPermission("Setup", {"com.malterlib/User1", "com.malterlib/User2"}, HostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout));
					DMibAssertTrue(TrustedSubscription.f_HasPermission("Setup", {"com.malterlib/User1", "com.malterlib/Nomatch"}, HostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout));
					DMibAssertTrue(TrustedSubscription.f_HasPermission("Setup", {"com.malterlib/Nomatch", "com.malterlib/User1"}, HostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout));
					// But we must have permission for at least one
					DMibAssertFalse(TrustedSubscription.f_HasPermission("Setup", {"com.malterlib/Host"}, HostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout));
					DMibAssertFalse(TrustedSubscription.f_HasPermission("Setup", {"com.malterlib/Host", "com.malterlib/User2"}, HostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout));
					DMibAssertFalse(TrustedSubscription.f_HasPermission("Setup", {"com.malterlib/User2"}, HostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout));
					DMibAssertFalse(TrustedSubscription.f_HasPermission("Setup", {"com.malterlib/Nomatch"}, HostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout));
					DMibAssertFalse
						(
							TrustedSubscription.f_HasPermission("Setup", {"com.malterlib/User2", "com.malterlib/HostUser3"}, HostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
						)
					;
				}
				{
					DMibTestPath("Test ID3 f_HasPermission, other host");
					auto HostInfo = fHostInfo(ID3, ID5);

					DMibAssertFalse(TrustedSubscription.f_HasPermission("Setup", {"com.malterlib/Host"}, HostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout));
					DMibAssertFalse(TrustedSubscription.f_HasPermission("Setup", {"com.malterlib/HostUser3"}, HostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout));
					DMibAssertFalse(TrustedSubscription.f_HasPermission("Setup", {"com.malterlib/User1", "com.malterlib/Host"}, HostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout));
					DMibAssertFalse
						(
							TrustedSubscription.f_HasPermission("Setup", {"com.malterlib/User1", "com.malterlib/HostUser3"}, HostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
						)
					;
					DMibAssertFalse(TrustedSubscription.f_HasPermission("Setup", {"com.malterlib/HostUser4"}, HostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout));
				}

				// Test the slightly more complex form of permission checking: f_HasPermissions (variant 1).
				//
				// In one call we can do multiple permission queries. Each query can have multiple permissions where having either one of them is enough.
				// For example (CommandAll or Command/ThisCommand) and (ReadAll or Read/ThisData).
				using CQueryList = TCVector<CPermissionQuery>;
				{
					DMibTestPath("Test ID1 f_HasPermissions (1)");
					auto HostInfo = fHostInfo(ID1);

					// This test should behave exactly as f_HasPermission if there is only one query, so we repeat those tests

					// These should all be true if we have permission for one or more of the permissions in the vector
					DMibAssertTrue(TrustedSubscription.f_HasPermissions("Setup", CQueryList{{"com.malterlib/Host"}}, HostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout));
					DMibAssertTrue(TrustedSubscription.f_HasPermissions("Setup", CQueryList{{"com.malterlib/User1"}}, HostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout));
					DMibAssertTrue
						(
							TrustedSubscription.f_HasPermissions("Setup", CQueryList{{"com.malterlib/Host", "com.malterlib/User1"}}, HostInfo)
							.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
						)
					;
					DMibAssertTrue
						(
							TrustedSubscription.f_HasPermissions("Setup", CQueryList{{"com.malterlib/Host", "com.malterlib/User2"}}, HostInfo)
							.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
						)
					;
					DMibAssertTrue
						(
							TrustedSubscription.f_HasPermissions("Setup", CQueryList{{"com.malterlib/User1", "com.malterlib/User2"}}, HostInfo)
							.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
						)
					;
					DMibAssertTrue
						(
							TrustedSubscription.f_HasPermissions("Setup", CQueryList{{"com.malterlib/User1", "com.malterlib/Nomatch"}}, HostInfo)
							.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
						)
					;
					DMibAssertTrue
						(
							TrustedSubscription.f_HasPermissions("Setup", CQueryList{{"com.malterlib/Nomatch", "com.malterlib/User1"}}, HostInfo)
							.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
						)
					;
					// But we must have permission for at least one
					DMibAssertFalse(TrustedSubscription.f_HasPermissions("Setup", CQueryList{{"com.malterlib/User2"}}, HostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout));
					DMibAssertFalse(TrustedSubscription.f_HasPermissions("Setup", CQueryList{{"com.malterlib/Nomatch"}}, HostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout));
					DMibAssertFalse
						(
							TrustedSubscription.f_HasPermissions("Setup", CQueryList{{"com.malterlib/User2", "com.malterlib/HostUser3"}}, HostInfo)
							.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
						)
					;
				}
				{
					DMibTestPath("Test ID3 f_HasPermissions (1)");
					auto HostInfo = fHostInfo(ID3);

					DMibAssertTrue(TrustedSubscription.f_HasPermissions("Setup", CQueryList{{"com.malterlib/Host"}}, HostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout));
					DMibAssertTrue(TrustedSubscription.f_HasPermissions("Setup", CQueryList{{"com.malterlib/HostUser3"}}, HostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout));
					DMibAssertTrue
						(
							TrustedSubscription.f_HasPermissions("Setup", CQueryList{{"com.malterlib/User1", "com.malterlib/Host"}}, HostInfo)
							.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
						)
					;
					DMibAssertTrue
						(
							TrustedSubscription.f_HasPermissions("Setup", CQueryList{{"com.malterlib/User1", "com.malterlib/HostUser3"}}, HostInfo)
							.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
						)
					;

					DMibAssertFalse(TrustedSubscription.f_HasPermissions("Setup", CQueryList{{"com.malterlib/HostUser4"}}, HostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout));
				}

				{
					DMibTestPath("Test ID1 f_HasPermissions (1), other host");
					auto HostInfo = fHostInfo(ID1, ID5);

					// We no longer have the host based permissions
					DMibAssertTrue(TrustedSubscription.f_HasPermissions("Setup", CQueryList{{"com.malterlib/User1"}}, HostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout));
					DMibAssertTrue
						(
							TrustedSubscription.f_HasPermissions("Setup", CQueryList{{"com.malterlib/Host", "com.malterlib/User1"}}, HostInfo)
							.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
						)
					;
					DMibAssertTrue
						(
							TrustedSubscription.f_HasPermissions("Setup", CQueryList{{"com.malterlib/User1", "com.malterlib/User2"}}, HostInfo)
							.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
						)
					;
					DMibAssertTrue
						(
							TrustedSubscription.f_HasPermissions("Setup", CQueryList{{"com.malterlib/User1", "com.malterlib/Nomatch"}}, HostInfo)
							.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
						)
					;
					DMibAssertTrue
						(
							TrustedSubscription.f_HasPermissions("Setup", CQueryList{{"com.malterlib/Nomatch", "com.malterlib/User1"}}, HostInfo)
							.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
						)
					;
					// But we must have permission for at least one
					DMibAssertFalse(TrustedSubscription.f_HasPermissions("Setup", CQueryList{{"com.malterlib/Host"}}, HostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout));
					DMibAssertFalse
						(
							TrustedSubscription.f_HasPermissions("Setup", CQueryList{{"com.malterlib/Host", "com.malterlib/User2"}}, HostInfo)
							.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
						)
					;
					DMibAssertFalse(TrustedSubscription.f_HasPermissions("Setup", CQueryList{{"com.malterlib/User2"}}, HostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout));
					DMibAssertFalse(TrustedSubscription.f_HasPermissions("Setup", CQueryList{{"com.malterlib/Nomatch"}}, HostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout));
					DMibAssertFalse
						(
							TrustedSubscription.f_HasPermissions("Setup", CQueryList{{"com.malterlib/User2", "com.malterlib/HostUser3"}}, HostInfo)
							.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
						)
					;
				}
				{
					DMibTestPath("Test ID3 f_HasPermissions (1), other host");
					auto HostInfo = fHostInfo(ID3, ID5);

					DMibAssertFalse(TrustedSubscription.f_HasPermissions("Setup", CQueryList{{"com.malterlib/Host"}}, HostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout));
					DMibAssertFalse(TrustedSubscription.f_HasPermissions("Setup", CQueryList{{"com.malterlib/HostUser3"}}, HostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout));
					DMibAssertFalse
						(
							TrustedSubscription.f_HasPermissions("Setup", CQueryList{{"com.malterlib/User1", "com.malterlib/Host"}}, HostInfo)
							.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
						)
					;
					DMibAssertFalse
						(
							TrustedSubscription.f_HasPermissions("Setup", CQueryList{{"com.malterlib/User1", "com.malterlib/HostUser3"}}, HostInfo)
							.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
						)
					;
					DMibAssertFalse(TrustedSubscription.f_HasPermissions("Setup", CQueryList{{"com.malterlib/HostUser4"}}, HostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout));
				}

				{
					DMibTestPath("Test ID1 f_HasPermissions (1), multiple queries");
					auto HostInfo = fHostInfo(ID1);

					DMibAssertTrue
						(
							TrustedSubscription.f_HasPermissions("Setup", CQueryList{{"com.malterlib/Host"}, {"com.malterlib/User1"}}, HostInfo)
							.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
						)
					;
					DMibAssertTrue
						(
							TrustedSubscription.f_HasPermissions("Setup", CQueryList{{"com.malterlib/Host"}, {"com.malterlib/Host"}}, HostInfo)
							.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
						)
					;

					DMibAssertTrue
						(
							TrustedSubscription.f_HasPermissions
							(
								"Setup"
								, CQueryList{{"com.malterlib/NoMatch", "com.malterlib/User1"}, {"com.malterlib/Host", "com.malterlib/User2"}, {"com.malterlib/User12"}}
								, HostInfo
							)
							.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
						)
					;

					DMibAssertFalse
						(
							TrustedSubscription.f_HasPermissions
							(
								"Setup"
								, CQueryList{{"com.malterlib/NoMatch", "com.malterlib/User2"}, {"com.malterlib/Host", "com.malterlib/User2"}, {"com.malterlib/User12"}}
								, HostInfo
							)
							.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
						)
					;
					DMibAssertFalse
						(
							TrustedSubscription.f_HasPermissions
							(
								"Setup"
								, CQueryList{{"com.malterlib/NoMatch", "com.malterlib/User1"}, {"com.malterlib/NoMatch", "com.malterlib/User2"}, {"com.malterlib/User12"}}
								, HostInfo
							)
							.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
						)
					;
					DMibAssertFalse
						(
							TrustedSubscription.f_HasPermissions
							(
								"Setup"
								, CQueryList{{"com.malterlib/NoMatch", "com.malterlib/User1"}, {"com.malterlib/Host", "com.malterlib/User2"}, {"com.malterlib/User34"}}
								, HostInfo
							)
							.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
						)
					;
				}

				// Test the even more complex form of permission checking: f_HasPermissions (variant 2).
				//
				// As above we can pose multiple queries in one call and each query can have multiple forms of the permission. As in the  (CommandAll or Command/ThisCommand) and
				// (ReadAll or Read/ThisData) example, but in this case it is possible to combine several such query vectors in one call. Each query is tagged,
				// so the caller can tell which query that failed.
				auto fMQ1 = [](CStr const &_Tag, CQueryList &&_Query) -> TCMap<CStr, TCVector<CPermissionQuery>>
					{
						TCMap<CStr, TCVector<CPermissionQuery>> Result;
						Result[_Tag] = fg_Move(_Query);
						return Result;
					}
				;
				auto fMQ2 = [](CStr const &_Tag1, CQueryList &&_Query1, CStr const &_Tag2, CQueryList &&_Query2) -> TCMap<CStr, TCVector<CPermissionQuery>>
					{
						TCMap<CStr, TCVector<CPermissionQuery>> Result;
						Result[_Tag1] = fg_Move(_Query1);
						Result[_Tag2] = fg_Move(_Query2);
						return Result;
					}
				;
				auto fMQ3 = []
					(CStr const &_Tag1, CQueryList &&_Query1, CStr const &_Tag2, CQueryList &&_Query2, CStr const &_Tag3, CQueryList &&_Query3) -> TCMap<CStr, TCVector<CPermissionQuery>>
					{
						TCMap<CStr, TCVector<CPermissionQuery>> Result;
						Result[_Tag1] = fg_Move(_Query1);
						Result[_Tag2] = fg_Move(_Query2);
						Result[_Tag3] = fg_Move(_Query3);
						return Result;
					}
				;
				{
					DMibTestPath("Test ID1 f_HasPermissions (2)");
					auto HostInfo = fHostInfo(ID1);

					// This test should behave exactly as f_HasPermission if there is only one query, so we repeat those tests

					// These should all be true if we have permission for one or more of the permissions in the vector
					DMibAssertTrue
						(
							TrustedSubscription.f_HasPermissions("Setup", fMQ1("Tag", CQueryList{{"com.malterlib/Host"}}), HostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)["Tag"]
						)
					;
					DMibAssertTrue
						(
							TrustedSubscription.f_HasPermissions("Setup", fMQ1("Tag", CQueryList{{"com.malterlib/User1"}}), HostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)["Tag"]
						)
					;
					DMibAssertTrue
						(
							TrustedSubscription.f_HasPermissions("Setup", fMQ1("Tag", CQueryList{{"com.malterlib/Host", "com.malterlib/User1"}}), HostInfo)
							.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
							["Tag"]
						)
					;
					DMibAssertTrue
						(
							TrustedSubscription.f_HasPermissions("Setup", fMQ1("Tag", CQueryList{{"com.malterlib/Host", "com.malterlib/User2"}}), HostInfo)
							.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
							["Tag"]
						)
					;
					DMibAssertTrue
						(
							TrustedSubscription.f_HasPermissions("Setup", fMQ1("Tag", CQueryList{{"com.malterlib/User1", "com.malterlib/User2"}}), HostInfo)
							.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
							["Tag"]
						)
					;
					DMibAssertTrue
						(
							TrustedSubscription.f_HasPermissions("Setup", fMQ1("Tag", CQueryList{{"com.malterlib/User1", "com.malterlib/Nomatch"}}), HostInfo)
							.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
							["Tag"]
						)
					;
					DMibAssertTrue
						(
							TrustedSubscription.f_HasPermissions("Setup", fMQ1("Tag", CQueryList{{"com.malterlib/Nomatch", "com.malterlib/User1"}}), HostInfo)
							.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
							["Tag"]
						)
					;
					// But we must have permission for at least one
					DMibAssertFalse
						(
							TrustedSubscription.f_HasPermissions("Setup", fMQ1("Tag", CQueryList{{"com.malterlib/User2"}}), HostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)["Tag"]
						)
					;
					DMibAssertFalse
						(
							TrustedSubscription.f_HasPermissions("Setup", fMQ1("Tag", CQueryList{{"com.malterlib/Nomatch"}}), HostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
							["Tag"]
						)
					;
					DMibAssertFalse
						(
							TrustedSubscription.f_HasPermissions("Setup", fMQ1("Tag", CQueryList{{"com.malterlib/User2", "com.malterlib/HostUser3"}}), HostInfo)
							.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
							["Tag"]
						)
					;
				}
				{
					DMibTestPath("Test ID3 f_HasPermissions (2)");
					auto HostInfo = fHostInfo(ID3);

					DMibAssertTrue
						(
							TrustedSubscription.f_HasPermissions("Setup", fMQ1("Tag", CQueryList{{"com.malterlib/Host"}}), HostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)["Tag"]
						)
					;
					DMibAssertTrue
						(
							TrustedSubscription.f_HasPermissions("Setup", fMQ1("Tag", CQueryList{{"com.malterlib/HostUser3"}}), HostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
							["Tag"]
						)
					;
					DMibAssertTrue
						(
							TrustedSubscription.f_HasPermissions("Setup", fMQ1("Tag", CQueryList{{"com.malterlib/User1", "com.malterlib/Host"}}), HostInfo)
							.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
							["Tag"]
						)
					;
					DMibAssertTrue
						(
							TrustedSubscription.f_HasPermissions("Setup", fMQ1("Tag", CQueryList{{"com.malterlib/User1", "com.malterlib/HostUser3"}}), HostInfo)
							.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
							["Tag"]
						)
					;

					DMibAssertFalse
						(
							TrustedSubscription.f_HasPermissions("Setup", fMQ1("Tag", CQueryList{{"com.malterlib/HostUser4"}}), HostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
							["Tag"]
						)
					;
				}

				{
					DMibTestPath("Test ID1 f_HasPermissions (2), other host");
					auto HostInfo = fHostInfo(ID1, ID5);

					// We no longer have the host based permissions
					DMibAssertTrue
						(
							TrustedSubscription.f_HasPermissions("Setup", fMQ1("Tag", CQueryList{{"com.malterlib/User1"}}), HostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)["Tag"]
						)
					;
					DMibAssertTrue
						(
							TrustedSubscription.f_HasPermissions("Setup", fMQ1("Tag", CQueryList{{"com.malterlib/Host", "com.malterlib/User1"}}), HostInfo)
							.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
							["Tag"]
						)
					;
					DMibAssertTrue
						(
							TrustedSubscription.f_HasPermissions("Setup", fMQ1("Tag", CQueryList{{"com.malterlib/User1", "com.malterlib/User2"}}), HostInfo)
							.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
							["Tag"]
						)
					;
					DMibAssertTrue
						(
							TrustedSubscription.f_HasPermissions("Setup", fMQ1("Tag", CQueryList{{"com.malterlib/User1", "com.malterlib/Nomatch"}}), HostInfo)
							.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
							["Tag"]
						)
					;
					DMibAssertTrue
						(
							TrustedSubscription.f_HasPermissions("Setup", fMQ1("Tag", CQueryList{{"com.malterlib/Nomatch", "com.malterlib/User1"}}), HostInfo)
							.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
							["Tag"]
						)
					;
					// But we must have permission for at least one
					DMibAssertFalse
						(
							TrustedSubscription.f_HasPermissions("Setup", fMQ1("Tag", CQueryList{{"com.malterlib/Host"}}), HostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)["Tag"]
						)
					;
					DMibAssertFalse
						(
							TrustedSubscription.f_HasPermissions("Setup", fMQ1("Tag", CQueryList{{"com.malterlib/Host", "com.malterlib/User2"}}), HostInfo)
							.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
							["Tag"]
						)
					;
					DMibAssertFalse
						(
							TrustedSubscription.f_HasPermissions("Setup", fMQ1("Tag", CQueryList{{"com.malterlib/User2"}}), HostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)["Tag"]
						)
					;
					DMibAssertFalse
						(
							TrustedSubscription.f_HasPermissions("Setup", fMQ1("Tag", CQueryList{{"com.malterlib/Nomatch"}}), HostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
							["Tag"]
						)
					;
					DMibAssertFalse
						(
							TrustedSubscription.f_HasPermissions("Setup", fMQ1("Tag", CQueryList{{"com.malterlib/User2", "com.malterlib/HostUser3"}}), HostInfo)
							.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
							["Tag"]
						)
					;
				}
				{
					DMibTestPath("Test ID3 f_HasPermissions (2), other host");
					auto HostInfo = fHostInfo(ID3, ID5);

					DMibAssertFalse
						(
							TrustedSubscription.f_HasPermissions("Setup", fMQ1("Tag", CQueryList{{"com.malterlib/Host"}}), HostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)["Tag"]
						)
					;
					DMibAssertFalse
						(
							TrustedSubscription.f_HasPermissions("Setup", fMQ1("Tag", CQueryList{{"com.malterlib/HostUser3"}}), HostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
							["Tag"]
						)
					;
					DMibAssertFalse
						(
							TrustedSubscription.f_HasPermissions("Setup", fMQ1("Tag", CQueryList{{"com.malterlib/User1", "com.malterlib/Host"}}), HostInfo)
							.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
							["Tag"]
						)
					;
					DMibAssertFalse
						(
							TrustedSubscription.f_HasPermissions("Setup", fMQ1("Tag", CQueryList{{"com.malterlib/User1", "com.malterlib/HostUser3"}}), HostInfo)
							.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
							["Tag"]
						)
					;
					DMibAssertFalse
						(
							TrustedSubscription.f_HasPermissions("Setup", fMQ1("Tag", CQueryList{{"com.malterlib/HostUser4"}}), HostInfo).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
							["Tag"]
						)
					;
				}

				{
					DMibTestPath("Test ID1 f_HasPermissions (2), multiple queries");
					auto HostInfo = fHostInfo(ID1);

					DMibAssertTrue
						(
							TrustedSubscription.f_HasPermissions("Setup", fMQ1("Tag", CQueryList{{"com.malterlib/Host"}, {"com.malterlib/User1"}}), HostInfo)
							.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
							["Tag"]
						)
					;
					DMibAssertTrue
						(
							TrustedSubscription.f_HasPermissions("Setup", fMQ1("Tag", CQueryList{{"com.malterlib/Host"}, {"com.malterlib/Host"}}), HostInfo)
							.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
							["Tag"]
						)
					;

					DMibAssertTrue
						(
							TrustedSubscription.f_HasPermissions
							(
								"Setup"
								, fMQ1("Tag", CQueryList{{"com.malterlib/NoMatch", "com.malterlib/User1"}, {"com.malterlib/Host", "com.malterlib/User2"}, {"com.malterlib/User12"}})
								, HostInfo
							)
							.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)["Tag"]
						)
					;

					DMibAssertFalse
						(
							TrustedSubscription.f_HasPermissions
							(
								"Setup"
								, fMQ1("Tag", CQueryList{{"com.malterlib/NoMatch", "com.malterlib/User2"}, {"com.malterlib/Host", "com.malterlib/User2"}, {"com.malterlib/User12"}})
								, HostInfo
							)
							.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)["Tag"]
						)
					;
					DMibAssertFalse
						(
							TrustedSubscription.f_HasPermissions
							(
								"Setup"
								, fMQ1("Tag", CQueryList{{"com.malterlib/NoMatch", "com.malterlib/User1"}, {"com.malterlib/NoMatch", "com.malterlib/User2"}, {"com.malterlib/User12"}})
								, HostInfo
							)
							.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)["Tag"]
						)
					;
					DMibAssertFalse
						(
							TrustedSubscription.f_HasPermissions
							(
								"Setup"
								, fMQ1("Tag", CQueryList{{"com.malterlib/NoMatch", "com.malterlib/User1"}, {"com.malterlib/Host", "com.malterlib/User2"}, {"com.malterlib/User34"}})
								, HostInfo
							)
							.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)["Tag"]
						)
					;
				}
				{
					DMibTestPath("Test ID1 f_HasPermissions (2), multiple named queries");
					auto HostInfo = fHostInfo(ID1);

					auto Res1 = TrustedSubscription.f_HasPermissions("Setup", fMQ2("Tag1", CQueryList{{"com.malterlib/User1"}}, "Tag2", CQueryList{{"com.malterlib/Host"}}), HostInfo)
						.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
					;
					DMibAssertTrue(Res1["Tag1"]);
					DMibAssertTrue(Res1["Tag2"]);

					auto Res2 = TrustedSubscription.f_HasPermissions
						(
							"Setup"
							, fMQ3
							(
								"Tag1"
								, CQueryList{{"com.malterlib/User2", "com.malterlib/User1"}}
								, "Tag2"
								, CQueryList{{"com.malterlib/Host"}}
								, "Tag3"
								, CQueryList{{"com.malterlib/User12"}}
							)
							, HostInfo
						)
						.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
					;
					DMibAssertTrue(Res2["Tag1"]);
					DMibAssertTrue(Res2["Tag2"]);
					DMibAssertTrue(Res2["Tag3"]);

					// For the rest of the test we will only test the tag that we know will fail. The check gives up early if it finds one that fails so we don't know which
					// of the other tags that might have been tested (well, it tests the named queries in the iteration order of the map, but we should write tests that relies
					// on that behavior).
					auto Res3 = TrustedSubscription.f_HasPermissions
						(
							"Setup"
							, fMQ3("Tag1", CQueryList{{"com.malterlib/NoMatch"}}, "Tag2", CQueryList{{"com.malterlib/Host"}}, "Tag3", CQueryList{{"com.malterlib/User12"}})
							, HostInfo
						)
						.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
					;
					DMibAssertFalse(Res3["Tag1"]);

					auto Res4 = TrustedSubscription.f_HasPermissions
						(
							"Setup"
							, fMQ3("Tag1", CQueryList{{"com.malterlib/User1"}}, "Tag2", CQueryList{{"com.malterlib/NoMatch"}}, "Tag3", CQueryList{{"com.malterlib/User12"}})
							, HostInfo
						)
						.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
					;
					DMibAssertFalse(Res4["Tag2"]);

					auto Res5 = TrustedSubscription.f_HasPermissions
						(
							"Setup"
							, fMQ3("Tag1", CQueryList{{"com.malterlib/User1"}}, "Tag2", CQueryList{{"com.malterlib/Host"}}, "Tag3", CQueryList{{"com.malterlib/NoMatch"}})
							, HostInfo
						)
						.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
					;
					DMibAssertFalse(Res5["Tag3"]);
				}
			}
		}
		{
			DMibTestPath("Cancelled ticket");
			CActorRunLoopTestHelper RunLoopHelper;

			CState State{RunLoopHelper.m_pRunLoop, _fDatabaseFactory, _fCleanup, {}, _RootDir};

			TCActor<CDistributedActorTrustManager> ServerTrustManager = State.f_CreateServerTrustManager();
			TCActor<CDistributedActorTrustManager> ClientTrustManager = State.f_CreateClientTrustManager();

			CDistributedActorTrustManager_Address ServerAddress;
			ServerAddress.m_URL = fs_GetSocketUrl("TrustCancelledTicket", _RootDir);
			ServerTrustManager(&CDistributedActorTrustManager::f_AddListen, ServerAddress, 0).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);

			auto TrustTicket = ServerTrustManager
				(
					&CDistributedActorTrustManager::f_GenerateConnectionTicket
					, ServerAddress
					, g_ActorFunctor(fg_ConcurrentActor()) / [](CStr _HostID, CCallingHostInfo _HostInfo, NContainer::CByteVector _CertificateRequest) -> TCFuture<void>
					{
						co_return {};
					}
					, nullptr
				)
				.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
			;
			DMibExpectTrue(TrustTicket.m_NotificationsSubscription);
			TrustTicket.m_NotificationsSubscription.f_Clear();

			DMibExpectExceptionType
				(
					ClientTrustManager(&CDistributedActorTrustManager::f_AddClientConnection, TrustTicket.m_Ticket, gs_Timeout / 2, -1, 0).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
					, NException::CException
				)
			;

			ClientTrustManager->f_BlockDestroy(RunLoopHelper.m_pRunLoop->f_ActorDestroyLoop());
			ServerTrustManager->f_BlockDestroy(RunLoopHelper.m_pRunLoop->f_ActorDestroyLoop());
		}
		{
			DMibTestPath("Concurrent listens on one host");
			CActorRunLoopTestHelper RunLoopHelper;

			CState State{RunLoopHelper.m_pRunLoop, _fDatabaseFactory, _fCleanup, {}, _RootDir};

			TCActor<CDistributedActorTrustManager> ServerTrustManager = State.f_CreateServerTrustManager();

			CDistributedActorTrustManager_Address FirstAddress;
			FirstAddress.m_URL = CStr("wss://127.0.0.1:0/");
			CDistributedActorTrustManager_Address SecondAddress;
			SecondAddress.m_URL = CStr("wss://127.0.0.1:0/second");

			TCFutureVector<void> Listens;
			ServerTrustManager(&CDistributedActorTrustManager::f_AddListen, FirstAddress, 0) > Listens;
			ServerTrustManager(&CDistributedActorTrustManager::f_AddListen, SecondAddress, 0) > Listens;

			// Keep failures nonthrowing so the manager still reaches explicit teardown.
			for (auto &Result : fg_AllDoneWrapped(Listens).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout))
			{
				if (!Result)
					DMibExpect(Result.f_GetExceptionStr(), ==, "");
			}

			DMibExpectTrue(ServerTrustManager(&CDistributedActorTrustManager::f_HasListen, FirstAddress).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout));
			DMibExpectTrue(ServerTrustManager(&CDistributedActorTrustManager::f_HasListen, SecondAddress).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout));

			ServerTrustManager->f_BlockDestroy(RunLoopHelper.m_pRunLoop->f_ActorDestroyLoop());
		}
		{
			DMibTestPath("Tickets for a wildcard listen");
			CActorRunLoopTestHelper RunLoopHelper;

			CState State{RunLoopHelper.m_pRunLoop, _fDatabaseFactory, _fCleanup, {}, _RootDir};

			TCActor<CDistributedActorTrustManager> ServerTrustManager = State.f_CreateServerTrustManager();

			CDistributedActorTrustManager_Address WildcardAddress;
			WildcardAddress.m_URL = CStr("wss://[IPv4:0.0.0.0]:0/");
			ServerTrustManager(&CDistributedActorTrustManager::f_AddListen, WildcardAddress, 0).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);

			uint16 Port = ServerTrustManager(&CDistributedActorTrustManager::f_GetListenAddress, WildcardAddress).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout).m_URL.f_GetPort();
			DMibAssert(Port, !=, 0);

			auto fGenerateTicket = [&](CStr const &_URL)
				{
					CDistributedActorTrustManager_Address Address;
					Address.m_URL = _URL;
					return ServerTrustManager(&CDistributedActorTrustManager::f_GenerateConnectionTicket, Address, nullptr, nullptr).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				}
			;

			auto fExpectTicket = [&](CStr const &_Name, CStr const &_URL, CStr const &_ExpectedURL)
				{
					DMibTestPath(_Name);
					auto TrustTicket = fGenerateTicket(_URL);
					DMibExpect(TrustTicket.m_Ticket.m_ServerAddress.m_URL.f_Encode(), ==, NWeb::NHTTP::CUrl(_ExpectedURL).f_Encode());
				}
			;

			CStr Plain = "wss://192.0.2.10:{}/"_f << Port;
			CStr Prefixed = "wss://[IPv4:192.0.2.10]:{}/"_f << Port;

			fExpectTicket("IPv4 address", Plain, Plain);
			fExpectTicket("IPv4 address with prefix", Prefixed, Prefixed);

			auto fExpectNoTicket = [&](CStr const &_Name, CStr const &_URL)
				{
					DMibTestPath(_Name);
					DMibExpectExceptionType(fGenerateTicket(_URL), NException::CException);
				}
			;

			fExpectNoTicket("Other port", "wss://192.0.2.10:{}/"_f << uint16(Port == 1 ? 2 : 1));
			fExpectNoTicket("No port", "wss://192.0.2.10/");
			fExpectNoTicket("Port zero", "wss://192.0.2.10:0/");
			fExpectNoTicket("Port in host", "wss://[IPv4:192.0.2.10:{}]/"_f << Port);
			fExpectNoTicket("Host name", "wss://host.test:{}/"_f << Port);
			fExpectNoTicket("Loopback", "wss://127.0.0.1:{}/"_f << Port);
			fExpectNoTicket("IPv6", "wss://[IPv6:2001:db8::10]:{}/"_f << Port);
			fExpectNoTicket("Not an IPv4 address", "wss://192.0.2.256:{}/"_f << Port);
			fExpectNoTicket("Text after a NUL", "wss://192.0.2.10%00x:{}/"_f << Port);
			fExpectNoTicket("Malformed URL", "wss://192.0.2.10:{}/%zz"_f << Port);

			ServerTrustManager->f_BlockDestroy(RunLoopHelper.m_pRunLoop->f_ActorDestroyLoop());
		}
		{
			DMibTestPath("Tickets for a translated wildcard listen");
			CActorRunLoopTestHelper RunLoopHelper;

			CState State{RunLoopHelper.m_pRunLoop, _fDatabaseFactory, _fCleanup, {}, _RootDir};

			TCActor<CDistributedActorTrustManager> ServerTrustManager = State.f_CreateServerTrustManager
				(
					{
						.m_TranslateHostnames = {{"wildcard.test", "IPv4:0.0.0.0"}, {"IPv4:0.0.0.0", "IPv4:127.0.0.1"}}
						, .m_ReconnectDelay = 1_ms
					}
				)
			;

			auto fAddListen = [&](CStr const &_URL)
				{
					DMibTestPath(_URL);
					CDistributedActorTrustManager_Address Address;
					Address.m_URL = _URL;
					ServerTrustManager(&CDistributedActorTrustManager::f_AddListen, Address, 0).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);

					uint16 Port = ServerTrustManager(&CDistributedActorTrustManager::f_GetListenAddress, Address).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout).m_URL.f_GetPort();
					DMibAssert(Port, !=, 0);
					return Port;
				}
			;

			uint16 TranslatedToWildcardPort = fAddListen("wss://wildcard.test:0/");
			uint16 TranslatedFromWildcardPort = fAddListen("wss://[IPv4:0.0.0.0]:0/");

			auto fGenerateTicket = [&](uint16 _Port)
				{
					CDistributedActorTrustManager_Address Address;
					Address.m_URL = "wss://[IPv4:192.0.2.10]:{}/"_f << _Port;
					return ServerTrustManager(&CDistributedActorTrustManager::f_GenerateConnectionTicket, Address, nullptr, nullptr).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				}
			;

			{
				DMibTestPath("Host translated to the wildcard address");
				DMibExpect(fGenerateTicket(TranslatedToWildcardPort).m_Ticket.m_ServerAddress.m_URL.f_GetPort(), ==, TranslatedToWildcardPort);
			}
			{
				DMibTestPath("Wildcard address translated to a specific address");
				DMibExpectExceptionType(fGenerateTicket(TranslatedFromWildcardPort), NException::CException);
			}

			ServerTrustManager->f_BlockDestroy(RunLoopHelper.m_pRunLoop->f_ActorDestroyLoop());
		}
	}

	void CDistributedActorTrustManager_Tests::fp_DoDatabaseConversionTests()
	{
		DMibTestSuite("Host Permissions to Permissions")
		{
			CActorRunLoopTestHelper RunLoopHelper;

			NStr::CStr BaseDirectory = NFile::CFile::fs_GetProgramDirectory() + "/TestTrustManager/TestDatababseConversion";
			if (NFile::CFile::fs_FileExists(BaseDirectory))
				NFile::CFile::fs_DeleteDirectoryRecursive(BaseDirectory);

			NFile::CFile::fs_CreateDirectory(BaseDirectory / "HostPermissions");
			NFile::CFile::fs_WriteStringToFile
				(
					BaseDirectory / "BasicConfig.json"
					, R"---(
						{
							"HostID": "gib5oMQHBfS6hpSDv",
							"CAPrivateKey": {
								"$binary": ""
							},
							"CACertificate": {
								"$binary": ""
							}
						}
					)---"
				)
			;
			NFile::CFile::fs_WriteStringToFile
				(
					BaseDirectory / "HostPermissions/8MJEEHW9rbRfQKcf8.json"
					, R"---(
						{
							"Permissions": [
								"Application/ReadAll",
								"Application/TagAll",
								"Application/WriteAll"
							]
						}
					)---"
				)
			;

			auto DatabaseActor = fg_ConstructActor<CDistributedActorTrustManagerDatabase_JsonDirectory>(BaseDirectory);
			DatabaseActor(&ICDistributedActorTrustManagerDatabase::f_GetBasicConfig).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
			auto Permissions = DatabaseActor(&ICDistributedActorTrustManagerDatabase::f_EnumPermissions, true).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);

			DMibAssertTrue(Permissions.f_FindEqual(CPermissionIdentifiers{"8MJEEHW9rbRfQKcf8", ""}));
			DMibExpectFalse(Permissions.f_FindEqual(CPermissionIdentifiers{"8MJEEHW9rbRfQKcf8", ""})->m_Permissions.f_IsEmpty());

			DMibExpect(NFile::CFile::fs_FindFiles(BaseDirectory / "HostPermissions/*").f_GetLen(), ==, 0);
			auto PermissionFiles = NFile::CFile::fs_FindFiles(BaseDirectory / "Permissions/*");
			DMibAssert(PermissionFiles.f_GetLen(), ==, 1);
			DMibExpect(NFile::CFile::fs_GetFile(PermissionFiles[0]), ==, "H_8MJEEHW9rbRfQKcf8.json");

			fg_Move(DatabaseActor).f_Destroy().f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);

			{
				DMibTestPath("After reload");
				auto DatabaseActor = fg_ConstructActor<CDistributedActorTrustManagerDatabase_JsonDirectory>(BaseDirectory);
				DatabaseActor(&ICDistributedActorTrustManagerDatabase::f_GetBasicConfig).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);

				auto Permissions = DatabaseActor(&ICDistributedActorTrustManagerDatabase::f_EnumPermissions, true).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
				DMibAssertTrue(Permissions.f_FindEqual(CPermissionIdentifiers{"8MJEEHW9rbRfQKcf8", ""}));
				DMibExpectFalse(Permissions.f_FindEqual(CPermissionIdentifiers{"8MJEEHW9rbRfQKcf8", ""})->m_Permissions.f_IsEmpty());
			}
		};

		DMibTestSuite("Permissions of the files")
		{
			using namespace NFile;

			CActorRunLoopTestHelper RunLoopHelper;

			EFileAttrib ValidAttributes = CFile::fs_GetValidAttributes();
			constexpr EFileAttrib c_Read = EFileAttrib_UserRead | EFileAttrib_GroupRead | EFileAttrib_EveryoneRead;
			constexpr EFileAttrib c_Search = EFileAttrib_UserExecute | EFileAttrib_GroupExecute | EFileAttrib_EveryoneExecute;
			constexpr EFileAttrib c_PrivateFile = EFileAttrib_UserRead | EFileAttrib_UserWrite;
#ifdef DPlatformFamily_Windows
			constexpr bool c_bStoresFlag = true;
#else
			constexpr bool c_bStoresFlag = false;
#endif
			auto fGetPermissions = [](CStr const &_Path)
				{
					return CFile::fs_GetAttributes(_Path) & EFileAttrib_AllUnixPermissions;
				}
			;

			CStr Root = CFile::fs_GetProgramDirectory() / "TestTrustManager/TestDatabasePermissions";
			if (CFile::fs_FileExists(Root))
				CFile::fs_DeleteDirectoryRecursive(Root);

			if (!(ValidAttributes & EFileAttrib_UnixAttributesValid))
				return;

			auto fOpen = [&](CStr const &_Directory, bool _bSave)
				{
					auto DatabaseActor = fg_ConstructActor<CDistributedActorTrustManagerDatabase_JsonDirectory>(_Directory);
					auto BasicConfig = DatabaseActor(&ICDistributedActorTrustManagerDatabase::f_GetBasicConfig).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
					if (_bSave)
						DatabaseActor(&ICDistributedActorTrustManagerDatabase::f_SetBasicConfig, BasicConfig).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
					fg_Move(DatabaseActor).f_Destroy().f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);

					return BasicConfig;
				}
			;

			auto fHasFlag = [](CStr const &_Directory)
				{
					return CFile::fs_ReadStringFromFile(_Directory / "BasicConfig.json").f_Find("\"UnixPermissions\": true") >= 0;
				}
			;

			{
				DMibTestPath("New database");
				CStr Directory = Root / "New";
				DMibExpect(fOpen(Directory, true).m_Version, ==, 0x102u);
#ifdef DPlatformFamily_Windows
				DMibExpect(fGetPermissions(Directory), ==, c_PrivateFile | EFileAttrib_UserExecute);
#endif
				DMibExpect(fGetPermissions(Directory / "BasicConfig.json"), ==, c_PrivateFile);
				DMibExpect(fHasFlag(Directory), ==, c_bStoresFlag);
			}
			{
				DMibTestPath("Existing files without a configuration");
				CStr Directory = Root / "WithoutConfig";
				CStr ClientFile = Directory / "Clients/Client.json";
				CFile::fs_CreateDirectory(CFile::fs_GetPath(ClientFile));
				CFile::fs_WriteStringToFile(ClientFile, "{}", false, ValidAttributes | c_Read | EFileAttrib_UserWrite);

				fOpen(Directory, true);
				DMibExpect(fHasFlag(Directory), ==, false);
				fOpen(Directory, false);
				DMibExpect(fHasFlag(Directory), ==, c_bStoresFlag);
				DMibExpect(fGetPermissions(ClientFile), ==, c_bStoresFlag ? c_PrivateFile : (c_Read | EFileAttrib_UserWrite));

				CFile::fs_WriteStringToFile(Directory / "BasicConfig.json", "Broken");
				CDistributedActorTrustManagerDatabase_JsonDirectory::fs_UpdatePermissions(Directory);
				DMibExpect(CFile::fs_ReadStringFromFile(Directory / "BasicConfig.json"), ==, "Broken");
			}
			for (umint iCase = 0; iCase < 3; ++iCase)
			{
				bool bLink = iCase == 1;
				bool bWithoutOpening = iCase == 2;
				DMibTestPath(bLink ? "Existing database, through a link" : bWithoutOpening ? "Existing database, without opening it" : "Existing database");
				CStr Directory = Root / (bLink ? "OldTarget" : bWithoutOpening ? "OldNotOpened" : "Old");
				CStr BasicConfigFile = Directory / "BasicConfig.json";
				CStr ClientFile = Directory / "Clients/Client.json";
				CFile::fs_CreateDirectory(CFile::fs_GetPath(ClientFile));
				CFile::fs_SetAttributes(Directory, ValidAttributes | c_Read | c_Search | EFileAttrib_UserWrite);
				CFile::fs_SetAttributes(CFile::fs_GetPath(ClientFile), ValidAttributes | c_Read | c_Search | EFileAttrib_UserWrite);

				CStr OldConfig = R"---({"HostID": "gib5oMQHBfS6hpSDv", "CAPrivateKey": {"$binary": ""}, "CACertificate": {"$binary": ""}, "Version": )---";
				CFile::fs_WriteStringToFile
					(
						BasicConfigFile
						, OldConfig + (bWithoutOpening ? "257}" : "258}") // 257 is 0x101, which needs a conversion.
						, false
						, ValidAttributes | c_Read | EFileAttrib_UserWrite
					)
				;
				CFile::fs_WriteStringToFile(ClientFile, "{}", false, ValidAttributes | c_Read | EFileAttrib_UserWrite);

				CStr Link = Root / "OldLink";
				if (bLink)
					CFile::fs_CreateSymbolicLink(Directory, Link, EFileAttrib_Directory, ESymbolicLinkFlag_None);

				if (bWithoutOpening)
				{
					CDistributedActorTrustManagerDatabase_JsonDirectory::fs_UpdatePermissions(Directory);
					DMibTestPath("Updated");
					DMibExpect(fHasFlag(Directory), ==, c_bStoresFlag);
					DMibExpect(CFile::fs_ReadStringFromFile(BasicConfigFile).f_Find("\"Version\": 258") >= 0, ==, c_bStoresFlag);
					DMibExpect(fGetPermissions(ClientFile), ==, c_bStoresFlag ? c_PrivateFile : (c_Read | EFileAttrib_UserWrite));
				}
				auto BasicConfig = fOpen(bLink ? Link : Directory, false);
				DMibExpect(BasicConfig.m_Version, ==, 0x102u);
				DMibExpect(BasicConfig.m_HostID, ==, "gib5oMQHBfS6hpSDv");
				DMibExpect(fHasFlag(Directory), ==, c_bStoresFlag);
#ifdef DPlatformFamily_Windows
				DMibExpect(fGetPermissions(Directory), ==, c_PrivateFile | EFileAttrib_UserExecute);
				DMibExpect(fGetPermissions(CFile::fs_GetPath(ClientFile)), ==, c_PrivateFile | EFileAttrib_UserExecute);
				DMibExpect(fGetPermissions(BasicConfigFile), ==, c_PrivateFile);
				DMibExpect(fGetPermissions(ClientFile), ==, c_PrivateFile);

				{
					DMibTestPath("Keeps a mode that was changed since");
					CFile::fs_SetAttributes(ClientFile, ValidAttributes | c_Read | EFileAttrib_UserWrite);
					fOpen(Directory, true);
					DMibExpect(fHasFlag(Directory), ==, true);
					DMibExpect(fGetPermissions(ClientFile), ==, c_Read | EFileAttrib_UserWrite);
				}
				{
					DMibTestPath("Without Unix permissions and back");
					{
						NMib::NPlatform::g_bUnixPermissions = false;
						auto Restore = g_OnScopeExit / [&]
							{
								NMib::NPlatform::g_bUnixPermissions = true;
							}
						;
						for (bool bSave : {false, true})
						{
							DMibTestPath(bSave ? "Save" : "Open");
							fOpen(Directory, bSave);
							DMibExpect(fHasFlag(Directory), ==, false);
						}
					}
					fOpen(Directory, true);
					DMibExpect(fHasFlag(Directory), ==, true);
					DMibExpect(fGetPermissions(Directory), ==, c_PrivateFile | EFileAttrib_UserExecute);
					DMibExpect(fGetPermissions(BasicConfigFile), ==, c_PrivateFile);
					DMibExpect(fGetPermissions(ClientFile), ==, c_PrivateFile);
				}
#else
				DMibExpect(fGetPermissions(Directory), ==, c_Read | c_Search | EFileAttrib_UserWrite);
#endif
			}
		};
	}

	void CDistributedActorTrustManager_Tests::fp_DoTests
		(
			TCActor<CDistributedActorTrustManager> const &_ServerTrustManager
			, TCActor<CDistributedActorTrustManager> const &_ClientTrustManager
			, TCSharedPointer<CDefaultRunLoop> const &_pRunLoop
		)
	{
		CDistributedActorTestHelper ServerHelper{_ServerTrustManager, _pRunLoop};
		CDistributedActorTestHelper ClientHelper{_ClientTrustManager, _pRunLoop};

		ServerHelper.f_Publish<CTestActor>(ServerHelper.f_GetManager()->f_ConstructActor<CTestActor>(), "com.malterlib/Test");
		CStr Subscription = ClientHelper.f_Subscribe("com.malterlib/Test");

		TCDistributedActor<CTestActor> Actor = ClientHelper.f_GetRemoteActor<CTestActor>(Subscription);

		Actor.f_CallActor(&CTestActor::f_TestVoid)().f_CallSync(_pRunLoop, gs_Timeout);

		uint32 Result = Actor.f_CallActor(&CTestActor::f_Test)().f_CallSync(_pRunLoop, gs_Timeout);
		DMibExpect(Result, ==, 5);

		// Interleave priority calls with normal calls
		{
			CPriorityScope HighPriority(CPriorityScope::mc_PriorityHigh);
			uint8 Priority = Actor.f_CallActor(&CTestActor::f_TestPriority)().f_CallSync(_pRunLoop, gs_Timeout);
			DMibExpect(Priority, ==, 64);
		}

		{
			CPriorityScope LowPriority(CPriorityScope::mc_PriorityLow);
			uint8 Priority = Actor.f_CallActor(&CTestActor::f_TestPriority)().f_CallSync(_pRunLoop, gs_Timeout);
			DMibExpect(Priority, ==, 192);
		}

		// Default priority call
		{
			uint8 Priority = Actor.f_CallActor(&CTestActor::f_TestPriority)().f_CallSync(_pRunLoop, gs_Timeout);
			DMibExpect(Priority, ==, 128);
		}
	}

	DMibTestRegister(CDistributedActorTrustManager_Tests, Malterlib::Concurrency);
}
