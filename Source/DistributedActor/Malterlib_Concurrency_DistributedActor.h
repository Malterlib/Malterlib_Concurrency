// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

#include "../Actor/Malterlib_Concurrency_Defines.h"
#include "../Actor/Malterlib_Concurrency_AsyncResult.h"
#include "../Actor/Malterlib_Concurrency_Promise.h"
#include "../Actor/Malterlib_Concurrency_Actor.h"
#include "../Actor/Malterlib_Concurrency_ActorHolder.h"

#include <Mib/Web/HTTP/URL>
#include <Mib/Memory/Allocators/Secure>
#include <Mib/Concurrency/WeakActor>
#include <Mib/Concurrency/ActorFunctorWeak>
#include <Mib/Cryptography/PublicCrypto>
#include <Mib/CommandLine/AnsiEncoding>
#include <Mib/Network/DebugFlags>
#include <Mib/Cryptography/Strength>

#if DMibConfig_Concurrency_DebugSubscriptions
#	define DSubscriptionLogVerbosity Debug
#	define DMibConcurrency_SubscriptionLogVerbosity DMibLogSeverity_Debug
#else
#	define DSubscriptionLogVerbosity DebugVerbose1
#	define DMibConcurrency_SubscriptionLogVerbosity DMibLogSeverity_DebugVerbose1
#endif

namespace NMib::NWeb
{
	struct CWebSocketNewServerConnection;
}

namespace NMib::NConcurrency
{
	struct CDistributedActorWriteStream;
	struct CDistributedActorReadStream;

	struct CActorDistributionManager;
	struct CDistributedActorPublication;
	struct CDistributedActorProtocolVersions;
	struct ICDistributedActorAuthenticationHandler;

	template <typename t_CActor>
	struct TCDistributedActorWrapper;

	template <typename t_CActor>
	struct TCIsActorAlwaysAlive<TCDistributedActorWrapper<t_CActor>> : public TCIsActorAlwaysAlive<t_CActor>
	{
	};

	template <typename t_CActor>
	struct TCIsDistributedActorWrapper
	{
		using CActor = t_CActor;

		static constexpr bool mc_Value = false;
	};

	template <typename t_CActor>
	struct TCIsDistributedActorWrapper<TCDistributedActorWrapper<t_CActor>>
	{
		using CActor = t_CActor;

		static constexpr bool mc_Value = true;
	};

	template <typename t_CActor = CActor>
	using TCDistributedActor = TCActor<TCDistributedActorWrapper<t_CActor>>;

	namespace NPrivate
	{
		struct CDistributedActorData;
		struct CDistributedActorStreamContext;

		struct CDistributedActorStreamContextState;
		struct CDistributedActorSubscriptionReferenceState;

		struct CDistributedActorInterfaceInfo;

		struct ICHost
		{
			ICHost(CDistributedActorHostInfo &&_Info);
			virtual ~ICHost();

			template <typename tf_CStream>
			NStream::CScopeBinaryStreamVersion f_StreamVersion(tf_CStream &_Stream);

			NStorage::CIntrusiveRefCountWithWeak m_RefCount;
			CDistributedActorHostInfo const m_HostInfo;
			NAtomic::TCAtomic<uint32> m_ActorProtocolVersion = 0;
			NAtomic::TCAtomic<bool> m_bDeleted = false;
		};

		auto fg_PublishActor(TCDistributedActor<CActor> &&_Actor, CDistributedActorInterfaceInfo &&_InterfaceInfo, NStr::CStr const &_Namespace, fp32 _WaitForPublicationsTimeout)
			-> TCFuture<CDistributedActorPublication>
		;
	}
}

DMibDefineSharedPointerType(NMib::NConcurrency::NPrivate::CDistributedActorData, true, true);

namespace NMib::NConcurrency
{
	struct CDistributedActorIdentifier
	{
		CDistributedActorIdentifier();
		CDistributedActorIdentifier(NStorage::TCWeakPointer<NPrivate::ICHost> const &_pHost, NStr::CStr const &_ActorID);

		bool operator == (CDistributedActorIdentifier const &_Other) const noexcept = default;
		auto operator <=> (CDistributedActorIdentifier const &_Other) const noexcept = default;

		template <typename tf_CActor>
		COrdering_Weak operator <=> (TCActor<tf_CActor> const &_Right) const noexcept;
		COrdering_Weak operator <=> (TCActor<> const &_Right) const noexcept;

		template <typename tf_CActor>
		bool operator == (TCActor<tf_CActor> const &_Right) const noexcept;
		bool operator == (TCActor<> const &_Right) const noexcept;

		template <typename tf_CStr>
		void f_Format(tf_CStr &o_Str) const;

	private:
		NStorage::TCWeakPointer<NPrivate::ICHost> mp_pHost;
		NStr::CStr mp_ActorID;
	};

	struct CHostInfo
	{
		CHostInfo();
		~CHostInfo();
		CHostInfo(NStr::CStr const &_HostID, NStr::CStr const &_FriendlyName);

		void f_Feed(CDistributedActorWriteStream &_Stream) const;
		void f_Consume(CDistributedActorReadStream &_Stream);

		NStr::CStr f_GetDesc() const;
		NStr::CStr f_GetDescColored(NCommandLine::EAnsiEncodingFlag _AnsiFlags) const;
		static NStr::CStr fs_FormatFriendlyNameForTable(NStr::CStr const &_FriendlyName, NCommandLine::CAnsiEncoding const &_AnsiEncoding);

		bool f_IsEmpty() const;

		auto operator <=> (CHostInfo const &_Right) const noexcept = default;

		template <typename tf_CString>
		void f_Format(tf_CString &o_String) const;

		NStr::CStr m_HostID;
		NStr::CStr m_FriendlyName;
	};

