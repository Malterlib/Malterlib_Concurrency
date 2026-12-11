// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

#include <Mib/Core/Core>
#include <Mib/Concurrency/ConcurrencyManager>
#include <Mib/Concurrency/DistributedApp>

namespace NMib::NConcurrency
{
	struct CDistributedAppInProcessActor : public CActor
	{
		using FOnUseTicket = TCActorFunctor<TCFuture<void> (NStr::CStr _HostID, CCallingHostInfo _HostInfo, NContainer::CByteVector _CertificateRequest)>;

		CDistributedAppInProcessActor
			(
				NWeb::NHTTP::CUrl const &_Address
				, TCActor<CDistributedActorTrustManager> const &_TrustManager
				, FOnUseTicket &&_fOnUseTicket
				, NStr::CStr const &_Description
				, bool _bDelegateTrust
			)
		;
		~CDistributedAppInProcessActor();

		auto f_Launch(NStr::CStr _HomeDirectory, NFunction::TCFunction<TCActor<CDistributedAppActor> ()> _fDistributedAppFactory, NContainer::TCVector<NStr::CStr> _Params = {})
			-> TCFuture<NStr::CStr>
		;
		TCFuture<void> f_SetDestroyDeadline(NTime::CStopwatch _Start, fp64 _Seconds);
		TCFuture<void> f_StopApp();

#if DMibConfig_Tests_Enable
		TCFuture<NEncoding::CEJsonSorted> f_Test_Command(NStr::CStr _Command, NEncoding::CEJsonSorted const _Params);
		TCFuture<uint32> f_RunCommandLine(CCallingHostInfo _CallingHost, NStr::CStr _Command, NEncoding::CEJsonSorted _Params, NStorage::TCSharedPointer<CCommandLineControl> _pCommandLine);
#endif

	private:
		struct CHandleRequest
		{
			CActorSubscription m_NotificationsSubscription;
		};

		TCFuture<CDistributedActorTrustManager::CTrustTicket> fp_HandleTicketRequest();

		TCFuture<void> fp_StopApp();
		TCFuture<void> fp_Destroy();

		TCActor<CDistributedActorTrustManager> mp_TrustManager;
		NWeb::NHTTP::CUrl mp_Address;
		NStr::CStr mp_Description;
		FOnUseTicket mp_fOnUseTicket;
		NContainer::TCMap<NStr::CStr, CHandleRequest> mp_HandleRequests;
		NContainer::TCVector<TCPromise<void>> mp_StopWaiters; // Calls of f_StopApp that came while mp_bStopping was set, resolved with the result of that stop
		TCActor<CDistributedAppActor> mp_DistributedApp;
		NTime::CStopwatch mp_DestroyDeadlineStart;            // Valid when the parent has set a deadline, which ends mp_DestroyDeadlineSeconds after this started
		fp64 mp_StopTimeout = 0.0;                            // The kill-hosts timeout of the application, which bounds its stop and destroy when this actor is destroyed
		fp64 mp_DestroyDeadlineSeconds = 0.0;
		bool mp_bDelegateTrust = false;
		bool mp_bStopping = false;
		bool mp_bStopEndsByDeadline = false;                  // The running stop began after the parent set its deadline, so it ends by it
	};
}
