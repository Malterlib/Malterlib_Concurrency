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
		NContainer::TCVector<TCPromise<void>> mp_StopWaiters; // A joining call can time out before its promise receives the stop result.
		TCActor<CDistributedAppActor> mp_DistributedApp;
		NTime::CStopwatch mp_DestroyDeadlineStart;            // The parent measures its deadline from the start of this stopwatch.
		fp64 mp_StopTimeout = 0.0;                            // The app's kill-hosts timeout supplies the budget for stopping and destroying the app.
		fp64 mp_DestroyDeadlineSeconds = 0.0;
		bool mp_bDelegateTrust = false;
		bool mp_bStopping = false;
		bool mp_bStopEndsByDeadline = false;                  // The parent had already set a deadline when the current stop began.
	};
}