	template <typename t_CActor>
	struct TCDistributedActorWrapper : public t_CActor
	{
		template <typename ...tfp_CParams>
		TCDistributedActorWrapper(tfp_CParams && ...p_Params);
	};

	template <typename t_CActor>
	using TCWeakDistributedActor = TCWeakActor<TCDistributedActorWrapper<t_CActor>>;

	template <typename tf_CActor, typename ...tfp_CParams>
	TCActor<TCDistributedActorWrapper<tf_CActor>> fg_ConstructDistributedActor(TCActor<CActorDistributionManager> const &_DistributionManager, tfp_CParams && ...p_Params);

	template <typename tf_CActor, typename ...tfp_CParams>
	auto fg_ConstructRemoteDistributedActor
		(
			TCActor<CActorDistributionManager> const &_DistributionManager
			, NStr::CStr const &_ActorID
			, NStorage::TCWeakPointer<NPrivate::ICHost> const &_pHost
			, uint32 _ProtocolVersion
			, tfp_CParams && ...p_Params
		)
		-> TCDistributedActor<tf_CActor>
	;

	template
	<
		auto tf_fMemberFunction
		DMibIfNotSupportMemberNameFromMemberPointer(, uint32 tf_NameHash)
		, EVirtualCall tf_VirtualCall
		, typename tf_CActor
		, typename ...tfp_CParams
	>
	auto fg_CallActor(TCActor<TCDistributedActorWrapper<tf_CActor>> &&_Actor, tfp_CParams && ...p_Params) -> NPrivate::TCFutureReturn<decltype(tf_fMemberFunction)>
		requires cActorCallableWithFunctor<tf_fMemberFunction, tf_CActor, tfp_CParams...>
	;

	struct CActorDistributionCryptographyRemoteServer
	{
		template <typename tf_CStream>
		void f_Feed(tf_CStream &_Stream) const;
		template <typename tf_CStream>
		void f_Consume(tf_CStream &_Stream);

		NContainer::CByteVector m_PublicServerCertificate;
		NContainer::CByteVector m_PublicClientCertificate;
	};

	struct CActorDistributionCryptographySettings
	{
		CActorDistributionCryptographySettings(NStr::CStr const &_HostID);
		~CActorDistributionCryptographySettings();

		static NCryptography::CPublicKeySetting fs_DefaultKeySetting();
		void f_GenerateNewCert(NContainer::TCVector<NStr::CStr> const &_HostNames, NCryptography::CPublicKeySetting const &_KeySetting = fs_DefaultKeySetting());
		NContainer::CByteVector f_GenerateRequest() const;
		NContainer::CByteVector f_SignRequest(NContainer::CByteVector const &_Request);
		void f_AddRemoteServer(NWeb::NHTTP::CURL const &_URL, NContainer::CByteVector const &_ServerCert, NContainer::CByteVector const &_ClientCert);
		NStr::CStr f_GetHostID() const;

		template <typename tf_CStream>
		void f_Feed(tf_CStream &_Stream) const;
		template <typename tf_CStream>
		void f_Consume(tf_CStream &_Stream);

		NStr::CStr m_HostID;

		NContainer::CSecureByteVector m_PrivateKey;
		NContainer::CByteVector m_PublicCertificate;

		NContainer::TCMap<NWeb::NHTTP::CURL, CActorDistributionCryptographyRemoteServer> m_RemoteClientCertificates;

		NContainer::TCMap<NStr::CStr, NContainer::CByteVector> m_SignedClientCertificates;

		NStr::CStr m_Subject;

		int32 m_Serial = 0;
	};

	NStr::CStr fg_ValidateAuthenticatedUnixAddress(NStr::CStr const &_Scheme, NStr::CStr const &_Host);

	bool fg_ParseSendWindow(NStr::CStr const &_Text, uint64 &o_Bytes, NStr::CStr &o_Error);
	NStr::CStr fg_FormatSendWindow(uint64 _Bytes);

	struct CActorDistributionConnectionSettings
	{
		CActorDistributionConnectionSettings();
		~CActorDistributionConnectionSettings();

		void f_SetCryptography(CActorDistributionCryptographySettings const &_Settings);

		NWeb::NHTTP::CURL m_ServerURL;           // The scheme selects the transport: wss uses TLS, wsa uses the authenticated unix handshake
		NContainer::CByteVector m_PublicServerCertificate;
		NContainer::CByteVector m_PublicClientCertificate;
		NContainer::CSecureByteVector m_PrivateClientKey;
		NCryptography::CPublicKeySetting m_KeySetting = CActorDistributionCryptographySettings::fs_DefaultKeySetting(); // Domain policy for the wsa peer-leaf whitelist.
		NCryptography::ECryptoStrength m_MinimumCryptoStrength = NCryptography::ECryptoStrength::mc_EquivalentSymmetric256bit;
		bool m_bRetryConnectOnFirstFailure = true;
		bool m_bRetryConnectOnFailure = true;
		bool m_bAllowInsecureConnection = false; // Only enabled when m_PublicServerCertificate is empty
		uint64 m_SendWindowBytes = 0;            // Bytes in flight allowed on sends; 0 is the transport default of eight frames
	};

	struct CActorDistributionListenSettings
	{
		CActorDistributionListenSettings(uint16 _Port, NNetwork::ENetAddressType _AddressType = NNetwork::ENetAddressType_None);
		CActorDistributionListenSettings(NContainer::TCVector<NWeb::NHTTP::CURL> const &_Addresses);
		~CActorDistributionListenSettings();

		void f_SetCryptography(CActorDistributionCryptographySettings const &_Settings);

