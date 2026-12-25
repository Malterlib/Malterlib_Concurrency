// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

#include <Mib/Concurrency/ConcurrencyDefines>
#include <Mib/Encoding/EJson>
#include "../Actor/Malterlib_Concurrency_Actor.h"
#include "../DistributedActor/Malterlib_Concurrency_DistributedActor.h"
#include "Malterlib_Concurrency_DistributedTrust_Shared.h"
#include "Malterlib_Concurrency_DistributedTrust_AuthData.h"

namespace NMib::NConcurrency::NDistributedActorTrustManagerDatabase
{
	struct CBasicConfig
	{
		template <typename tf_CStream>
		void f_Feed(tf_CStream &_Stream) const;
		template <typename tf_CStream>
		void f_Consume(tf_CStream &_Stream);

		static constexpr uint32 mc_Version = 0x103;
		static constexpr uint32 mc_ConversionVersion = 0x102;

		NStr::CStr m_HostID;
		NContainer::CSecureByteVector m_CAPrivateKey;
		NContainer::CByteVector m_CACertificate;

		uint32 m_Version = mc_ConversionVersion;
		bool m_bUnixPermissions = false; // Lets the Windows JSON store skip reapplying private modes on open.
	};

	struct CServerCertificate
	{
		template <typename tf_CStream>
		void f_Feed(tf_CStream &_Stream) const;
		template <typename tf_CStream>
		void f_Consume(tf_CStream &_Stream);

		static constexpr uint32 mc_Version = 0x101;

		NContainer::CSecureByteVector m_PrivateKey;
		NContainer::CByteVector m_PublicCertificate;
	};

	struct CListenConfig
	{
		template <typename tf_CStream>
		void f_Feed(tf_CStream &_Stream) const;
		template <typename tf_CStream>
		void f_Consume(tf_CStream &_Stream);
		uint64 f_GetEffectiveSendWindowBytes(uint64 _DefaultSendWindowBytes) const;

		static constexpr uint32 mc_Version = 0x102;

		uint64 m_SendWindowBytes = 0; // Bytes in flight per accepted connection; zero inherits the trust-manager default.
	};

	struct CClient
	{
		template <typename tf_CStream>
		void f_Feed(tf_CStream &_Stream) const;
		template <typename tf_CStream>
		void f_Consume(tf_CStream &_Stream);

		static constexpr uint32 mc_Version = 0x102;

		NContainer::CByteVector m_PublicCertificate;
		NStr::CStr m_LastFriendlyName;
	};

	struct CClientConnection
	{
		template <typename tf_CStream>
		void f_Feed(tf_CStream &_Stream) const;
		template <typename tf_CStream>
		void f_Consume(tf_CStream &_Stream);
		CHostInfo f_GetHostInfo() const;
		int32 f_GetEffectiveConnectionConcurrency(int32 _DefaultConcurrency) const;
		uint64 f_GetEffectiveSendWindowBytes(uint64 _DefaultSendWindowBytes) const;

		static constexpr uint32 mc_Version = 0x104;

		NContainer::CByteVector m_PublicServerCertificate;
		NContainer::CByteVector m_PublicClientCertificate;
		NStr::CStr m_LastFriendlyName;
		int32 m_ConnectionConcurrency = -1;
		uint64 m_SendWindowBytes = 0; // Bytes in flight per connection; zero inherits the trust-manager default.
	};

	struct CNamespace
	{
		template <typename tf_CStream>
		void f_Feed(tf_CStream &_Stream) const;
		template <typename tf_CStream>
		void f_Consume(tf_CStream &_Stream);

		static constexpr uint32 mc_Version = 0x101;

		NContainer::TCSet<NStr::CStr> m_AllowedHosts;
	};

	struct CPermissions
	{
		template <typename tf_CStream>
		void f_Feed(tf_CStream &_Stream) const;
		template <typename tf_CStream>
		void f_Consume(tf_CStream &_Stream);

		static constexpr uint32 mc_Version = 0x102;

		NContainer::TCMap<NStr::CStr, CPermissionRequirements> m_Permissions;
	};

	struct CUserInfo
	{
		template <typename tf_CStream>
		void f_Feed(tf_CStream &_Stream) const;
		template <typename tf_CStream>
		void f_Consume(tf_CStream &_Stream);

		static constexpr uint32 mc_Version = 0x101;

