// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <Mib/Test/Exception>

#include <Mib/Concurrency/ConcurrencyManager>
#include <Mib/Concurrency/Actor/Timer>
#include <Mib/Concurrency/Actor/Lock>

namespace NTestActor2
{
	static fp64 const gs_SecondsToWait = 1.0 / 1000.0;
	using namespace NMib::NConcurrency;
	using namespace NMib;
	using namespace NMib::NTime;
	using namespace NMib::NThread;
	using namespace NMib::NFunction;

	fp64 g_Timeout = 60.0 * NMib::NTest::gc_TimeoutMultiplier;

	constinit static NAtomic::TCAtomic<umint> gs_nDestroyedActors{0};

	struct CTestActor : public CActor
	{
		void f_TestValue();

		TCFuture<void> f_TestValueFuture();

		int f_TestValue1(int _Value);

		TCFuture<int> f_TestValue1Future(int _Value);

		int f_TestValue2(int _Value0, int _Value1);

		int f_TestValue3(int _Value0, int _Value1, int _Value2);

		int f_TestValue4(int _Value0, int _Value1, int _Value2, int _Value3);

		int f_TestValue5(int _Value0, int _Value1, int _Value2, int _Value3, int _Value4);

		int f_TestValue6(int _Value0, int _Value1, int _Value2, int _Value3, int _Value4, int _Value5);

		int f_TestValue7(int _Value0, int _Value1, int _Value2, int _Value3, int _Value4, int _Value5, int _Value6);

		int f_TestValue8(int _Value0, int _Value1, int _Value2, int _Value3, int _Value4, int _Value5, int _Value6, int _Value7);

		TCFuture<void> f_TestPromise();

		TCFuture<int> f_TestPromiseRet();
	};

	void CTestActor::f_TestValue()
	{
	}

	TCFuture<void> CTestActor::f_TestValueFuture()
	{
		co_return {};
	}

	int CTestActor::f_TestValue1(int _Value)
	{
		return _Value;
	}

	TCFuture<int> CTestActor::f_TestValue1Future(int _Value)
	{
		co_return _Value;
	}

	int CTestActor::f_TestValue2(int _Value0, int _Value1)
	{
		return _Value0 + _Value1;
	}

	int CTestActor::f_TestValue3(int _Value0, int _Value1, int _Value2)
	{
		return _Value0 + _Value1 + _Value2;
	}

	int CTestActor::f_TestValue4(int _Value0, int _Value1, int _Value2, int _Value3)
	{
		return _Value0 + _Value1 + _Value2 + _Value3;
	}

	int CTestActor::f_TestValue5(int _Value0, int _Value1, int _Value2, int _Value3, int _Value4)
	{
		return _Value0 + _Value1 + _Value2 + _Value3 + _Value4;
	}

	int CTestActor::f_TestValue6(int _Value0, int _Value1, int _Value2, int _Value3, int _Value4, int _Value5)
	{
		return _Value0 + _Value1 + _Value2 + _Value3 + _Value4 + _Value5;
	}

	int CTestActor::f_TestValue7(int _Value0, int _Value1, int _Value2, int _Value3, int _Value4, int _Value5, int _Value6)
	{
		return _Value0 + _Value1 + _Value2 + _Value3 + _Value4 + _Value5 + _Value6;
	}

	int CTestActor::f_TestValue8(int _Value0, int _Value1, int _Value2, int _Value3, int _Value4, int _Value5, int _Value6, int _Value7)
	{
		return _Value0 + _Value1 + _Value2 + _Value3 + _Value4 + _Value5 + _Value6 + _Value7;
	}

	TCFuture<void> CTestActor::f_TestPromise()
	{
		TCPromise<void> Promise;

		f_TestValueFuture() > [Promise](NMib::NConcurrency::TCAsyncResult<void> &&_Result)
			{
				Promise.f_SetResult(fg_Move(_Result));
			}
		;

		co_return co_await Promise.f_MoveFuture();
	}

	TCFuture<int> CTestActor::f_TestPromiseRet()
	{
		TCPromise<int> Promise;

		f_TestValue1Future(4) > [Promise](NMib::NConcurrency::TCAsyncResult<int> &&_Result)
			{
				Promise.f_SetResult(fg_Move(_Result));
			}
		;

		co_return co_await Promise.f_MoveFuture();
	}

	struct CLocalActor : public CActor
	{
		using CActorHolder = CDispatchingActorHolder;
	};

	struct CTestActorWithDestroy : public CActor
	{
		~CTestActorWithDestroy();

		TCFuture<void> f_Test();

		TCFuture<void> fp_Destroy() override;
	};

	CTestActorWithDestroy::~CTestActorWithDestroy()
	{
		++gs_nDestroyedActors;
	}

	TCFuture<void> CTestActorWithDestroy::f_Test()
	{
		co_return {};
	}

	TCFuture<void> CTestActorWithDestroy::fp_Destroy()
	{
		co_return {};
	}

	struct CTestActorWithDestroySeparateThread : public CActor
	{
		using CActorHolder = CSeparateThreadActorHolder;

		~CTestActorWithDestroySeparateThread();
	};

	CTestActorWithDestroySeparateThread::~CTestActorWithDestroySeparateThread()
	{
		++gs_nDestroyedActors;
	}

	struct CConcurrency_Tests : public NMib::NTest::CTest
	{
		template <umint t_Align>
		struct TCOverAlignResult
		{
			uint32 m_Value0;
			alignas(t_Align) uint32 m_Value1;
		};

		struct COverAlignActor : public CActor
		{
#if DMibPPtrBits < 64
			TCFuture<TCOverAlignResult<4>> f_Get4();
#endif
			TCFuture<TCOverAlignResult<8>> f_Get8();

