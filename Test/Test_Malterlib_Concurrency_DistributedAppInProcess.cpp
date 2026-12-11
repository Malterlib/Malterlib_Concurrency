// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <Mib/Test/Exception>
#include <Mib/Concurrency/AsyncDestroy>
#include <Mib/Concurrency/ConcurrencyManager>
#include <Mib/Concurrency/DistributedActorTestHelpers>
#include <Mib/Concurrency/DistributedAppLaunchHelper>
#include <Mib/Concurrency/DistributedTrustTestHelpers>
#include <Mib/Concurrency/LogError>
#include <Mib/File/File>

using namespace NMib;
using namespace NMib::NConcurrency;
using namespace NMib::NStr;

namespace
{
	constexpr fp64 gc_Timeout = 60.0 * NTest::gc_TimeoutMultiplier;
	constexpr fp64 gc_KillHostsTimeout = 1.0; // Bounds the stop of the application when its in-process launcher is destroyed
	constexpr fp64 gc_LongKillHostsTimeout = 3600.0; // Longer than the test waits, so only the deadline of the parent can end the stop
	constexpr fp64 gc_DestroyDeadline = 1.0;

	struct CStuckStopState
	{
		TCPromise<void> m_StopStarted;
		TCPromise<void> m_StopEnded;
	};

	struct CStuckStopApp : public CDistributedAppActor
	{
		CStuckStopApp(NStorage::TCSharedPointer<CStuckStopState> const &_pState, fp64 _KillHostsTimeout);

	private:
		TCFuture<void> fp_StartApp(NEncoding::CEJsonSorted const _Params) override;
		TCFuture<void> fp_StopApp() override;

		NStorage::TCSharedPointer<CStuckStopState> mp_pState;
		TCPromise<void> mp_NeverSet;
	};

	CStuckStopApp::CStuckStopApp(NStorage::TCSharedPointer<CStuckStopState> const &_pState, fp64 _KillHostsTimeout)
		: CDistributedAppActor
		(
			CDistributedAppActor_Settings("DistributedAppInProcessStuckStop")
			.f_KeySetting(CDistributedActorTestKeySettings{})
			.f_MinimumCryptoStrength(NCryptography::ECryptoStrength::mc_EquivalentSymmetric128bit)
			.f_KillHostsTimeoutOnShutdown(_KillHostsTimeout)
		)
		, mp_pState(_pState)
	{
	}

	TCFuture<void> CStuckStopApp::fp_StartApp(NEncoding::CEJsonSorted const _Params)
	{
		co_return {};
	}

	// Never completes: the stop ends only when the coroutine is aborted.
	TCFuture<void> CStuckStopApp::fp_StopApp()
	{
		auto pState = mp_pState;
		auto OnEnd = g_OnScopeExit / [pState]
			{
				pState->m_StopEnded.f_SetResult();
			}
		;

		pState->m_StopStarted.f_SetResult();

		co_await mp_NeverSet.f_Future();

		co_return {};
	}

	struct CStuckDestroyState
	{
		TCPromise<void> m_DestroyStarted;
		TCPromise<void> m_ReleaseDestroy;
		TCPromise<void> m_DestroyEnded;
	};

	struct CStuckDestroyApp : public CDistributedAppActor
	{
		CStuckDestroyApp(NStorage::TCSharedPointer<CStuckDestroyState> const &_pState, fp64 _KillHostsTimeout);

	private:
		TCFuture<void> fp_StartApp(NEncoding::CEJsonSorted const _Params) override;
		TCFuture<void> fp_StopApp() override;
		TCFuture<void> fp_Destroy() override;

		NStorage::TCSharedPointer<CStuckDestroyState> mp_pState;
	};

	CStuckDestroyApp::CStuckDestroyApp(NStorage::TCSharedPointer<CStuckDestroyState> const &_pState, fp64 _KillHostsTimeout)
		: CDistributedAppActor
		(
			CDistributedAppActor_Settings("DistributedAppInProcessStuckDestroy")
			.f_KeySetting(CDistributedActorTestKeySettings{})
			.f_MinimumCryptoStrength(NCryptography::ECryptoStrength::mc_EquivalentSymmetric128bit)
			.f_KillHostsTimeoutOnShutdown(_KillHostsTimeout)
		)
		, mp_pState(_pState)
	{
	}

	TCFuture<void> CStuckDestroyApp::fp_StartApp(NEncoding::CEJsonSorted const _Params)
	{
		co_return {};
	}