		NStr::CStr m_UserName;
		NContainer::TCMap<NStr::CStr, NEncoding::CEJsonSorted> m_Metadata;
	};

	struct CDefaultUser
	{
		template <typename tf_CStream>
		void f_Feed(tf_CStream &_Stream) const;
		template <typename tf_CStream>
		void f_Consume(tf_CStream &_Stream);

		static constexpr uint32 mc_Version = 0x101;

		NStr::CStr m_UserID;
	};

	struct CUserAuthenticationFactor
	{
		template <typename tf_CStream>
		void f_Feed(tf_CStream &_Stream) const;
		template <typename tf_CStream>
		void f_Consume(tf_CStream &_Stream);
		CUserAuthenticationFactor const &operator = (NConcurrency::CAuthenticationData const &_Data);

		static constexpr uint32 mc_Version = 0x101;

		EAuthenticationFactorCategory m_Category = EAuthenticationFactorCategory_None;
		NStr::CStr m_Name;
		NContainer::TCMap<NStr::CStr, NEncoding::CEJsonSorted> m_PublicData;
		NContainer::TCMap<NStr::CStr, NEncoding::CEJsonSorted> m_PrivateData;
	};
}

namespace NMib::NConcurrency
{
	struct ICDistributedActorTrustManagerDatabase : public NConcurrency::CActor
	{
		using CBasicConfig = NDistributedActorTrustManagerDatabase::CBasicConfig;
		using CServerCertificate = NDistributedActorTrustManagerDatabase::CServerCertificate;
		using CListenConfig = NDistributedActorTrustManagerDatabase::CListenConfig;
		using CClient = NDistributedActorTrustManagerDatabase::CClient;
		using CClientConnection = NDistributedActorTrustManagerDatabase::CClientConnection;
		using CNamespace = NDistributedActorTrustManagerDatabase::CNamespace;
		using CPermissions = NDistributedActorTrustManagerDatabase::CPermissions;
		using CUserInfo = NDistributedActorTrustManagerDatabase::CUserInfo;
		using CDefaultUser = NDistributedActorTrustManagerDatabase::CDefaultUser;
		using CUserAuthenticationFactor = NDistributedActorTrustManagerDatabase::CUserAuthenticationFactor;

		virtual TCFuture<CBasicConfig> f_GetBasicConfig() = 0;
		virtual TCFuture<void> f_SetBasicConfig(CBasicConfig _BasicConfig) = 0;
		virtual TCFuture<int32> f_GetNewCertificateSerial() = 0;
		virtual TCFuture<CDefaultUser> f_GetDefaultUser() = 0;
		virtual TCFuture<void> f_SetDefaultUser(CDefaultUser _DefaultUser) = 0;

		virtual TCFuture<NContainer::TCMap<NStr::CStr, CServerCertificate>> f_EnumServerCertificates(bool _bIncludeFullInfo) = 0;
		virtual TCFuture<CServerCertificate> f_GetServerCertificate(NStr::CStr _HostName) = 0;
		virtual TCFuture<void> f_AddServerCertificate(NStr::CStr _HostName, CServerCertificate _Certificate) = 0;
		virtual TCFuture<void> f_SetServerCertificate(NStr::CStr _HostName, CServerCertificate _Certificate) = 0;
		virtual TCFuture<void> f_RemoveServerCertificate(NStr::CStr _HostName) = 0;

		virtual TCFuture<NContainer::TCMap<CDistributedActorTrustManager_Address, CListenConfig>> f_EnumListenConfigs() = 0;
		virtual TCFuture<void> f_AddListenConfig(CDistributedActorTrustManager_Address _Address, CListenConfig _Config) = 0;
		virtual TCFuture<void> f_SetListenConfig(CDistributedActorTrustManager_Address _Address, CListenConfig _Config) = 0;
		virtual TCFuture<void> f_RemoveListenConfig(CDistributedActorTrustManager_Address _Address) = 0;
		virtual TCFuture<NStorage::TCOptional<CDistributedActorTrustManager_Address>> f_GetPrimaryListen() = 0;
		virtual TCFuture<void> f_SetPrimaryListen(NStorage::TCOptional<CDistributedActorTrustManager_Address> _Address) = 0;