		NContainer::TCVector<NWeb::NHTTP::CURL> m_ListenAddresses; // The scheme selects the transport per address: wss uses TLS, wsa uses the authenticated unix handshake
		NContainer::CSecureByteVector m_PrivateKey;
		NContainer::CByteVector m_CACertificate;
		NContainer::CByteVector m_PublicCertificate;
		NCryptography::CPublicKeySetting m_KeySetting = CActorDistributionCryptographySettings::fs_DefaultKeySetting(); // Domain policy for the wsa peer-leaf whitelist.
		NCryptography::ECryptoStrength m_MinimumCryptoStrength = NCryptography::ECryptoStrength::mc_EquivalentSymmetric256bit;
		NNetwork::ENetFlag m_ListenFlags = NNetwork::ENetFlag_None;
		bool m_bRetryOnListenFailure = true;
		uint64 m_SendWindowBytes = 0;                              // Bytes in flight allowed on each accepted connection's sends; 0 is the transport default of eight frames
	};

	struct CDistributedActorProtocolVersions
	{
		CDistributedActorProtocolVersions();
		CDistributedActorProtocolVersions(uint32 _MinSupported, uint32 _MaxSupported);

		bool f_HighestSupportedVersion(CDistributedActorProtocolVersions const &_Other, uint32 &o_Version) const;
		bool f_ValidVersion(uint32 _Version);
		auto operator <=> (CDistributedActorProtocolVersions const &_Other) const noexcept = default;

		template <typename tf_CStream>
		void f_Feed(tf_CStream &_Stream) const;
		template <typename tf_CStream>
		void f_Consume(tf_CStream &_Stream);

		uint32 m_MinSupported = TCLimitsInt<uint32>::mc_Max;
		uint32 m_MaxSupported = TCLimitsInt<uint32>::mc_Max;
	};

	struct CDistributedActorInterfaceShare
	{
		CDistributedActorInterfaceShare();
		~CDistributedActorInterfaceShare();
		CDistributedActorInterfaceShare(NContainer::TCVector<uint32> const &_Hierarchy, CDistributedActorProtocolVersions const &_ProtocolVersions, TCDistributedActor<CActor> &&_Actor);

		NContainer::TCVector<uint32> m_Hierarchy;
		CDistributedActorProtocolVersions m_ProtocolVersions;
		TCDistributedActor<CActor> m_Actor;
	};

	template <typename t_CType>
	struct TCDistributedActorInterfaceShare : public CDistributedActorInterfaceShare
	{
		TCDistributedActorInterfaceShare(NContainer::TCVector<uint32> const &_Hierarchy, CDistributedActorProtocolVersions const &_ProtocolVersions, TCDistributedActor<CActor> &&_Actor);

		TCDistributedActor<t_CType> f_GetActor() const;
	};

	template <typename tf_CType>
	CDistributedActorProtocolVersions fg_SubscribeVersions(uint32 _MinSupportedVersion = 0, uint32 _MaxSupportedVersion = TCLimitsInt<uint32>::mc_Max);

	struct CAbstractDistributedActor
	{
		CAbstractDistributedActor();
		CAbstractDistributedActor
			(
				NStr::CStr const &_ActorID
				, NStorage::TCWeakPointer<NPrivate::ICHost> const &_pHost
				, TCWeakActor<CActorDistributionManager> const &_DistributionManager
				, NContainer::TCVector<uint32> const &_InheritanceHierarchy
				, NStr::CStr const &_UniqueHostID
				, CHostInfo const &_HostInfo
				, CDistributedActorProtocolVersions const &_ProtocolVersions
			)
		;

		TCDistributedActor<CActor> f_GetActor(uint32 _TypeHash, CDistributedActorProtocolVersions const &_SupportedVersions) const;
		template <typename tf_CType>
		TCDistributedActor<tf_CType> f_GetActor() const;
		DMibReturnsPart() inline NStr::CStr const &f_GetUniqueHostID() const;
		DMibReturnsPart() inline NStr::CStr const &f_GetRealHostID() const;
		DMibReturnsPart() inline CHostInfo const &f_GetHostInfo() const;
		DMibReturnsPart() inline CDistributedActorProtocolVersions const &f_GetProtocolVersions() const;
		DMibReturnsPart() NContainer::TCVector<uint32> const &f_GetTypeHashes() const;
		inline bool f_IsEmpty() const;
		CDistributedActorIdentifier f_GetIdentifier() const;

	private:
		NStorage::TCWeakPointer<NPrivate::ICHost> mp_pHost;
		NStr::CStr mp_ActorID;
		TCWeakActor<CActorDistributionManager> mp_DistributionManager;

		NContainer::TCVector<uint32> mp_InheritanceHierarchy;
		NStr::CStr mp_UniqueHostID;
		CHostInfo mp_HostInfo;
		CDistributedActorProtocolVersions mp_ProtocolVersions;
	};

	template <typename tf_CFirst>
	NContainer::TCVector<uint32> fg_GetDistributedActorInheritanceHierarchy();

	struct CDistributedActorSecurity
	{
		NContainer::TCVector<NStr::CStr> m_AllowedIncomingConnectionNamespaces;
		NContainer::TCVector<NStr::CStr> m_AllowedOutgoingConnectionNamespaces;
	};

	struct CActorDistributionManager;
	struct CDistributedActorPublication
	{
		CDistributedActorPublication();
		CDistributedActorPublication(CDistributedActorPublication const &_Other) = delete;
		CDistributedActorPublication(CDistributedActorPublication &&_Other);
		~CDistributedActorPublication();

		CDistributedActorPublication &operator = (CDistributedActorPublication const &_Other) = delete;
		CDistributedActorPublication &operator = (CDistributedActorPublication &&_Other);

		bool f_IsValid() const;
		TCFuture<void> f_Destroy(fp32 _WaitForPublicationsTimeout = 10.0);
		TCFuture<void> f_Republish(NStr::CStr _HostID, fp32 _WaitForPublicationsTimeout = 10.0) const;

	private:
		friend struct CActorDistributionManager;
		friend struct CActorDistributionManagerInternal;