	TCFuture<void> CStuckDestroyApp::fp_StopApp()
	{
		co_return {};
	}

	// Waits for the test to release it, which it does after the launcher gave up on the destroy
	TCFuture<void> CStuckDestroyApp::fp_Destroy()
	{
		auto pState = mp_pState;
		pState->m_DestroyStarted.f_SetResult();

		co_await pState->m_ReleaseDestroy.f_Future();
		co_await CDistributedAppActor::fp_Destroy();

		pState->m_DestroyEnded.f_SetResult();

		co_return {};
	}

	struct CStartRecordingState
	{
		TCPromise<void> m_StopStarted;
		TCPromise<void> m_ReleaseStop;
		TCPromise<void> m_ReleaseCommandLine;
		bool m_bStarted = false;
	};

	struct CStartRecordingApp : public CDistributedAppActor
	{
		CStartRecordingApp(NStorage::TCSharedPointer<CStartRecordingState> const &_pState);

	private:
		TCFuture<void> fp_StartApp(NEncoding::CEJsonSorted const _Params) override;
		TCFuture<void> fp_StopApp() override;
		TCFuture<void> fp_FinalizeCommandLine(NStorage::TCSharedPointer<CDistributedAppCommandLineSpecification> _pCommandLine) override;

		NStorage::TCSharedPointer<CStartRecordingState> mp_pState;
	};

	CStartRecordingApp::CStartRecordingApp(NStorage::TCSharedPointer<CStartRecordingState> const &_pState)
		: CDistributedAppActor
		(
			CDistributedAppActor_Settings("DistributedAppInProcessStartRecording")
			.f_KeySetting(CDistributedActorTestKeySettings{})
			.f_MinimumCryptoStrength(NCryptography::ECryptoStrength::mc_EquivalentSymmetric128bit)
			.f_KillHostsTimeoutOnShutdown(gc_KillHostsTimeout)
		)
		, mp_pState(_pState)
	{
	}

	TCFuture<void> CStartRecordingApp::fp_StartApp(NEncoding::CEJsonSorted const _Params)
	{
		mp_pState->m_bStarted = true;
		co_return {};
	}

	// Holds the stop until the test has seen the launch that the stop overlaps fail
	TCFuture<void> CStartRecordingApp::fp_StopApp()
	{
		auto pState = mp_pState;
		pState->m_StopStarted.f_SetResult();

		co_await pState->m_ReleaseStop.f_Future();

		co_return {};
	}

	// Holds the launch in the command line setup until the test has seen the stop begin
	TCFuture<void> CStartRecordingApp::fp_FinalizeCommandLine(NStorage::TCSharedPointer<CDistributedAppCommandLineSpecification> _pCommandLine)
	{
		auto pState = mp_pState;
		co_await pState->m_ReleaseCommandLine.f_Future();

		co_return {};
	}

	auto fg_DestroyTestActors(TCActor<CDistributedApp_LaunchHelper> _LaunchHelper, TCActor<CDistributedActorTrustManager> _TrustManager, TCActor<CTrustManagerDatabaseTestHelper> _Database)
		-> TCFuture<void>
	{
		CLogError LogError("Malterlib/Concurrency/Test");

		if (_LaunchHelper)
			co_await fg_Move(_LaunchHelper).f_Destroy().f_Wrap() > LogError.f_Warning("Failed to destroy launch helper");
		if (_TrustManager)
			co_await fg_Move(_TrustManager).f_Destroy().f_Wrap() > LogError.f_Warning("Failed to destroy trust manager");
		if (_Database)
			co_await fg_Move(_Database).f_Destroy().f_Wrap() > LogError.f_Warning("Failed to destroy trust manager database");

		co_return {};
	}

	struct CDistributedAppInProcess_Tests : public NTest::CTest
	{
		void f_DoTests();
	};