		virtual TCFuture<NContainer::TCMap<NStr::CStr, CClient>> f_EnumClients(bool _bIncludeFullInfo) = 0;
		virtual TCFuture<CClient> f_GetClient(NStr::CStr _HostID) = 0;
		virtual TCFuture<NStorage::TCUniquePointer<CClient>> f_TryGetClient(NStr::CStr _HostID) = 0;
		virtual TCFuture<bool> f_HasClient(NStr::CStr _HostID) = 0;
		virtual TCFuture<void> f_AddClient(NStr::CStr _HostID, CClient _Client) = 0;
		virtual TCFuture<void> f_SetClient(NStr::CStr _HostID, CClient _Client) = 0;
		virtual TCFuture<void> f_RemoveClient(NStr::CStr _HostID) = 0;

		virtual TCFuture<NContainer::TCMap<CDistributedActorTrustManager_Address, CClientConnection>> f_EnumClientConnections(bool _bIncludeFullInfo) = 0;
		virtual TCFuture<CClientConnection> f_GetClientConnection(CDistributedActorTrustManager_Address _Address) = 0;
		virtual TCFuture<void> f_AddClientConnection(CDistributedActorTrustManager_Address _Address, CClientConnection _ClientConnection) = 0;
		virtual TCFuture<void> f_SetClientConnection(CDistributedActorTrustManager_Address _Address, CClientConnection _ClientConnection) = 0;
		virtual TCFuture<void> f_RemoveClientConnection(CDistributedActorTrustManager_Address _Address) = 0;

		virtual TCFuture<NContainer::TCMap<NStr::CStr, CNamespace>> f_EnumNamespaces(bool _bIncludeFullInfo) = 0;
		virtual TCFuture<CNamespace> f_GetNamespace(NStr::CStr _NamespaceName) = 0;
		virtual TCFuture<void> f_AddNamespace(NStr::CStr _NamespaceName, CNamespace _Namespace) = 0;
		virtual TCFuture<void> f_SetNamespace(NStr::CStr _NamespaceName, CNamespace _Namespace) = 0;
		virtual TCFuture<void> f_RemoveNamespace(NStr::CStr _NamespaceName) = 0;

		virtual TCFuture<NContainer::TCMap<CPermissionIdentifiers, CPermissions>> f_EnumPermissions(bool _bIncludeFullInfo) = 0;
		virtual TCFuture<CPermissions> f_GetPermissions(CPermissionIdentifiers _Identity) = 0;
		virtual TCFuture<void> f_AddPermissions(CPermissionIdentifiers _Identity, CPermissions _Permissions) = 0;
		virtual TCFuture<void> f_SetPermissions(CPermissionIdentifiers _Identity, CPermissions _Permissions) = 0;
		virtual TCFuture<void> f_RemovePermissions(CPermissionIdentifiers _Identity) = 0;

		virtual TCFuture<NContainer::TCMap<NStr::CStr, CUserInfo>> f_EnumUsers(bool _bIncludeFullInfo) = 0;
		virtual TCFuture<CUserInfo> f_GetUserInfo(NStr::CStr _User) = 0;
		virtual TCFuture<void> f_AddUser(NStr::CStr _User, CUserInfo _UserInfo) = 0;
		virtual TCFuture<void> f_SetUserInfo(NStr::CStr _User, CUserInfo _UserInfo) = 0;
		virtual TCFuture<void> f_RemoveUser(NStr::CStr _User) = 0;

		virtual TCFuture<NContainer::TCMap<NStr::CStr, NContainer::TCMap<NStr::CStr, CUserAuthenticationFactor>>> f_EnumAuthenticationFactor(bool _bIncludeFullInfo) = 0;
		virtual TCFuture<void> f_AddUserAuthenticationFactor(NStr::CStr _UserID, NStr::CStr _FactorID, CUserAuthenticationFactor _Factor) = 0;
		virtual TCFuture<void> f_SetUserAuthenticationFactor(NStr::CStr _UserID, NStr::CStr _FactorID, CUserAuthenticationFactor _Factor) = 0;
		virtual TCFuture<void> f_RemoveUserAuthenticationFactor(NStr::CStr _UserID, NStr::CStr _FactorID) = 0;

		virtual TCFuture<NStr::CStr> f_GetClientLastFriendlyName(NStr::CStr _HostID) = 0;
	};
}

#include "Malterlib_Concurrency_DistributedTrust_Database.hpp"