		CDistributedActorPublication(TCWeakActor<CActorDistributionManager> const &_DistributionManager, NStr::CStr const &_Namespace, NStr::CStr const &_ActorID);

		TCWeakActor<CActorDistributionManager> mp_DistributionManager;
		NStr::CStr mp_Namespace;
		NStr::CStr mp_ActorID;
	};

	template <typename t_CImplementation>
	struct TCDistributedActorInstance
	{
		~TCDistributedActorInstance();

		TCUnsafeFuture<void> f_Destroy();

		template <typename tf_CFirstInterface, typename ...tfp_CInterfaces, typename tf_CThis>
		auto f_Publish
			(
				TCActor<CActorDistributionManager> const &_DistributionManager
				, DMibOwnActor tf_CThis *_pThis
				, fp32 _WaitForPublicationsTimeout = 10.0
				, NStr::CStr const &_Namespace = tf_CFirstInterface::mc_pDefaultNamespace
			)
			-> TCUnsafeFuture<void>
		;
		template <typename tf_CThis>
		void f_Construct(TCActor<CActorDistributionManager> const &_DistributionManager, DMibOwnActor tf_CThis *_pThis);

		TCDistributedActor<t_CImplementation> m_Actor;
		CDistributedActorPublication m_Publication;
		t_CImplementation *m_pActor = nullptr;

	private:
#if DMibEnableSafeCheck > 0
		DMibOwnActor CActor *mp_pThis = nullptr;
#endif
	};

	struct CDistributedActorListenReference
	{
		CDistributedActorListenReference();
		CDistributedActorListenReference(CDistributedActorListenReference const &_Other) = delete;
		CDistributedActorListenReference(CDistributedActorListenReference &&_Other);
		~CDistributedActorListenReference();

		CDistributedActorListenReference &operator = (CDistributedActorListenReference const &_Other) = delete;
		CDistributedActorListenReference &operator = (CDistributedActorListenReference &&_Other);

		void f_Clear();
		TCFuture<void> f_Stop();

		bool f_IsActive() const;
		TCFuture<NContainer::TCVector<NWeb::NHTTP::CURL>> f_GetListenAddresses();

#if DMibConfig_Tests_Enable
		TCFuture<void> f_Debug_BreakAllConnections(fp64 _Timeout, NNetwork::ESocketDebugFlag _DebugFlags);
		TCFuture<void> f_Debug_SetServerBroken(bool _bBroken);
#endif

	private:
		friend struct CActorDistributionManager;
		friend struct CActorDistributionManagerInternal;

		CDistributedActorListenReference(TCWeakActor<CActorDistributionManager> const &_DistributionManager, NStr::CStr const &_ListenID);

		TCWeakActor<CActorDistributionManager> mp_DistributionManager;
		NStr::CStr mp_ListenID;
	};

	struct CDistributedActorConnectionStatus
	{
		CHostInfo m_HostInfo;
		NStr::CStr m_Error;
		NTime::CTime m_ErrorTime;
		bool m_bConnected = false;
	};

	struct CDistributedActorConnectionReference
	{
		CDistributedActorConnectionReference();
		CDistributedActorConnectionReference(CDistributedActorConnectionReference const &_Other) = delete;
		CDistributedActorConnectionReference(CDistributedActorConnectionReference &&_Other);
		~CDistributedActorConnectionReference();

		CDistributedActorConnectionReference &operator = (CDistributedActorConnectionReference const &_Other) = delete;
		CDistributedActorConnectionReference &operator = (CDistributedActorConnectionReference &&_Other);

		void f_Clear();
		TCFuture<void> f_Disconnect(bool _bPreserveHost = false);
		TCFuture<void> f_Reconnect();
#if DMibConfig_Tests_Enable
		TCFuture<void> f_Debug_Break(fp64 _Timeout, NNetwork::ESocketDebugFlag _DebugFlags);
#endif
		TCFuture<CDistributedActorConnectionStatus> f_GetStatus();
		TCFuture<void> f_UpdateConnectionSettings(CActorDistributionConnectionSettings const &_Settings);
		bool f_IsValid() const;

		NContainer::TCVector<NContainer::CByteVector> const &f_GetCertificateChain() const;

	private:
		friend struct CActorDistributionManager;
		friend struct CActorDistributionManagerInternal;

		CDistributedActorConnectionReference(TCWeakActor<CActorDistributionManager> const &_DistributionManager, NStr::CStr const &_ConnectionID);

		TCWeakActor<CActorDistributionManager> mp_DistributionManager;
		NStr::CStr mp_ConnectionID;
	};

	struct ICActorDistributionManagerAccessHandler : public CActor
	{
		virtual TCFuture<NStr::CStr> f_ValidateClientAccess(NStr::CStr _HostID, NContainer::TCVector<NContainer::CByteVector> _CertificateChain) = 0;
	};

	struct CCallingHostInfo
	{
		CCallingHostInfo();
		CCallingHostInfo
			(
				TCActor<CActorDistributionManager> const &_DistributionManager
				, TCDistributedActor<ICDistributedActorAuthenticationHandler> const &_AuthenticationHandler
				, NStr::CStr const &_UniqueHostID
				, CHostInfo const &_HostInfo
				, NStr::CStr const &_LastExecutionID
				, uint32 _ProtocolVersion
				, NStr::CStr const &_ClaimedUserID
				, NStr::CStr const &_ClaimedUserName
				, NStorage::TCSharedPointerSupportWeak<NPrivate::ICHost> const &_pHost
				, uint8 _CallPriority
			)
		;