			TCFuture<TCOverAlignResult<16>> f_Get16();

			TCFuture<TCOverAlignResult<32>> f_Get32();

			TCFuture<TCOverAlignResult<64>> f_Get64();

			TCFuture<TCOverAlignResult<128>> f_Get128();

			TCFuture<TCOverAlignResult<256>> f_Get256();

			TCFuture<TCOverAlignResult<512>> f_Get512();

#if DMibPPtrBits > 32
			TCFuture<TCOverAlignResult<1024>> f_Get1024();
#endif
		};

		void f_TestAsyncResult();

		void f_DestroyTests();

		void f_GeneralTests();

		void f_OverAlignTests();

		void f_BlockingActorTests();

		void f_DoTests();

	private:
		void fp_SyncOnAllThreads();
	};

#if DMibPPtrBits < 64
	TCFuture<CConcurrency_Tests::TCOverAlignResult<4>> CConcurrency_Tests::COverAlignActor::f_Get4()
	{
		co_return {.m_Value0 = 5, .m_Value1 = 15};
	}
#endif

	TCFuture<CConcurrency_Tests::TCOverAlignResult<8>> CConcurrency_Tests::COverAlignActor::f_Get8()
	{
		co_return {.m_Value0 = 5, .m_Value1 = 15};
	}

	TCFuture<CConcurrency_Tests::TCOverAlignResult<16>> CConcurrency_Tests::COverAlignActor::f_Get16()
	{
		co_return {.m_Value0 = 5, .m_Value1 = 15};
	}

	TCFuture<CConcurrency_Tests::TCOverAlignResult<32>> CConcurrency_Tests::COverAlignActor::f_Get32()
	{
		co_return {.m_Value0 = 5, .m_Value1 = 15};
	}

	TCFuture<CConcurrency_Tests::TCOverAlignResult<64>> CConcurrency_Tests::COverAlignActor::f_Get64()
	{
		co_return {.m_Value0 = 5, .m_Value1 = 15};
	}

	TCFuture<CConcurrency_Tests::TCOverAlignResult<128>> CConcurrency_Tests::COverAlignActor::f_Get128()
	{
		co_return {.m_Value0 = 5, .m_Value1 = 15};
	}

	TCFuture<CConcurrency_Tests::TCOverAlignResult<256>> CConcurrency_Tests::COverAlignActor::f_Get256()
	{
		co_return {.m_Value0 = 5, .m_Value1 = 15};
	}

	TCFuture<CConcurrency_Tests::TCOverAlignResult<512>> CConcurrency_Tests::COverAlignActor::f_Get512()
	{
		co_return {.m_Value0 = 5, .m_Value1 = 15};
	}

#if DMibPPtrBits > 32
	TCFuture<CConcurrency_Tests::TCOverAlignResult<1024>> CConcurrency_Tests::COverAlignActor::f_Get1024()
	{
		co_return {.m_Value0 = 5, .m_Value1 = 15};
	}
#endif

	void CConcurrency_Tests::f_TestAsyncResult()
	{
		DMibTestSuite("Async")
		{
			TCAsyncResult<int> TestValue;
			TestValue.f_SetResult(6);

			DMibTest(DMibExpr(TestValue.f_Get()) == DMibExpr(6));

			auto Exception = DMibImpExceptionInstance(NMib::NException::CException, "Test");
			TCAsyncResult<int> TestException;
			TestException.f_SetException(Exception);

			DMibTest(!DMibExpr(TestException));
			DMibExpectException(TestException.f_Get(), Exception);
		};
	}