	void CDistributedAppInProcess_Tests::f_DoTests()
	{
		DMibTestSuite("Stop deadline") -> TCFuture<void>
		{
			CStr RootDirectory = NFile::CFile::fs_GetProgramDirectory() / "DistributedAppInProcessTests";
			CStr AppDirectory = RootDirectory / "StuckStop";
			NTest::fg_TestAddCleanupPath(RootDirectory);

			{
				auto BlockingActorCheckout = fg_BlockingActor();
				co_await
					(
						g_Dispatch(BlockingActorCheckout) / [RootDirectory, AppDirectory]
						{
							if (NFile::CFile::fs_FileExists(RootDirectory))
								NFile::CFile::fs_DeleteDirectoryRecursive(RootDirectory);
							NFile::CFile::fs_CreateDirectory(AppDirectory);
						}
					)
				;
			}

			CTrustManagerTestHelper TrustManagerState;
			TCActor<CDistributedActorTrustManager> TrustManager = TrustManagerState.f_TrustManager("DistributedAppInProcessTests");
			TCActor<CDistributedApp_LaunchHelper> LaunchHelper;

			auto DestroyTestActors = co_await fg_AsyncDestroy
				(
					[&]
					{
						return fg_DestroyTestActors(fg_Move(LaunchHelper), fg_Move(TrustManager), fg_Move(TrustManagerState.m_Database));
					}
				)
			;

			CDistributedActorTrustManager_Address Address;
			Address.m_URL = "wss://[UNIX(666):{}]/"_f << NNetwork::fg_GetSafeUnixSocketPath(RootDirectory / "Controller.sock");
			co_await TrustManager(&CDistributedActorTrustManager::f_AddListen, Address, 0);

			CDistributedApp_LaunchHelperDependencies Dependencies;
			Dependencies.m_Address = Address.m_URL;
			Dependencies.m_TrustManager = TrustManager;
			Dependencies.m_DistributionManager = co_await TrustManager(&CDistributedActorTrustManager::f_GetDistributionManager);

			LaunchHelper = fg_ConstructActor<CDistributedApp_LaunchHelper>(Dependencies, !!(NTest::fg_TestReportFlags() & NTest::ETestReportFlag_EnableLogs));

			NStorage::TCSharedPointer<CStuckStopState> pState = fg_Construct();
			auto StopStarted = pState->m_StopStarted.f_Future();
			auto StopEnded = pState->m_StopEnded.f_Future();

			NFunction::TCFunction<TCActor<CDistributedAppActor> ()> fFactory = [pState]() -> TCActor<CDistributedAppActor>
				{
					return fg_Construct<CStuckStopApp>(pState, gc_KillHostsTimeout);
				}
			;

			auto Launch = co_await LaunchHelper(&CDistributedApp_LaunchHelper::f_LaunchInProcess, "StuckStop", AppDirectory, fg_Move(fFactory), NContainer::TCVector<CStr>{})
				.f_Timeout(gc_Timeout, "Timed out launching the in-process app")
			;

			// The destroy ends although the stop of the application never does, and the application drops the stop that still waits
			TCActor<CDistributedAppInProcessActor> InProcess = Launch.m_InProcess;
			auto DestroyResult = co_await fg_Move(InProcess).f_Destroy().f_Timeout(gc_Timeout, "Timed out destroying the in-process app").f_Wrap();
			DMibExpectNoException(DestroyResult.f_Access());

			auto StopStartedResult = co_await fg_Move(StopStarted).f_Timeout(gc_Timeout, "Timed out waiting for the stop of the app to start").f_Wrap();
			DMibExpectNoException(StopStartedResult.f_Access());

			auto StopEndedResult = co_await fg_Move(StopEnded).f_Timeout(gc_Timeout, "Timed out waiting for the stop of the app to be dropped").f_Wrap();
			DMibExpectNoException(StopEndedResult.f_Access());

			co_await Launch.f_Destroy().f_Timeout(gc_Timeout, "Timed out destroying the launch");

			{
				DMibTestPath("Deadline Of The Parent");

				CStr DeadlineAppDirectory = RootDirectory / "StuckStopDeadline";
				{
					auto BlockingActorCheckout = fg_BlockingActor();
					co_await
						(
							g_Dispatch(BlockingActorCheckout) / [DeadlineAppDirectory]
							{
								NFile::CFile::fs_CreateDirectory(DeadlineAppDirectory);
							}
						)
					;
				}

				NStorage::TCSharedPointer<CStuckStopState> pDeadlineState = fg_Construct();
				auto DeadlineStopStarted = pDeadlineState->m_StopStarted.f_Future();
				auto DeadlineStopEnded = pDeadlineState->m_StopEnded.f_Future();

				NFunction::TCFunction<TCActor<CDistributedAppActor> ()> fDeadlineFactory = [pDeadlineState]() -> TCActor<CDistributedAppActor>
					{
						return fg_Construct<CStuckStopApp>(pDeadlineState, gc_LongKillHostsTimeout);
					}
				;

				auto DeadlineLaunch = co_await LaunchHelper
					(
						&CDistributedApp_LaunchHelper::f_LaunchInProcess
						, "StuckStopDeadline"
						, DeadlineAppDirectory
						, fg_Move(fDeadlineFactory)
						, NContainer::TCVector<CStr>{}
					)
					.f_Timeout(gc_Timeout, "Timed out launching the in-process app")
				;

				// The deadline of the parent ends the stop although the kill-hosts timeout of the application is longer than the test waits
				TCActor<CDistributedAppInProcessActor> DeadlineInProcess = DeadlineLaunch.m_InProcess;
				co_await DeadlineInProcess(&CDistributedAppInProcessActor::f_SetDestroyDeadline, NTime::CStopwatch{true}, gc_DestroyDeadline)
					.f_Timeout(gc_Timeout, "Timed out setting the destroy deadline")
				;

				auto DeadlineDestroyResult = co_await fg_Move(DeadlineInProcess).f_Destroy().f_Timeout(gc_Timeout, "Timed out destroying the in-process app").f_Wrap();
				DMibExpectNoException(DeadlineDestroyResult.f_Access());

				auto DeadlineStopStartedResult = co_await fg_Move(DeadlineStopStarted).f_Timeout(gc_Timeout, "Timed out waiting for the stop of the app to start").f_Wrap();
				DMibExpectNoException(DeadlineStopStartedResult.f_Access());

				auto DeadlineStopEndedResult = co_await fg_Move(DeadlineStopEnded).f_Timeout(gc_Timeout, "Timed out waiting for the stop of the app to be dropped").f_Wrap();
				DMibExpectNoException(DeadlineStopEndedResult.f_Access());

				co_await DeadlineLaunch.f_Destroy().f_Timeout(gc_Timeout, "Timed out destroying the launch");
			}

			{
				DMibTestPath("Deadline Of The Parent After The Stop Started");

				CStr ActiveStopAppDirectory = RootDirectory / "StuckStopActiveStop";
				{
					auto BlockingActorCheckout = fg_BlockingActor();
					co_await
						(
							g_Dispatch(BlockingActorCheckout) / [ActiveStopAppDirectory]
							{
								NFile::CFile::fs_CreateDirectory(ActiveStopAppDirectory);
							}
						)
					;
				}

				NStorage::TCSharedPointer<CStuckStopState> pActiveStopState = fg_Construct();
				auto ActiveStopStarted = pActiveStopState->m_StopStarted.f_Future();
				auto ActiveStopEnded = pActiveStopState->m_StopEnded.f_Future();

				NFunction::TCFunction<TCActor<CDistributedAppActor> ()> fActiveStopFactory = [pActiveStopState]() -> TCActor<CDistributedAppActor>
					{
						return fg_Construct<CStuckStopApp>(pActiveStopState, gc_LongKillHostsTimeout);
					}
				;

				auto ActiveStopLaunch = co_await LaunchHelper
					(
						&CDistributedApp_LaunchHelper::f_LaunchInProcess
						, "StuckStopActiveStop"
						, ActiveStopAppDirectory
						, fg_Move(fActiveStopFactory)
						, NContainer::TCVector<CStr>{}
					)
					.f_Timeout(gc_Timeout, "Timed out launching the in-process app")
				;

				// A stop that began with the long kill-hosts timeout of the application ends at the deadline that the parent sets afterwards
				TCActor<CDistributedAppInProcessActor> ActiveStopInProcess = ActiveStopLaunch.m_InProcess;
				auto StopFuture = ActiveStopInProcess(&CDistributedAppInProcessActor::f_StopApp).f_Timeout(gc_Timeout, "Timed out stopping the in-process app");

				auto ActiveStopStartedResult = co_await fg_Move(ActiveStopStarted).f_Timeout(gc_Timeout, "Timed out waiting for the stop of the app to start").f_Wrap();
				DMibExpectNoException(ActiveStopStartedResult.f_Access());

				co_await ActiveStopInProcess(&CDistributedAppInProcessActor::f_SetDestroyDeadline, NTime::CStopwatch{true}, gc_DestroyDeadline)
					.f_Timeout(gc_Timeout, "Timed out setting the destroy deadline")
				;

				// A stop that joins the running stop after the deadline was set ends at the deadline, so the parent can destroy the launcher by it
				auto JoinedStopResult = co_await ActiveStopInProcess(&CDistributedAppInProcessActor::f_StopApp).f_Timeout(gc_Timeout, "Timed out stopping the in-process app").f_Wrap();
				DMibExpectFalse(JoinedStopResult);
				DMibExpectTrue(JoinedStopResult.f_GetExceptionStr().f_Find("at the deadline of the parent") >= 0);

				auto ActiveStopDestroyResult = co_await fg_Move(ActiveStopInProcess).f_Destroy().f_Timeout(gc_Timeout, "Timed out destroying the in-process app").f_Wrap();
				DMibExpectNoException(ActiveStopDestroyResult.f_Access());

				// The destroy of the launcher aborts the stop it waited for
				auto StopResult = co_await fg_Move(StopFuture).f_Wrap();
				DMibExpectFalse(StopResult);
				DMibExpectFalse(StopResult.f_GetExceptionStr().f_Find("Timed out stopping the in-process app") >= 0);

				auto ActiveStopEndedResult = co_await fg_Move(ActiveStopEnded).f_Timeout(gc_Timeout, "Timed out waiting for the stop of the app to be dropped").f_Wrap();
				DMibExpectNoException(ActiveStopEndedResult.f_Access());

				co_await ActiveStopLaunch.f_Destroy().f_Timeout(gc_Timeout, "Timed out destroying the launch");
			}

			{
				DMibTestPath("Destroy Past The Timeout");

				CStr DestroyAppDirectory = RootDirectory / "StuckDestroy";
				{
					auto BlockingActorCheckout = fg_BlockingActor();
					co_await
						(
							g_Dispatch(BlockingActorCheckout) / [DestroyAppDirectory]
							{
								NFile::CFile::fs_CreateDirectory(DestroyAppDirectory);
							}
						)
					;
				}

				NStorage::TCSharedPointer<CStuckDestroyState> pDestroyState = fg_Construct();
				auto DestroyStarted = pDestroyState->m_DestroyStarted.f_Future();
				auto DestroyEnded = pDestroyState->m_DestroyEnded.f_Future();

				// The destroy of the application goes on after the launcher gave up on it, until the test releases it
				auto ReleaseDestroy = g_OnScopeExit / [pDestroyState]
					{
						if (!pDestroyState->m_ReleaseDestroy.f_IsSet())
							pDestroyState->m_ReleaseDestroy.f_SetResult();
					}
				;

				NFunction::TCFunction<TCActor<CDistributedAppActor> ()> fDestroyFactory = [pDestroyState]() -> TCActor<CDistributedAppActor>
					{
						return fg_Construct<CStuckDestroyApp>(pDestroyState, gc_KillHostsTimeout);
					}
				;

				auto DestroyLaunch = co_await LaunchHelper
					(
						&CDistributedApp_LaunchHelper::f_LaunchInProcess
						, "StuckDestroy"
						, DestroyAppDirectory
						, fg_Move(fDestroyFactory)
						, NContainer::TCVector<CStr>{}
					)
					.f_Timeout(gc_Timeout, "Timed out launching the in-process app")
				;

				// The stop reports the destroy that ran past the timeout, also to a stop that overlaps it, and the destroy of the launcher still succeeds
				TCActor<CDistributedAppInProcessActor> DestroyInProcess = DestroyLaunch.m_InProcess;
				auto StopFuture = DestroyInProcess(&CDistributedAppInProcessActor::f_StopApp).f_Timeout(gc_Timeout, "Timed out stopping the in-process app");
				auto OverlappingStopFuture = DestroyInProcess(&CDistributedAppInProcessActor::f_StopApp).f_Timeout(gc_Timeout, "Timed out stopping the in-process app");

				auto StopResult = co_await fg_Move(StopFuture).f_Wrap();
				DMibExpectFalse(StopResult);

				auto OverlappingStopResult = co_await fg_Move(OverlappingStopFuture).f_Wrap();
				DMibExpectFalse(OverlappingStopResult);

				auto DestroyStartedResult = co_await fg_Move(DestroyStarted).f_Timeout(gc_Timeout, "Timed out waiting for the destroy of the app to start").f_Wrap();
				DMibExpectNoException(DestroyStartedResult.f_Access());

				auto LauncherDestroyResult = co_await fg_Move(DestroyInProcess).f_Destroy().f_Timeout(gc_Timeout, "Timed out destroying the in-process app").f_Wrap();
				DMibExpectNoException(LauncherDestroyResult.f_Access());

				pDestroyState->m_ReleaseDestroy.f_SetResult();
				auto DestroyEndedResult = co_await fg_Move(DestroyEnded).f_Timeout(gc_Timeout, "Timed out waiting for the destroy of the app to end").f_Wrap();
				DMibExpectNoException(DestroyEndedResult.f_Access());

				co_await DestroyLaunch.f_Destroy().f_Timeout(gc_Timeout, "Timed out destroying the launch");
			}

			{
				DMibTestPath("Stop During Launch");

				CStr StopDuringLaunchDirectory = RootDirectory / "StopDuringLaunch";
				{
					auto BlockingActorCheckout = fg_BlockingActor();
					co_await
						(
							g_Dispatch(BlockingActorCheckout) / [StopDuringLaunchDirectory]
							{
								NFile::CFile::fs_CreateDirectory(StopDuringLaunchDirectory);
							}
						)
					;
				}

				NStorage::TCSharedPointer<CStartRecordingState> pStartState = fg_Construct();
				auto StopStarted = pStartState->m_StopStarted.f_Future();
				NFunction::TCFunction<TCActor<CDistributedAppActor> ()> fStartRecordingFactory = [pStartState]() -> TCActor<CDistributedAppActor>
					{
						return fg_Construct<CStartRecordingApp>(pStartState);
					}
				;

				NStorage::TCSharedPointer<bool> pSecondConstructed = fg_Construct(false);
				NFunction::TCFunction<TCActor<CDistributedAppActor> ()> fSecondFactory = [pSecondConstructed, pStartState]() -> TCActor<CDistributedAppActor>
					{
						*pSecondConstructed = true;
						return fg_Construct<CStartRecordingApp>(pStartState);
					}
				;

				TCActor<CDistributedAppInProcessActor> StopDuringLaunch = fg_ConstructActor<CDistributedAppInProcessActor>
					(
						Address.m_URL
						, TrustManager
						, g_ActorFunctor / [](CStr _HostID, CCallingHostInfo _HostInfo, NContainer::CByteVector _CertificateRequest) -> TCFuture<void>
						{
							co_return {};
						}
						, "StopDuringLaunch"
						, true
					)
				;
				auto DestroyStopDuringLaunch = co_await fg_AsyncDestroy(StopDuringLaunch);

				auto ReleaseHeld = g_OnScopeExit / [pStartState]
					{
						if (!pStartState->m_ReleaseCommandLine.f_IsSet())
							pStartState->m_ReleaseCommandLine.f_SetResult();
						if (!pStartState->m_ReleaseStop.f_IsSet())
							pStartState->m_ReleaseStop.f_SetResult();
					}
				;

				// The stop begins while the launch waits for the command line of the application, so the application doesn't start
				auto LaunchFuture = StopDuringLaunch(&CDistributedAppInProcessActor::f_Launch, StopDuringLaunchDirectory, fg_Move(fStartRecordingFactory), NContainer::TCVector<CStr>{})
					.f_Timeout(gc_Timeout, "Timed out launching the in-process app")
				;
				auto StopFuture = StopDuringLaunch(&CDistributedAppInProcessActor::f_StopApp).f_Timeout(gc_Timeout, "Timed out stopping the in-process app");

				auto StopStartedResult = co_await fg_Move(StopStarted).f_Timeout(gc_Timeout, "Timed out waiting for the stop of the app to start").f_Wrap();
				DMibExpectNoException(StopStartedResult.f_Access());

				// A launch while the stop runs fails without constructing an application
				auto SecondLaunchResult = co_await StopDuringLaunch
					(
						&CDistributedAppInProcessActor::f_Launch
						, StopDuringLaunchDirectory
						, fg_Move(fSecondFactory)
						, NContainer::TCVector<CStr>{}
					)
					.f_Timeout(gc_Timeout, "Timed out launching the in-process app").f_Wrap()
				;
				DMibExpectException(SecondLaunchResult.f_Access(), DMibErrorInstance("The in-process app 'StopDuringLaunch' is stopping"));
				DMibExpectFalse(*pSecondConstructed);

				pStartState->m_ReleaseCommandLine.f_SetResult();

				auto LaunchResult = co_await fg_Move(LaunchFuture).f_Wrap();
				DMibExpectException(LaunchResult.f_Access(), DMibErrorInstance("The in-process app 'StopDuringLaunch' was stopped while it launched"));

				pStartState->m_ReleaseStop.f_SetResult();

				auto StopResult = co_await fg_Move(StopFuture).f_Wrap();
				DMibExpectNoException(StopResult.f_Access());

				DMibExpectFalse(pStartState->m_bStarted);
			}

			co_return {};
		};
	}

	DMibTestRegister(CDistributedAppInProcess_Tests, Malterlib::Concurrency);
}