		DMibReturnsPart() NStr::CStr const &f_GetRealHostID() const;
		DMibReturnsPart() NStr::CStr const &f_GetUniqueHostID() const;
		DMibReturnsPart() CHostInfo const &f_GetHostInfo() const;
		DMibReturnsPart() NStr::CStr const &f_LastExecutionID() const;
		TCActor<CActorDistributionManager> f_GetDistributionManager() const;
		TCDistributedActor<ICDistributedActorAuthenticationHandler> f_GetAuthenticationHandler() const;
		TCFuture<CActorSubscription> f_OnDisconnect(TCActorFunctorWeak<TCFuture<void> ()> _fOnDisconnect) const;
		uint32 f_GetProtocolVersion() const;
		DMibReturnsPart() NStr::CStr const &f_GetClaimedUserID() const;
		DMibReturnsPart() NStr::CStr const &f_GetClaimedUserName() const;
		NStorage::TCSharedPointerSupportWeak<NPrivate::ICHost> f_GetHost() const;
		uint8 f_GetCallPriority() const;

		bool operator == (CCallingHostInfo const &_Right) const noexcept;
		COrdering_Strong operator <=> (CCallingHostInfo const &_Right) const noexcept;

	protected:
		TCWeakActor<CActorDistributionManager> mp_DistributionManager;
		TCWeakDistributedActor<ICDistributedActorAuthenticationHandler> mp_AuthenticationHandler;
		NStorage::TCWeakPointer<NPrivate::ICHost> mp_pHost;
		NStr::CStr mp_UniqueHostID; // Differs from HostID when anonymous
		CHostInfo mp_HostInfo;
		NStr::CStr mp_LastExecutionID;
		NStr::CStr mp_ClaimedUserID;
		NStr::CStr mp_ClaimedUserName;
		uint32 mp_ProtocolVersion;
		uint8 mp_CallPriority = 128;
	};

	struct CActorDistributionManagerInternal;

	struct CActorDistributionManagerInitSettings
	{
		CActorDistributionManagerInitSettings(NStr::CStr const &_HostID, NStr::CStr const &_Enclave, NStr::CStr const &_FriendlyName);
		CActorDistributionManagerInitSettings(NStr::CStr const &_HostID, NStr::CStr const &_Enclave);

		NStr::CStr m_HostID;
		NStr::CStr m_FriendlyName;
		NFunction::TCFunction<NStr::CStr ()> m_fGetFriendlyName; // Asked for the name on first use when m_FriendlyName is empty
		NStr::CStr m_Enclave;                                    // Hosts with the same enclave are assumed to be from the same distribution
		                                                         // manager instance. If two use the same enclave they will disconnect each other.

		fp64 m_HostTimeout = 10_minutes;
		fp64 m_HostDaemonTimeout = 4_hours;
		fp64 m_ReconnectDelay = 500_ms;
		bool m_bTimeoutForUnixSockets = true;
	};

	template <typename t_CInterface, typename t_CDelegateTo>
	struct TCDistributedInterfaceDelegator : public t_CInterface
	{
		using CActorHolder = CDelegatedActorHolder;

		template <typename ...tfp_CParams>
		TCDistributedInterfaceDelegator(t_CDelegateTo *_pDelegateTo, tfp_CParams && ...p_Params);

		static constexpr bool mc_bAllowInternalAccess = true;
	};

	struct CActorDistributionManagerHolder : public CDefaultActorHolder
	{
		CActorDistributionManagerHolder
			(
				CConcurrencyManager *_pConcurrencyManager
				, bool _bImmediateDelete
				, EPriority _Priority
				, NStorage::TCSharedPointer<ICDistributedActorData> &&_pDistributedActorData
			)
		;

		template <typename tf_CActor, typename ...tfp_CParams>
		TCActor<TCDistributedActorWrapper<tf_CActor>> f_ConstructActor(tfp_CParams && ...p_Params);

		template <typename tf_CActor, typename tf_CDelegateTo, typename ...tfp_CParams>
		TCActor<TCDistributedActorWrapper<TCDistributedInterfaceDelegator<tf_CActor, tf_CDelegateTo>>> f_ConstructInterface(tf_CDelegateTo *_pDelegateTo, tfp_CParams && ...p_Params);
	};

	struct CCallingHostInfoScope final : public CCrossActorCallStateScope
	{
		CCallingHostInfoScope(CCallingHostInfo &&_NewInfo, bool _bAddToCoroutine = true);
		CCallingHostInfoScope(CCallingHostInfoScope &&_Other) = delete;
		~CCallingHostInfoScope();
		void f_Suspend() noexcept override;
		void f_ResumeNoExcept() noexcept override;
		NFunction::TCFunctionMovable<void () noexcept> f_StoreState(bool _bFromSuspend) override;
		void f_InitialSuspend() override;

	private:
		CCallingHostInfo mp_NewInfo;
		CCallingHostInfo mp_PrevInfo;
		CCallingHostInfoScope *mp_pPrevScope = nullptr;
	};

	// Breaks the calling host info chain: code running while this scope is current observes an
	// empty calling host, and actor calls made from it store no per-call restore state (an empty
	// calling host matches the default thread state). Use around local-only call chains started
	// from a context that carries calling host information — for example UI or worker actors
	// created from a distributed app command — where the per-call store/replay of the calling
	// host would otherwise be paid by every actor call forever.
	struct CBreakCallingHostInfoScope
	{
		CCallingHostInfoScope m_Scope{CCallingHostInfo()};
	};

	struct CAuthenticationHandlerIDScope final : public CCrossActorCallStateScope
	{
		CAuthenticationHandlerIDScope(uint32 _HandlerID, bool _bAddToCoroutine = true);
		CAuthenticationHandlerIDScope(CAuthenticationHandlerIDScope &&_Other) = delete;
		~CAuthenticationHandlerIDScope();
		void f_Suspend() noexcept override;
		void f_ResumeNoExcept() noexcept override;
		NFunction::TCFunctionMovable<void () noexcept> f_StoreState(bool _bFromSuspend) override;
		void f_InitialSuspend() override;