	void CConcurrency_Tests::f_DestroyTests()
	{
		DMibTestSuite("Destroy")
		{
			using namespace NMib::NThread;
			using namespace NMib::NConcurrency;
			auto Actor = fg_ConstructActor<CTestActor>();

			NStorage::TCSharedPointer<CEvent> pEvent = fg_Construct();

			fg_Move(Actor).f_Destroy() > fg_ThisConcurrentActor() / [pEvent](TCAsyncResult<void> &&_Result)
				{
					pEvent->f_SetSignaled();
				}
			;

			bool bTimedOut = pEvent->f_WaitTimeout(20.0);
			DMibExpectFalse(bTimedOut);
		};
		DMibTestSuite("Destroy Separate Thread")
		{
			using namespace NMib::NThread;
			using namespace NMib::NConcurrency;
			using namespace NMib::NStorage;

			TCActor<CSeparateThreadActor> Actor(fg_Construct(), "Test Destroy");

			struct CState
			{
				CEvent m_Event1;
				CEvent m_Event2;
			};

			TCSharedPointer<CState> pState = fg_Construct();
			auto Cleanup = g_OnScopeExit / [pState]
				{
					pState->m_Event2.f_WaitTimeout(20.0);
				}
			;

			Actor->f_QueueProcess
				(
					[pState, Cleanup = fg_Move(Cleanup)](CConcurrencyThreadLocal &_ThreadLocal)
					{
						pState->m_Event1.f_SetSignaled();
					}
				)
			;

			bool bTimedOut = pState->m_Event1.f_WaitTimeout(20.0);
			DMibExpectFalse(bTimedOut);
			Actor.f_Clear();
			NSys::fg_Thread_Sleep(1.0);
			pState->m_Event2.f_SetSignaled();
			NSys::fg_Thread_Sleep(1.0);
		};
		DMibTestSuite("Use after free in destruction")
		{
			using namespace NMib::NThread;
			using namespace NMib::NConcurrency;
			using namespace NMib::NStorage;

			umint nDestroyedStart = gs_nDestroyedActors.f_Load();

			TCFutureVector<void> Results;

			umint nDestructions = 10;

			for (umint iDestruction = 0; iDestruction < nDestructions; ++iDestruction)
			{
				TCActor<CTestActorWithDestroy> Actor(fg_Construct());
				g_ConcurrentDispatch / [WeakActor = Actor.f_Weak()]() mutable -> TCFuture<void>
					{
						NSys::fg_Thread_Sleep(0.05f);
						auto ActorLocked = WeakActor.f_Lock();
						if (ActorLocked)
						{
#if DMibConfig_Tests_Enable && !defined(DTests_PerfTests)
							fg_ConcurrencyThreadLocal().m_bForceWakeUp = true;
#endif
							ActorLocked.f_Bind<&CTestActorWithDestroy::f_Test>().f_DiscardResult();
#if DMibConfig_Tests_Enable && !defined(DTests_PerfTests)
							fg_ConcurrencyThreadLocal().m_bForceWakeUp = false;
#endif
						}
						co_return {};
					}
					> Results
				;

#if DMibConfig_Tests_Enable && !defined(DTests_PerfTests)
				fg_ConcurrencyThreadLocal().m_nWaits = 1;
#endif
				Actor.f_Clear();
			}

			fg_AllDoneWrapped(Results).f_CallSync(g_Timeout);

			fp_SyncOnAllThreads();

			CStopwatch Stopwatch{true};
			while (gs_nDestroyedActors.f_Load() - nDestroyedStart < nDestructions)
			{
				if (Stopwatch.f_GetTime() >= g_Timeout)
					break;
				NSys::fg_Thread_Sleep(0.001f);
			}
			umint nDestroyed = gs_nDestroyedActors.f_Load() - nDestroyedStart;

			DMibExpect(nDestroyed, ==, nDestructions);
		};
		DMibTestSuite("Use after free in destruction separate thread actor holder")
		{
			using namespace NMib::NThread;
			using namespace NMib::NConcurrency;
			using namespace NMib::NStorage;

			umint nDestroyedStart = gs_nDestroyedActors.f_Load();

			TCFutureVector<void> Results;

			umint nDestructions = 10;

			for (umint iDestruction = 0; iDestruction < nDestructions; ++iDestruction)
			{
#if DMibConfig_Tests_Enable && !defined(DTests_PerfTests)
				auto &ConcurrencyThreadLocal = fg_ConcurrencyThreadLocal();
				ConcurrencyThreadLocal.m_bForceBusyWait = true;
#endif
				TCActor<CTestActorWithDestroySeparateThread> Actor(fg_Construct(), "Use after free in destruction separate thread actor holder");

				(
					g_Dispatch(Actor) / []
					{
					}
				)
				.f_CallSync(g_Timeout);

#if DMibConfig_Tests_Enable && !defined(DTests_PerfTests)
				ConcurrencyThreadLocal.m_bForceBusyWait = false;
				ConcurrencyThreadLocal.m_bForceWakeUp = true;
				ConcurrencyThreadLocal.m_nWaits = 1;
#endif
				Actor.f_Clear();
#if DMibConfig_Tests_Enable && !defined(DTests_PerfTests)
				ConcurrencyThreadLocal.m_bForceWakeUp = false;
#endif
			}

			fg_AllDoneWrapped(Results).f_CallSync(g_Timeout);

			fp_SyncOnAllThreads();

			CStopwatch Stopwatch{true};
			while (gs_nDestroyedActors.f_Load() - nDestroyedStart < nDestructions)
			{
				if (Stopwatch.f_GetTime() >= g_Timeout)
					break;
				NSys::fg_Thread_Sleep(0.001f);
			}
			umint nDestroyed = gs_nDestroyedActors.f_Load() - nDestroyedStart;

			DMibExpect(nDestroyed, ==, nDestructions);
		};
	}

