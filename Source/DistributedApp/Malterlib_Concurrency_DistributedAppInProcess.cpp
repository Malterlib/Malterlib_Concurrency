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
		// A running stop destroys the application in mp_DistributedApp after the stop hook of the one it stops, so a new one mustn't replace it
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

			// The kill-hosts timeout of the application replaces the default below once its command line is set up, and again once it has started,
			// as it can set its timeout as it starts. A stop during the launch, a manual one, is bounded by the timeout known when it begins, and at
			// shutdown also by the deadline of the parent.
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

		// A stop that comes while the application launches stops or has destroyed it, so the launch fails instead of starting it or reporting
		// it as started
		auto CheckNotStopped = co_await fg_OnResume
			(
				[this, DistributedApp]() -> NException::CExceptionPointer
				{
					if (mp_bStopping || mp_DistributedApp != DistributedApp)
						return DMibErrorInstance(NStr::fg_Format("The in-process app '{}' was stopped while it launched", mp_Description));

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

	// Ends the stop and destroy of the application, in f_StopApp or the destroy of this actor, by _Seconds after _Start started, also when the
	// kill-hosts timeout of the application ends later, so that the parent fits them into its own shutdown. Set it before them: they read it when
	// they begin.
	TCFuture<void> CDistributedAppInProcessActor::f_SetDestroyDeadline(NTime::CStopwatch _Start, fp64 _Seconds)
	{
		mp_DestroyDeadlineStart = _Start;
		mp_DestroyDeadlineSeconds = _Seconds;

		co_return {};
	}

	// The application is stopped and destroyed within its kill-hosts timeout, or by the deadline of the parent when it ends earlier, so that an
	// application whose stop hangs doesn't hold the app that runs it: the stop gets five sixths of the time and the destroy the rest, and the
	// destroy aborts a stop that still waits. A stop that fails is only logged, as the destroy ends the application anyway. A destroy that fails
	// or runs past the time is returned, as the application can then still hold what it uses. A destroy past the time goes on after this returns,
	// which is safe because the application reaches this actor only through actor functors, and their calls fail once this actor is gone. The
	// exit of the process still waits for that destroy, as for every actor: an application whose destroy never ends has a bug of its own.
	TCFuture<void> CDistributedAppInProcessActor::f_StopApp()
	{
		// Overlapping calls share one stop, so that each reports the result of the teardown and the stop hook of the application runs once. A stop
		// that began before the parent set its deadline doesn't end by it, so a call that joins it waits only until that deadline.
		if (mp_bStopping)
		{
			auto StopFuture = mp_StopWaiters.f_Insert().f_Future();
			if (mp_bStopEndsByDeadline || !mp_DestroyDeadlineStart.f_IsValid())
				co_return co_await fg_Move(StopFuture);

			// Timers need at least a millisecond
			fp64 TimeLeft = fg_Max(mp_DestroyDeadlineSeconds - mp_DestroyDeadlineStart.f_GetTime(), fp64(0.001));
			co_return co_await fg_Move(StopFuture).f_Timeout
				(
					TimeLeft
					, NStr::fg_Format("Timed out waiting for the stop of in-process app '{}' at the deadline of the parent", mp_Description)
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

		// Timers need at least a millisecond
		fp64 StopTimeout = fg_Max(Timeout - Timeout / 6.0, fp64(0.001));

		// A stop past its part goes on in the application, whose destroy aborts it only after the destroy hook, as for every actor. The stop of
		// CDistributedAppActor ends when it resumes during the destroy; a stop hook that uses what the destroy releases checks that itself with
		// f_CheckDestroyedOnResume.
		co_await mp_DistributedApp(&CDistributedAppActor::f_StopApp).f_Timeout(StopTimeout, "Timed out stopping in-process app '{}' after {} s"_f << mp_Description << StopTimeout).f_Wrap()
			> LogError.f_Warning("Failed to stop distributed app")
		;

		// The destroy of this actor destroys the application at the deadline of the parent while the stop waits
		if (!mp_DistributedApp)
			co_return DMibErrorInstance("The in-process app '{}' was destroyed at the deadline of the parent"_f << mp_Description);

		// The application stays reachable through f_Test_Command and f_RunCommandLine until its destroy begins
		fp64 DestroyTimeout = fg_Max(Timeout - Stopwatch.f_GetTime(), fp64(0.001));
		auto DestroyResult = co_await fg_Move(mp_DistributedApp)
			.f_Destroy()
			.f_Timeout(DestroyTimeout, "Timed out destroying in-process app '{}' after {} s"_f << mp_Description << DestroyTimeout)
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

			// A stop that this joined and stopped waiting for at the deadline of the parent still holds the application, which is then destroyed
			// without waiting for it, as a destroy past the time of the stop goes on after it returned
			if (mp_DistributedApp)
				fg_Move(mp_DistributedApp).f_Destroy() > fg_LogWarning("Malterlib/Concurrency/InProcessApp", "Failed to destroy distributed app at the deadline of the parent");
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