		static uint32 fs_GetCurrentHandlerID();

	private:
		uint32 mp_HandlerID;
		uint32 mp_PrevHandlerID = 0;
		CAuthenticationHandlerIDScope *mp_pPrevScope = nullptr;
	};

	struct CPriorityScope final : public CCrossActorCallStateScope
	{
		CPriorityScope(uint8 _Priority, bool _bAddToCoroutine = true);
		CPriorityScope(CPriorityScope &&_Other) = delete;
		~CPriorityScope();
		void f_Suspend() noexcept override;
		void f_ResumeNoExcept() noexcept override;
		NFunction::TCFunctionMovable<void () noexcept> f_StoreState(bool _bFromSuspend) override;
		void f_InitialSuspend() override;

		static uint8 fs_GetCurrentPriority();

		// Named priority levels for convenience
		static constexpr uint8 mc_PriorityHigh = 64;
		static constexpr uint8 mc_PriorityNormal = 128;
		static constexpr uint8 mc_PriorityLow = 192;

	private:
		uint8 mp_Priority;
		uint8 mp_PrevPriority = 128;
		CPriorityScope *mp_pPrevScope = nullptr;
	};

	struct CActorDistributionManager : public CActor
	{
		using CActorHolder = CActorDistributionManagerHolder;

		struct CConnectionResult
		{
			CConnectionResult(TCWeakActor<CActorDistributionManager> const &_DistributionManager, NStr::CStr const &_ConnectionID);

			CDistributedActorConnectionReference m_ConnectionReference;
			NStr::CStr m_UniqueHostID;
			NContainer::TCVector<NContainer::CByteVector> m_CertificateChain;
			CHostInfo m_HostInfo;
		};

		struct CHostState
		{
			NStr::CStr m_LastConnectionError;
			NTime::CTime m_LastConnectionErrorTime;
			bool m_bActive = false;
		};

		struct CWebsocketDebugStats
		{
			template <typename tf_CStream>
			void f_Stream(tf_CStream &_Stream);

			uint64 m_nSentBytes = 0;
			uint64 m_nReceivedBytes = 0;
			uint64 m_IncomingDataBufferBytes = 0;
			uint64 m_OutgoingDataBufferBytes = 0;
			fp64 m_SecondsSinceLastSend = 0.0;
			fp64 m_SecondsSinceLastReceive = 0.0;
			uint8 m_State = 0;
		};

		struct CConnectionDebugStats
		{
			template <typename tf_CStream>
			void f_Stream(tf_CStream &_Stream);

			NWeb::NHTTP::CURL m_URL;
			CWebsocketDebugStats m_WebsocketStats;
			bool m_bIncoming = false;
			bool m_bIdentified = false;
		};

		struct CDebugHostStats_PriorityQueue
		{
			template <typename tf_CStream>
			void f_Stream(tf_CStream &_Stream);

			uint64 m_Incoming_NextPacketID = 0;
			uint64 m_Incoming_PacketsQueueLength = 0;
			uint64 m_Incoming_PacketsQueueBytes = 0;
			NContainer::TCVector<uint64> m_Incoming_PacketsQueueIDs;

			uint64 m_Outgoing_CurrentPacketID = 0;
			uint64 m_Outgoing_PacketsQueueLength = 0;
			uint64 m_Outgoing_PacketsQueueBytes = 0;
			NContainer::TCVector<uint64> m_Outgoing_PacketsQueueIDs;

			uint64 m_Outgoing_SentPacketsQueueLength = 0;
			uint64 m_Outgoing_SentPacketsQueueBytes = 0;
			NContainer::TCVector<uint64> m_Outgoing_SentPacketsQueueIDs;
		};

		struct CDebugHostStats
		{
			template <typename tf_CStream>
			void f_Stream(tf_CStream &_Stream);

			NStr::CStr m_HostID;
			NStr::CStr m_UniqueHostID;

			NContainer::TCVector<CConnectionDebugStats> m_Connections;

			NContainer::TCMap<uint8, CDebugHostStats_PriorityQueue> m_PriorityQueues;

			uint64 m_nSentPackets = 0;
			uint64 m_nSentBytes = 0;

			uint64 m_nReceivedPackets = 0;
			uint64 m_nReceivedBytes = 0;

			uint64 m_nDiscardedPackets = 0;
			uint64 m_nDiscardedBytes = 0;

			NStr::CStr m_LastExecutionID;
			NStr::CStr m_ExecutionID;
			NStr::CStr m_FriendlyName;
			NStr::CStr m_LastError;
			NTime::CTime m_LastErrorTime;
		};

		struct CConnectionsDebugStats
		{
			enum class EVersion : uint32
			{
				mc_Initial             = 0x101
				, mc_AddPrioritization = 0x102
			};

			template <typename tf_CStream>
			void f_Stream(tf_CStream &_Stream);

			static constexpr EVersion mc_Version = EVersion::mc_AddPrioritization;

			NContainer::TCVector<CDebugHostStats> m_Hosts;
		};

		CActorDistributionManager(CActorDistributionManagerInitSettings const &_InitSettings);
		~CActorDistributionManager();

		void f_SetSecurity(CDistributedActorSecurity const &_Security);
		void f_SetAccessHandler(TCActor<ICActorDistributionManagerAccessHandler> const &_AccessHandler);
		void f_SetHostnameTranslate(NContainer::TCMap<NStr::CStr, NStr::CStr> const &_TranslateHostnames);

		auto f_SetAuthenticationHandler
			(
				NStorage::TCSharedPointerSupportWeak<NPrivate::ICHost> _pHost
				, NStr::CStr _LastExecutionID
				, TCDistributedActor<ICDistributedActorAuthenticationHandler> _AuthenticationHandler
				, NStr::CStr _UserID
				, NStr::CStr _UserName
				, uint32 _HandlerID
			)
			-> TCFuture<void>
		;
		TCFuture<void> f_RemoveAuthenticationHandler(NStorage::TCSharedPointerSupportWeak<NPrivate::ICHost> _pHost, NStr::CStr _LastExecutionID, uint32 _HandlerID);