	void CConcurrency_Tests::f_GeneralTests()
	{
		DMibTestSuite("General")
		{
			EExecutionPriority ExecutionPriority[EPriority_Max]
#ifdef DPlatformFamily_macOS
				= {EExecutionPriority_BelowNormal, EExecutionPriority_Normal, EExecutionPriority_Normal}
#else
				= {EExecutionPriority_Lowest, EExecutionPriority_Normal, EExecutionPriority_Normal}
#endif
			;

			CConcurrencyManager ConcurrencyManager(ExecutionPriority);
			auto Cleanup = g_OnScopeExit / [&]
				{
					ConcurrencyManager.f_BlockOnDestroy();
				}
			;

			using namespace NMib::NThread;
			using namespace NMib::NConcurrency;

			int Object = 0;
			NThread::CMutual Lock;
			struct CLockState
			{
				NMib::NAtomic::TCAtomic<smint> m_TestLockValue;
				NMib::NAtomic::TCAtomic<smint> m_nTestLockThread;
				NMib::NAtomic::TCAtomic<smint> m_nTestLockActor;
			};

			NStorage::TCSharedPointer<CLockState> pLockState = fg_Construct();

			auto pTestLockThread = CThreadObject::fs_StartThread
				(
					[&](CThreadObject *_pThread)
					{
						while (_pThread->f_GetState() != NThread::EThreadState_EventWantQuit)
						{
							{
								DMibLock(Lock);
								++pLockState->m_nTestLockThread;
								for (int iExchange = 0; iExchange < 1024; ++iExchange)
								{
									if (pLockState->m_TestLockValue.f_Exchange(1) != 0)
										DMibPDebugBreak;
									pLockState->m_TestLockValue.f_Exchange(0);
								}
							}
						}
						return 0;
					}
					, "Test lock thread"
				)
			;

			{
				auto LocalActor = fg_DirectCallActor();
				// These cases replace shared subscription slots and require one ordered timer queue.
				auto TimerActor = ConcurrencyManager.f_GetTimerActor();
				auto Actor = fg_ConstructActor<CTestActor>();
				auto LockActor = fg_ConstructActor<TCLockActor<int, NThread::CMutual>>(fg_Construct("MalterlibTestSeparateActorThread"), Object, Lock);

				struct CState
				{
					NThread::CMutual m_TimersLock;
					CActorSubscription m_OneshotAbortableTimer;
					CActorSubscription m_ExactTimer;
					CActorSubscription m_NormalTimer;
					NAtomic::TCAtomic<umint> m_nExpectedHandlers{1};
					NAtomic::TCAtomic<bool> m_bHandledTimer0;
					NAtomic::TCAtomic<bool> m_bHandledTimer1;
					NAtomic::TCAtomic<bool> m_bHandledTimer2;
					NMib::NThread::CEvent m_HandlersFinished;
				};

				NStorage::TCSharedPointer<CState> pState = fg_Construct();
				pState->m_HandlersFinished.f_ResetSignaled();
				TCFutureVector<int> VectorResults;

				for (int iLock = 0; iLock < 128 * 1024; ++iLock)
				{
					++pState->m_nExpectedHandlers;
					LockActor.f_Bind<&TCLockActor<int, NThread::CMutual>::f_Lock>()
						> LocalActor / [pState, pLockState](NMib::NConcurrency::TCAsyncResult<TCLockActor<int, NThread::CMutual>::CLockReference> &&_Result)
						{
							auto &LockResult = *_Result;
							++(*LockResult);

							++pLockState->m_nTestLockActor;

							for (int iExchange = 0; iExchange < 1024; ++iExchange)
							{
								if (pLockState->m_TestLockValue.f_Exchange(1) != 0)
									DMibPDebugBreak;
								pLockState->m_TestLockValue.f_Exchange(0);
							}

							if (--pState->m_nExpectedHandlers == 0)
								pState->m_HandlersFinished.f_SetSignaled();
						}
					;
				}

				++pState->m_nExpectedHandlers;
				TimerActor.f_Bind<&CTimerActor::f_OneshotTimer>
					(
						0.2
						, NTime::CSystem_Time::fs_GetTimerValue()
						, LocalActor
						, [pState]() -> TCFuture<void>
						{
							if (--pState->m_nExpectedHandlers == 0)
								pState->m_HandlersFinished.f_SetSignaled();

							co_return {};
						}
						, true
					)
					.f_DiscardResult()
				;

				{
					++pState->m_nExpectedHandlers;
					TimerActor
						(
							&CTimerActor::f_OneshotTimerAbortable
							, 1000000.0
							, NTime::CSystem_Time::fs_GetTimerValue()
							, LocalActor
							, [pState]() -> TCFuture<void>
							{
								if (--pState->m_nExpectedHandlers == 0)
									pState->m_HandlersFinished.f_SetSignaled();

								co_return {};
							}
						)
						> LocalActor / [pState](NMib::NConcurrency::TCAsyncResult<CActorSubscription> &&_Result)
						{
							DMibLock(pState->m_TimersLock);
							if (pState->m_OneshotAbortableTimer.f_IsEmpty())
								pState->m_OneshotAbortableTimer = fg_Move(*_Result);
							if (--pState->m_nExpectedHandlers == 0)
								pState->m_HandlersFinished.f_SetSignaled();
						}
					;

					pState->m_nExpectedHandlers += 2;
					TimerActor
						(
							&CTimerActor::f_OneshotTimerAbortable
							, 0.1
							, NTime::CSystem_Time::fs_GetTimerValue()
							, LocalActor
							, [pState]() -> TCFuture<void>
							{
								if (!pState->m_bHandledTimer0.f_Exchange(true))
								{
									if (--pState->m_nExpectedHandlers == 0)
										pState->m_HandlersFinished.f_SetSignaled();
								}

								co_return {};
							}
						)
						> LocalActor / [pState](NMib::NConcurrency::TCAsyncResult<CActorSubscription> &&_Result)
						{
							DMibLock(pState->m_TimersLock);
							pState->m_OneshotAbortableTimer = fg_Move(*_Result);
							if (--pState->m_nExpectedHandlers == 0)
								pState->m_HandlersFinished.f_SetSignaled();
						}
					;

					++pState->m_nExpectedHandlers;
					TimerActor
						(
							&CTimerActor::f_RegisterTimer
							, 1000000.0
							, NTime::CSystem_Time::fs_GetTimerValue()
							, LocalActor
							, []() -> TCFuture<void>
							{
								DMibNeverGetHere;

								co_return {};
							}
						)
						> LocalActor / [pState](NMib::NConcurrency::TCAsyncResult<CActorSubscription> &&_Result)
						{
							DMibLock(pState->m_TimersLock);
							if (!pState->m_NormalTimer.f_IsEmpty())
								pState->m_NormalTimer = fg_Move(*_Result);
							if (--pState->m_nExpectedHandlers == 0)
								pState->m_HandlersFinished.f_SetSignaled();
						}
					;

					pState->m_nExpectedHandlers += 2;
					TimerActor
						(
							&CTimerActor::f_RegisterTimer
							, 0.5
							, NTime::CSystem_Time::fs_GetTimerValue()
							, LocalActor
							, [pState]() -> TCFuture<void>
							{
								if (!pState->m_bHandledTimer1.f_Exchange(true))
								{
									if (--pState->m_nExpectedHandlers == 0)
										pState->m_HandlersFinished.f_SetSignaled();
								}

								co_return {};
							}
						)
						> LocalActor / [pState](NMib::NConcurrency::TCAsyncResult<CActorSubscription> &&_Result)
						{
							DMibLock(pState->m_TimersLock);
							pState->m_NormalTimer = fg_Move(*_Result);
							if (--pState->m_nExpectedHandlers == 0)
								pState->m_HandlersFinished.f_SetSignaled();
						}
					;

					pState->m_nExpectedHandlers += 2;
					TimerActor
						(
							&CTimerActor::f_RegisterTimer
							, 0.5
							, NTime::CSystem_Time::fs_GetTimerValue()
							, LocalActor
							, [pState]() -> TCFuture<void>
							{
								if (!pState->m_bHandledTimer2.f_Exchange(true))
								{
									if (--pState->m_nExpectedHandlers == 0)
										pState->m_HandlersFinished.f_SetSignaled();
								}

								co_return {};
							}
						)
						> LocalActor / [pState](NMib::NConcurrency::TCAsyncResult<CActorSubscription> &&_Result)
						{
							DMibLock(pState->m_TimersLock);
							pState->m_ExactTimer = fg_Move(*_Result);
							if (--pState->m_nExpectedHandlers == 0)
								pState->m_HandlersFinished.f_SetSignaled();
						}
					;
				}

				++pState->m_nExpectedHandlers;
				LockActor(&TCLockActor<int, NThread::CMutual>::f_Lock)
					> LocalActor / [pState](NMib::NConcurrency::TCAsyncResult<TCLockActor<int, NThread::CMutual>::CLockReference> &&_Result)
					{
						auto &Lock = *_Result;
						++(*Lock);
						if (--pState->m_nExpectedHandlers == 0)
							pState->m_HandlersFinished.f_SetSignaled();
					}
				;
				++pState->m_nExpectedHandlers;
				Actor(&CTestActor::f_TestValue) > LocalActor / [pState, Actor](NMib::NConcurrency::TCAsyncResult<void> &&_Result)
					{
						DMibCheck(_Result);
						if (--pState->m_nExpectedHandlers == 0)
							pState->m_HandlersFinished.f_SetSignaled();
					}
				;
				++pState->m_nExpectedHandlers;
				Actor(&CTestActor::f_TestPromise) > LocalActor / [pState, Actor](NMib::NConcurrency::TCAsyncResult<void> &&_Result)
					{
						_Result.f_Get();
						if (--pState->m_nExpectedHandlers == 0)
							pState->m_HandlersFinished.f_SetSignaled();
					}
				;
				++pState->m_nExpectedHandlers;
				Actor(&CTestActor::f_TestPromiseRet) > LocalActor / [pState, Actor](NMib::NConcurrency::TCAsyncResult<int> &&_Result)
					{
						DMibCheck(_Result);
						if (--pState->m_nExpectedHandlers == 0)
							pState->m_HandlersFinished.f_SetSignaled();
					}
				;
				++pState->m_nExpectedHandlers;
				Actor(&CTestActor::f_TestValue1, 1) > Actor / [pState, Actor](NMib::NConcurrency::TCAsyncResult<int> &&_Result)
					{
						DMibCheck(_Result);
						if (--pState->m_nExpectedHandlers == 0)
							pState->m_HandlersFinished.f_SetSignaled();
					}
				;
				++pState->m_nExpectedHandlers;
				Actor(&CTestActor::f_TestValue1, 1) + Actor(&CTestActor::f_TestValue2, 1, 2)
					> Actor / [pState, Actor](NMib::NConcurrency::TCAsyncResult<int> &&_Result0, NMib::NConcurrency::TCAsyncResult<int> &&_Result1)
					{
						DMibCheck(_Result0);
						DMibCheck(_Result1);
						if (--pState->m_nExpectedHandlers == 0)
							pState->m_HandlersFinished.f_SetSignaled();
					}
				;
				++pState->m_nExpectedHandlers;
				Actor(&CTestActor::f_TestValue1, 1) + Actor(&CTestActor::f_TestValue2, 1, 2) + Actor(&CTestActor::f_TestValue3, 1, 2, 3)
					> Actor / [pState, Actor]
					(NMib::NConcurrency::TCAsyncResult<int> &&_Result0, NMib::NConcurrency::TCAsyncResult<int> &&_Result1, NMib::NConcurrency::TCAsyncResult<int> &&_Result2)
					{
						DMibCheck(_Result0);
						DMibCheck(_Result1);
						DMibCheck(_Result2);
						if (--pState->m_nExpectedHandlers == 0)
							pState->m_HandlersFinished.f_SetSignaled();
					}
				;
				++pState->m_nExpectedHandlers;
				Actor(&CTestActor::f_TestValue1, 1) + Actor(&CTestActor::f_TestValue2, 1, 2) + Actor(&CTestActor::f_TestValue3, 1, 2, 3) + Actor(&CTestActor::f_TestValue4, 1, 2, 3, 4)
					> Actor / [pState, Actor]
					(
						NMib::NConcurrency::TCAsyncResult<int> &&_Result0
						, NMib::NConcurrency::TCAsyncResult<int> &&_Result1
						, NMib::NConcurrency::TCAsyncResult<int> &&_Result2
						, NMib::NConcurrency::TCAsyncResult<int> &&_Result3
					)
					{
						DMibCheck(_Result0);
						DMibCheck(_Result1);
						DMibCheck(_Result2);
						DMibCheck(_Result3);
						if (--pState->m_nExpectedHandlers == 0)
							pState->m_HandlersFinished.f_SetSignaled();
					}
				;
				++pState->m_nExpectedHandlers;
				Actor(&CTestActor::f_TestValue1, 1)
					+ Actor(&CTestActor::f_TestValue2, 1, 2)
					+ Actor(&CTestActor::f_TestValue3, 1, 2, 3)
					+ Actor(&CTestActor::f_TestValue4, 1, 2, 3, 4)
					+ Actor(&CTestActor::f_TestValue5, 1, 2, 3, 4, 5)
					> Actor / [pState, Actor]
					(
						NMib::NConcurrency::TCAsyncResult<int> &&_Result0
						, NMib::NConcurrency::TCAsyncResult<int> &&_Result1
						, NMib::NConcurrency::TCAsyncResult<int> &&_Result2
						, NMib::NConcurrency::TCAsyncResult<int> &&_Result3
						, NMib::NConcurrency::TCAsyncResult<int> &&_Result4
					)
					{
						DMibCheck(_Result0);
						DMibCheck(_Result1);
						DMibCheck(_Result2);
						DMibCheck(_Result3);
						DMibCheck(_Result4);
						if (--pState->m_nExpectedHandlers == 0)
							pState->m_HandlersFinished.f_SetSignaled();
					}
				;
				++pState->m_nExpectedHandlers;
				Actor(&CTestActor::f_TestValue1, 1)
					+ Actor(&CTestActor::f_TestValue2, 1, 2)
					+ Actor(&CTestActor::f_TestValue3, 1, 2, 3)
					+ Actor(&CTestActor::f_TestValue4, 1, 2, 3, 4)
					+ Actor(&CTestActor::f_TestValue5, 1, 2, 3, 4, 5)
					+ Actor(&CTestActor::f_TestValue6, 1, 2, 3, 4, 5, 6)
					> Actor / [pState, Actor]
					(
						NMib::NConcurrency::TCAsyncResult<int> &&_Result0
						, NMib::NConcurrency::TCAsyncResult<int> &&_Result1
						, NMib::NConcurrency::TCAsyncResult<int> &&_Result2
						, NMib::NConcurrency::TCAsyncResult<int> &&_Result3
						, NMib::NConcurrency::TCAsyncResult<int> &&_Result4
						, NMib::NConcurrency::TCAsyncResult<int> &&_Result5
					)
					{
						DMibCheck(_Result0);
						DMibCheck(_Result1);
						DMibCheck(_Result2);
						DMibCheck(_Result3);
						DMibCheck(_Result4);
						DMibCheck(_Result5);
						if (--pState->m_nExpectedHandlers == 0)
							pState->m_HandlersFinished.f_SetSignaled();
					}
				;
				++pState->m_nExpectedHandlers;
				Actor(&CTestActor::f_TestValue1, 1)
					+ Actor(&CTestActor::f_TestValue2, 1, 2)
					+ Actor(&CTestActor::f_TestValue3, 1, 2, 3)
					+ Actor(&CTestActor::f_TestValue4, 1, 2, 3, 4)
					+ Actor(&CTestActor::f_TestValue5, 1, 2, 3, 4, 5)
					+ Actor(&CTestActor::f_TestValue6, 1, 2, 3, 4, 5, 6)
					+ Actor(&CTestActor::f_TestValue7, 1, 2, 3, 4, 5, 6, 7)
					> Actor / [pState, Actor]
					(
						NMib::NConcurrency::TCAsyncResult<int> &&_Result0
						, NMib::NConcurrency::TCAsyncResult<int> &&_Result1
						, NMib::NConcurrency::TCAsyncResult<int> &&_Result2
						, NMib::NConcurrency::TCAsyncResult<int> &&_Result3
						, NMib::NConcurrency::TCAsyncResult<int> &&_Result4
						, NMib::NConcurrency::TCAsyncResult<int> &&_Result5
						, NMib::NConcurrency::TCAsyncResult<int> &&_Result6
					)
					{
						DMibCheck(_Result0);
						DMibCheck(_Result1);
						DMibCheck(_Result2);
						DMibCheck(_Result3);
						DMibCheck(_Result4);
						DMibCheck(_Result5);
						DMibCheck(_Result6);
						if (--pState->m_nExpectedHandlers == 0)
							pState->m_HandlersFinished.f_SetSignaled();
					}
				;
				++pState->m_nExpectedHandlers;
				Actor(&CTestActor::f_TestValue1, 1)
					+ Actor(&CTestActor::f_TestValue2, 1, 2)
					+ Actor(&CTestActor::f_TestValue3, 1, 2, 3)
					+ Actor(&CTestActor::f_TestValue4, 1, 2, 3, 4)
					+ Actor(&CTestActor::f_TestValue5, 1, 2, 3, 4, 5)
					+ Actor(&CTestActor::f_TestValue6, 1, 2, 3, 4, 5, 6)
					+ Actor(&CTestActor::f_TestValue7, 1, 2, 3, 4, 5, 6, 7)
					+ Actor(&CTestActor::f_TestValue8, 1, 2, 3, 4, 5, 6, 7, 8)
					> Actor / [pState, Actor]
					(
						NMib::NConcurrency::TCAsyncResult<int> &&_Result0
						, NMib::NConcurrency::TCAsyncResult<int> &&_Result1
						, NMib::NConcurrency::TCAsyncResult<int> &&_Result2
						, NMib::NConcurrency::TCAsyncResult<int> &&_Result3
						, NMib::NConcurrency::TCAsyncResult<int> &&_Result4
						, NMib::NConcurrency::TCAsyncResult<int> &&_Result5
						, NMib::NConcurrency::TCAsyncResult<int> &&_Result6
						, NMib::NConcurrency::TCAsyncResult<int> &&_Result7
					)
					{
						DMibCheck(_Result0);
						DMibCheck(_Result1);
						DMibCheck(_Result2);
						DMibCheck(_Result3);
						DMibCheck(_Result4);
						DMibCheck(_Result5);
						DMibCheck(_Result6);
						DMibCheck(_Result7);
						if (--pState->m_nExpectedHandlers == 0)
							pState->m_HandlersFinished.f_SetSignaled();
					}
				;

				++pState->m_nExpectedHandlers;
				Actor(&CTestActor::f_TestValue2, 1, 1) > Actor / [pState, Actor](NMib::NConcurrency::TCAsyncResult<int> &&_Result)
					{
						DMibCheck(_Result);
						if (--pState->m_nExpectedHandlers == 0)
							pState->m_HandlersFinished.f_SetSignaled();
					}
				;
				++pState->m_nExpectedHandlers;
				Actor(&CTestActor::f_TestValue3, 1, 1, 1) > Actor / [pState, Actor](NMib::NConcurrency::TCAsyncResult<int> &&_Result)
					{
						DMibCheck(_Result);
						if (--pState->m_nExpectedHandlers == 0)
							pState->m_HandlersFinished.f_SetSignaled();
					}
				;
				++pState->m_nExpectedHandlers;
				Actor(&CTestActor::f_TestValue4, 1, 1, 1, 1) > Actor / [pState, Actor](NMib::NConcurrency::TCAsyncResult<int> &&_Result)
					{
						DMibCheck(_Result);
						if (--pState->m_nExpectedHandlers == 0)
							pState->m_HandlersFinished.f_SetSignaled();
					}
				;
				++pState->m_nExpectedHandlers;
				Actor(&CTestActor::f_TestValue5, 1, 1, 1, 1, 1) > Actor / [pState, Actor](NMib::NConcurrency::TCAsyncResult<int> &&_Result)
					{
						DMibCheck(_Result);
						if (--pState->m_nExpectedHandlers == 0)
							pState->m_HandlersFinished.f_SetSignaled();
					}
				;
				++pState->m_nExpectedHandlers;
				Actor(&CTestActor::f_TestValue6, 1, 1, 1, 1, 1, 1) > Actor / [pState, Actor](NMib::NConcurrency::TCAsyncResult<int> &&_Result)
					{
						DMibCheck(_Result);
						if (--pState->m_nExpectedHandlers == 0)
							pState->m_HandlersFinished.f_SetSignaled();
					}
				;
				++pState->m_nExpectedHandlers;
				Actor(&CTestActor::f_TestValue7, 1, 1, 1, 1, 1, 1, 1) > Actor / [pState, Actor](NMib::NConcurrency::TCAsyncResult<int> &&_Result)
					{
						DMibCheck(_Result);
						if (--pState->m_nExpectedHandlers == 0)
							pState->m_HandlersFinished.f_SetSignaled();
					}
				;
				++pState->m_nExpectedHandlers;
				Actor(&CTestActor::f_TestValue8, 1, 1, 1, 1, 1, 1, 1, 1) > Actor / [pState, Actor](NMib::NConcurrency::TCAsyncResult<int> &&_Result)
					{
						DMibCheck(_Result);
						if (--pState->m_nExpectedHandlers == 0)
							pState->m_HandlersFinished.f_SetSignaled();
					}
				;

				for (int iCall = 0; iCall < 512; ++iCall)
					Actor(&CTestActor::f_TestValue8, 1, 1, 1, 1, 1, 1, 1, 1) > VectorResults;

				++pState->m_nExpectedHandlers;

				fg_AllDoneWrapped(VectorResults) > Actor / [pState, Actor](NMib::NConcurrency::TCAsyncResult<NMib::NContainer::TCVector<NMib::NConcurrency::TCAsyncResult<int>>> &&_Result)
					{
						[[maybe_unused]] umint Results = 0;
						for (auto iIter = (*_Result).f_GetIterator(); iIter; ++iIter)
							Results += **iIter;
						if (--pState->m_nExpectedHandlers == 0)
							pState->m_HandlersFinished.f_SetSignaled();
					}
				;

				umint nWorkObjects = ((fp64(NSys::fg_Thread_GetVirtualCores()) * fp64(5.0)) / gs_SecondsToWait).f_ToInt();
				try
				{
					NSys::fg_Thread_SetPriority(NSys::fg_Thread_GetCurrent(), EExecutionPriority_High);
				}
				catch (NMib::NException::CException &)
				{
					// Because on linux EExecutionPriority_High requires root.
				}

				for (umint iWorkObject = 0; iWorkObject < nWorkObjects; ++iWorkObject)
				{
					fg_ConcurrentActor()
						(
							&CActor::f_Dispatch
							, []
							{
								int64 CyclesToWait = (NTime::CSystem_Time::fs_CyclesFrequencyFp() * gs_SecondsToWait).f_ToInt();

								int64 StartCycles = NTime::NPlatform::fg_Timer_Cycles();
								while (NTime::NPlatform::fg_Timer_Cycles() - StartCycles < CyclesToWait)
									;
							}
						)
						> fg_ConcurrentActor() / [](TCAsyncResult<void> &&_Result)
						{
						}
					;
				}
				try
				{
					NSys::fg_Thread_SetPriority(NSys::fg_Thread_GetCurrent(), EExecutionPriority_Normal);
				}
				catch (NMib::NException::CException &)
				{
					// Because fg_Thread_SetPriority can throw.
				}

				if (--pState->m_nExpectedHandlers == 0)
					pState->m_HandlersFinished.f_SetSignaled();

				bool bTimedOutWatingForTimerHandlers = pState->m_HandlersFinished.f_WaitTimeout(g_Timeout * 3.0);
				DMibTest(!DMibExpr(bTimedOutWatingForTimerHandlers));

				// The repeating timers keep firing until their subscriptions are destroyed
				NContainer::TCVector<CActorSubscription> TimerSubscriptions;
				{
					DMibLock(pState->m_TimersLock);
					TimerSubscriptions.f_Insert(fg_Move(pState->m_OneshotAbortableTimer));
					TimerSubscriptions.f_Insert(fg_Move(pState->m_ExactTimer));
					TimerSubscriptions.f_Insert(fg_Move(pState->m_NormalTimer));
				}

				for (auto &Subscription : TimerSubscriptions)
				{
					if (Subscription)
						fg_Exchange(Subscription, nullptr)->f_Destroy().f_CallSync(g_Timeout);
				}

				Actor->f_BlockDestroy();
				LockActor->f_BlockDestroy();

				DMibLock(pState->m_TimersLock);
			}

			//DMibTrace("nTestLockThread: {} nTestLockActor: {}\r\n", pLockState->m_nTestLockThread.f_Load(), pLockState->m_nTestLockActor.f_Load());
		};
	}