		TCFuture<CDistributedActorListenReference> f_Listen(CActorDistributionListenSettings _Settings);
		TCFuture<CConnectionResult> f_Connect(CActorDistributionConnectionSettings _Settings, fp64 _Timeout);

		auto f_CallRemote
			(
				NStorage::TCSharedPointer<NPrivate::CDistributedActorData> _pDistributedActorData
				, NStream::CBinaryStorage _CallData
				, NPrivate::CDistributedActorStreamContext _Context
			)
			-> TCFuture<NStream::CBinaryStorage>
		;

		TCFuture<void> f_KickHost(NStr::CStr _HostID);
		TCFuture<CHostState> f_GetHostState(NStr::CStr _UniqueHostID);

		auto f_SubscribeActors
			(
				NStr::CStr _NameSpace /// Leave empty to subscribe to all actors
				, TCActor<CActor> _Actor
				, NFunction::TCFunctionMovable<TCFuture<void> (CAbstractDistributedActor &&_NewActor)> _fOnNewActor
				, NFunction::TCFunctionMovable<TCFuture<void> (CDistributedActorIdentifier &&_RemovedActor)> _fOnRemovedActor
			)
			-> TCFuture<CActorSubscription>
		;

		CActorSubscription f_SubscribeHostInfoChanged(TCActorFunctorWeak<TCFuture<void> (CHostInfo _HostInfo)> &&_fHostInfoChanged);

		auto f_RegisterWebsocketHandler
			(
				NStr::CStr _Path
				, TCActor<> _Actor
				, NFunction::TCFunctionMutable<TCFuture<void> (NStorage::TCSharedPointer<NWeb::CWebSocketNewServerConnection> const &_pNewServerConnection, NStr::CStr const &_RealHostID)>
				_fNewWebsocketConnection
			)
			-> TCFuture<CActorSubscription>
		;

		void f_PrepareShutdown(fp64 _HostTimeout, fp64 _KillHostsTimeout);
#if DMibConfig_Tests_Enable
		void f_Debug_SetHostTimeouts(fp64 _HostTimeout, fp64 _HostDaemonTimeout);
#endif

		DMibReturnsThreadLocal static CCallingHostInfo const &fs_GetCallingHostInfo();
		static NStr::CStr fs_GetCertificateHostID(NContainer::CByteVector const &_Certificate);
		static NStr::CStr fs_GetCertificateRequestHostID(NContainer::CByteVector const &_Certificate);
		static bool fs_IsValidNamespaceName(NStr::CStr const &_String);
		static bool fs_IsValidHostID(NStr::CStr const &_String);
		static bool fs_IsValidEnclave(NStr::CStr const &_String);
		static bool fs_IsValidUserID(NStr::CStr const &_String);

		TCFuture<CConnectionsDebugStats> f_GetConnectionsDebugStats();
		TCFuture<NStr::CStr> f_GetHostFriendlyName(NStr::CStr _HostID);

		static constexpr NConcurrency::EPriority mc_Priority = NConcurrency::EPriority_Normal;
		static constexpr umint mc_RemoteCallOverhead = 38;
		static constexpr umint mc_RemoteCallReturnOverhead = 19;
		static constexpr umint mc_MaxMessageSize = 24 * 1024 * 1024;
		static constexpr umint mc_HalfMaxMessageSize = mc_MaxMessageSize / 2;

		static_assert(mc_HalfMaxMessageSize > (mc_RemoteCallOverhead + 512));

	private:
		friend auto NPrivate::fg_PublishActor
			(
				TCDistributedActor<CActor> &&_Actor
				, NPrivate::CDistributedActorInterfaceInfo &&_InterfaceInfo
				, NStr::CStr const &_Namespace
				, fp32 _WaitForPublicationsTimeout
			)
			-> TCFuture<CDistributedActorPublication>
		;
		friend struct CDistributedActorPublication;
		friend struct CDistributedActorListenReference;
		friend struct CDistributedActorConnectionReference;
		friend struct CDistributedActorReadStream;
		friend struct CCallingHostInfo;
		friend struct NPrivate::CDistributedActorStreamContextState;
		friend struct NPrivate::CDistributedActorSubscriptionReferenceState;
		friend struct CActorDistributionManagerInternal;

		TCFuture<void> fp_Destroy() override;

		auto fp_PublishActor(TCDistributedActor<CActor> _Actor, NStr::CStr _Namespace, NPrivate::CDistributedActorInterfaceInfo _InterfaceInfo, fp32 _WaitForPublicationsTimeout)
			-> TCFuture<CDistributedActorPublication>
		;