	void CConcurrency_Tests::f_OverAlignTests()
	{
		DMibTestSuite("OverAlign") -> TCFuture<void>
		{
			TCActor<COverAlignActor> Actor{fg_Construct()};
#if DMibPPtrBits < 64
			DMibExpect((co_await Actor(&COverAlignActor::f_Get4)).m_Value0, ==, 5);
			DMibExpect((co_await Actor(&COverAlignActor::f_Get4)).m_Value1, ==, 15);
#endif
			DMibExpect((co_await Actor(&COverAlignActor::f_Get8)).m_Value0, ==, 5);
			DMibExpect((co_await Actor(&COverAlignActor::f_Get8)).m_Value1, ==, 15);

			DMibExpect((co_await Actor(&COverAlignActor::f_Get16)).m_Value0, ==, 5);
			DMibExpect((co_await Actor(&COverAlignActor::f_Get16)).m_Value1, ==, 15);

			DMibExpect((co_await Actor(&COverAlignActor::f_Get32)).m_Value0, ==, 5);
			DMibExpect((co_await Actor(&COverAlignActor::f_Get32)).m_Value1, ==, 15);

			DMibExpect((co_await Actor(&COverAlignActor::f_Get64)).m_Value0, ==, 5);
			DMibExpect((co_await Actor(&COverAlignActor::f_Get64)).m_Value1, ==, 15);

			DMibExpect((co_await Actor(&COverAlignActor::f_Get128)).m_Value0, ==, 5);
			DMibExpect((co_await Actor(&COverAlignActor::f_Get128)).m_Value1, ==, 15);

			DMibExpect((co_await Actor(&COverAlignActor::f_Get256)).m_Value0, ==, 5);
			DMibExpect((co_await Actor(&COverAlignActor::f_Get256)).m_Value1, ==, 15);

			DMibExpect((co_await Actor(&COverAlignActor::f_Get512)).m_Value0, ==, 5);
			DMibExpect((co_await Actor(&COverAlignActor::f_Get512)).m_Value1, ==, 15);

#if DMibPPtrBits > 32
			DMibExpect((co_await Actor(&COverAlignActor::f_Get1024)).m_Value0, ==, 5);
			DMibExpect((co_await Actor(&COverAlignActor::f_Get1024)).m_Value1, ==, 15);
#endif
			co_return {};
		};
	}