		void fp_RegisterRemoteSubscription
			(
				NStorage::TCSharedPointer<NPrivate::CDistributedActorStreamContextState> const &_pContextState
				, NStr::CStr const &_SubscriptionID
				, uint32 _SubscriptionSequenceID
			)
		;
		TCFuture<void> fp_DestroyRemoteSubscription(NStorage::TCSharedPointerSupportWeak<NPrivate::ICHost> _pHost, NStr::CStr _SubscriptionID, NStr::CStr _LastExecutionID);
		void fp_CleanupRemoteContext(NFunction::TCFunction<void (CActorDistributionManagerInternal &_Internal)> const &_fCleanup);
		void fp_FlushSendPacketQueue(NStorage::TCSharedPointerSupportWeak<NPrivate::ICHost> &&_pHost);
		TCFuture<void> fp_RemoveListen(NStr::CStr _ListenID);
		TCFuture<NContainer::TCVector<NWeb::NHTTP::CURL>> fp_GetListenAddresses(NStr::CStr _ListenID);
#if DMibConfig_Tests_Enable
		TCFuture<void> fp_Debug_BreakAllListenConnections(NStr::CStr _ListenID, fp64 _Timeout, NNetwork::ESocketDebugFlag _DebugFlags);
		TCFuture<void> fp_Debug_SetListenServerBroken(NStr::CStr _ListenID, bool _bBroken);
		TCFuture<void> fp_Debug_BreakConnection(NStr::CStr _ConnectionID, fp64 _Timeout, NNetwork::ESocketDebugFlag _DebugFlags);
#endif
		TCFuture<void> fp_RemoveConnection(NStr::CStr _ConnectionID, bool _bPreserveHost);
		TCFuture<void> fp_UpdateConnectionSettings(NStr::CStr _ConnectionID, CActorDistributionConnectionSettings _Settings);
		TCFuture<void> fp_RemoveActorPublication(NStr::CStr _NamespaceID, NStr::CStr _ActorID, fp32 _WaitForPublicationsTimeout);
		TCFuture<void> fp_RepublishActorPublication(NStr::CStr _NamespaceID, NStr::CStr _ActorID, NStr::CStr _HostID, fp32 _WaitForPublicationsTimeout);
		TCFuture<CDistributedActorConnectionStatus> fp_GetConnectionStatus(NStr::CStr _ConnectionID);
		TCFuture<void> fp_Reconnect(NStr::CStr _ConnectionID);
		CActorSubscription fp_OnRemoteDisconnect(TCActorFunctorWeak<TCFuture<void> ()> &&_fOnDisconnect, NStr::CStr &&_UniqueHostID, NStr::CStr &&_LastExecutionID);

		NStorage::TCUniquePointer<CActorDistributionManagerInternal> mp_pInternal;
	};

	DMibReturnsThreadLocal CCallingHostInfo const &fg_GetCallingHostInfo();
	DMibReturnsThreadLocal NStr::CStr const &fg_GetCallingHostID();
	CActorDistributionManagerInitSettings fg_InitDistributionManager(CActorDistributionManagerInitSettings const &_Settings);
	TCActor<CActorDistributionManager> const &fg_GetDistributionManager();
	void fg_InitDistributedActorSystem();

	template <typename tf_CActor>
	NStr::CStr fg_GetRemoteActorID(TCDistributedActor<tf_CActor> const &_NewActor);

	template <typename tf_CActor>
	NStr::CStr fg_GetRemoteActorID(TCWeakDistributedActor<tf_CActor> const &_NewActor);
}

#define DMibPublishActorFunction(d_Function) DMibConcurrencyRegisterMemberFunctionWithStreams \
	( \
		&d_Function \
		, NMib::NConcurrency::NPrivate::CDistributedActorStreamContext \
		, NMib::NConcurrency::CDistributedActorReadStream \
		, NMib::NConcurrency::CDistributedActorWriteStream \
	)

#define DMibActorFunctionAlternateName(d_Class, d_AlternateName, d_UpToVersion) TCAlternateHashForMemberFunction \
	< \
		::NMib::fg_GetMemberFunctionHash<d_Class>(DMibStringize(d_AlternateName)) \
		, d_UpToVersion \
	>

#ifdef DMibDebug
#	define DMibDelegatedActorImplementation(d_ThisType) \
		d_ThisType *m_pThis; \
		CEmpty self; /* NOLINT(malterlib-variable-naming): hides the actor's self, the name the actor call syntax uses */
#else
#	define DMibDelegatedActorImplementation(d_ThisType) \
		d_ThisType *m_pThis;
#endif

#ifndef DMibPNoShortCuts
#	define DPublishActorFunction DMibPublishActorFunction
#	define DDelegatedActorImplementation DMibDelegatedActorImplementation
#endif

#ifndef DMibPNoShortCuts
using namespace NMib::NConcurrency;
#endif

#include "Malterlib_Concurrency_DistributedActor_Private.h"
#include "Malterlib_Concurrency_DistributedActor_Stream.h"
#include "Malterlib_Concurrency_DistributedActor_AuthenticationHandler.h"
#include "Malterlib_Concurrency_DistributedActor.hpp"

#ifndef DCompiler_MSVC_Workaround
namespace NMib::NConcurrency
{
	extern template struct TCActor<CActorDistributionManager>;

	extern template auto TCActor<CActorDistributionManager>::f_InternalCallActor
		<
			&CActorDistributionManager::f_CallRemote
			, EVirtualCall::mc_NotVirtual
			, NMib::NStorage::TCSharedPointer<NMib::NConcurrency::NPrivate::CDistributedActorData> &&
			, NMib::NStream::CBinaryStorage &&
			, NMib::NConcurrency::NPrivate::CDistributedActorStreamContext &
		>
		(NMib::NStorage::TCSharedPointer<NPrivate::CDistributedActorData> &&, NMib::NStream::CBinaryStorage &&, NPrivate::CDistributedActorStreamContext &) const &
		-> TCFuture<NStream::CBinaryStorage>
	;

	extern template auto TCActor<CActorDistributionManager>::f_InternalCallActor
		<
			&CActorDistributionManager::f_CallRemote
			, EVirtualCall::mc_NotVirtual
			, NMib::NStorage::TCSharedPointer<NMib::NConcurrency::NPrivate::CDistributedActorData> &&
			, NMib::NStream::CBinaryStorage &&
			, NMib::NConcurrency::NPrivate::CDistributedActorStreamContext &
		>
		(NMib::NStorage::TCSharedPointer<NPrivate::CDistributedActorData> &&, NMib::NStream::CBinaryStorage &&, NPrivate::CDistributedActorStreamContext &) &&
		-> TCFuture<NStream::CBinaryStorage>
	;
}
#endif