	void CConcurrency_Tests::f_BlockingActorTests()
	{
		DMibTestSuite("SharedRoundRobinBlockingActors") -> TCFuture<void>
		{
			NStorage::TCSharedPointer<CSharedRoundRobinBlockingActors> pBlockingActors = fg_Construct(3);
			NStorage::TCSharedPointer<NAtomic::TCAtomic<umint>> pRunCount = fg_Construct(0);
			TCFutureVector<void> Results;
			for (umint iRun = 0; iRun < 64; ++iRun)
			{
				g_Dispatch(fg_ConcurrentActor()) / [pBlockingActors, pRunCount]() -> TCFuture<void>
					{
						co_await
							(
								g_Dispatch(pBlockingActors->f_Next()) / [pRunCount]
								{
									++*pRunCount;
								}
							)
						;
						co_return {};
					}
					> Results
				;
			}

			co_await fg_AllDone(Results);

			DMibExpect(pRunCount->f_Load(), ==, 64);
			DMibExpect(pBlockingActors->f_GetNumCheckouts(), <=, 3);
			DMibExpect(pBlockingActors->f_GetNumCheckouts(), >=, 1);

			co_return {};
		};
	}

	void CConcurrency_Tests::f_DoTests()
	{
		f_TestAsyncResult();
		f_DestroyTests();
		f_GeneralTests();
		f_OverAlignTests();
		f_BlockingActorTests();
	}

	void CConcurrency_Tests::fp_SyncOnAllThreads()
	{
		TCFutureVector<void> Results;

		umint nThreads = NSys::fg_Thread_GetVirtualCores();
		for (umint iThread = 0; iThread < nThreads; ++iThread)
		{
			fg_ConcurrentDispatch
				(
					[]
					{
					}
				)
				> Results
			;
		}

		fg_AllDoneWrapped(Results).f_CallSync(g_Timeout);
	}

	DMibTestRegister(CConcurrency_Tests, Malterlib::Concurrency);
}
