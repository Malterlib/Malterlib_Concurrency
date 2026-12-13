// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <Mib/Test/Performance>
#include <Mib/Test/Exception>

#include <Mib/Concurrency/ConcurrencyManager>
#include <Mib/Concurrency/ActorFunctor>
#include <Mib/Concurrency/ActorFunctorWeak>
#include <Mib/Concurrency/ActorSubscription>

#if 0
#	include <numeric>
#	include <future>
#endif

//#define DDoCheckMessages
#define DDoGarbageCollection false

#define DDoTest_Message_DispatchVector 1
#define DDoTest_Message_Dispatch 1
#define DDoTest_Message_DispatchThreaded 1
#define DDoTest_Message_ActorDiscard 1
#define DDoTest_Message_ActorDiscardCoro 1
#define DDoTest_Message_ActorDiscardCoroVirtual 1
#define DDoTest_Message_ActorDirect 1
#define DDoTest_Message_ActorToOther 1
#define DDoTest_Message_ActorToOtherCoroutine 0
#define DDoTest_Message_ActorToSame 1
#define DDoTest_Message_ActorToSameCoroutine 1
#define DDoTest_Message_PCActorToDiscard 1
#define DDoTest_Message_PCActorToDiscardCoro 1
#define DDoTest_Message_PCActorToResVector 1
#define DDoTest_Message_PCActorToResVectorDyn 1
#define DDoTest_Message_PCActorToResVectorCoro 1
#define DDoTest_Message_PCActorToVector 1
#define DDoTest_Message_PCActorToResMap 1
#define DDoTest_Message_PCActorToMap 1
#define DDoTest_Message_CActorToResVector 1
#define DDoTest_Message_CActorToResVectorCoro 1
#define DDoTest_Message_BranchedConcurrentActor 1
#define DDoTest_Message_BranchedConcurrentActorCoroutine 1

#define DDoTest_Create_Vector 1
#define DDoTest_Create_LinkedList 1
#define DDoTest_Create_ThreadSafeQueue 1
#define DDoTest_Create_ActorConcurrent 1
#define DDoTest_Create_Actor 1
#define DDoTest_Create_ActorOutside 1

#define DDoSleepOuter
//#define DDoSleepOuter NSys::fg_Thread_Sleep(0.1f)

#define DDoSleep
//#define DDoSleep NSys::fg_Thread_Sleep(0.1f)

namespace
{
	fp64 g_Timeout = 60.0 * NMib::NTest::gc_TimeoutMultiplier;

	using namespace NMib;
	using namespace NMib::NStorage;
	using namespace NMib::NMeta;
	using namespace NMib::NContainer;
	using namespace NMib::NConcurrency;
	using namespace NMib::NThread;
	using namespace NMib::NFunction;
	using namespace NMib::NStr;

	static constexpr umint gc_nRepetitions = 11;
	static constexpr umint gc_YieldMask = 0xff;
	// 0b1						742
	// 0b1111 					270
	// 0b11111					255
	// 0b111111					248
	// 0b1111111				244
	// 0b11111111				242
	// 0b111111111				245
	// 0b1111111111				251
	// 0b11111111111			254
	// 0b111111111111			250
	// 0b1111111111111			260
	// 0b11111111111111			291
	// 0b111111111111111		352
	// 0b1111111111111111		481
	// 0b11111111111111111		536
	// 0b111111111111111111 	511
	// 0b1111111111111111111	487

	struct CConstructorExceptionActor : public CActor
	{
		CConstructorExceptionActor();
	};

	CConstructorExceptionActor::CConstructorExceptionActor()
	{
		DMibError("Test error");
	}

	struct CConstructExceptionActor : public CActor
	{
		void fp_Construct() override;

		TCActor<CConstructExceptionActor> m_SelfReference;
	};

	void CConstructExceptionActor::fp_Construct()
	{
		m_SelfReference = fg_ThisActor(this);
		DMibError("Test error");
	}

	struct CPerformanceTestActor : public CActor
	{
		CPerformanceTestActor(int _Dummy = 0);

		CPerformanceTestActor(CPerformanceTestActor &&_Other);

		TCFuture<void> f_AddIntNoCoro(uint32 _Value);

		virtual TCFuture<void> f_AddInt(uint32 _Value);

		void f_AddIntNoFuture(uint32 _Value);

		uint32 f_AddIntRetNoFuture(uint32 _Value);

		TCFuture<void> f_AddIntCoro(uint32 _Value);

		virtual TCFuture<void> f_AddIntCoroVirtual(uint32 _Value);

		uint32 f_GetResult();

		uint32 f_ExchangeResult();

		static constexpr bool mc_bAllowInternalAccess = true;

	private:
		uint32 mp_Value = 0;
	};

	CPerformanceTestActor::CPerformanceTestActor(int _Dummy)
	{
	}

	CPerformanceTestActor::CPerformanceTestActor(CPerformanceTestActor &&_Other)
		: mp_Value(_Other.mp_Value)
	{
	}

	TCFuture<void> CPerformanceTestActor::f_AddIntNoCoro(uint32 _Value)
	{
		mp_Value += _Value;

		return g_Void;
	}

	TCFuture<void> CPerformanceTestActor::f_AddInt(uint32 _Value)
	{
		TCPromise<void> Promise{CPromiseConstructConsume()};
		mp_Value += _Value;

		Promise.f_SetResult();
		return Promise.f_MoveFutureConsumedResultSet();
	}

	void CPerformanceTestActor::f_AddIntNoFuture(uint32 _Value)
	{
		mp_Value += _Value;
	}

	uint32 CPerformanceTestActor::f_AddIntRetNoFuture(uint32 _Value)
	{
		mp_Value += _Value;
		return mp_Value;
	}

	TCFuture<void> CPerformanceTestActor::f_AddIntCoro(uint32 _Value)
	{
		mp_Value += _Value;

		co_return {};
	}

	TCFuture<void> CPerformanceTestActor::f_AddIntCoroVirtual(uint32 _Value)
	{
		mp_Value += _Value;

		co_return {};
	}

	uint32 CPerformanceTestActor::f_GetResult()
	{
		return mp_Value;
	}

	uint32 CPerformanceTestActor::f_ExchangeResult()
	{
		return fg_Exchange(mp_Value, 0);
	}

	struct CDestructActorSeparateThread : public CActor
	{
		using CActorHolder = CSeparateThreadActorHolder;

		void f_NoFuture();

		TCFuture<void> fp_Destroy();

		virtual TCFuture<void> f_FutureVirtual();

		TCFuture<void> f_Future();
	};

	void CDestructActorSeparateThread::f_NoFuture()
	{
	}

	TCFuture<void> CDestructActorSeparateThread::fp_Destroy()
	{
		fg_CurrentActor();
		co_return {};
	}

	TCFuture<void> CDestructActorSeparateThread::f_FutureVirtual()
	{
		{
			fg_CurrentActor();
		}
		co_return {};
	}

	TCFuture<void> CDestructActorSeparateThread::f_Future()
	{
		{
			fg_CurrentActor();
		}
		co_return {};
	}

	// Bound concurrent threads: sanitizer stacks can exhaust 32-bit address space before prior actors finish destruction.
	template <auto tf_fFunction>
	TCFuture<void> fg_DestructSeparateThreadActors()
	{
		constexpr umint c_nActors = 200;
		constexpr umint c_nBatch = 32;
		for (umint iFirst = 0; iFirst < c_nActors; iFirst += c_nBatch)
		{
			TCFutureVector<void> Results;
			TCFutureVector<void> Destroyed;
			for (umint iActor = iFirst; iActor < fg_Min(iFirst + c_nBatch, c_nActors); ++iActor)
			{
				TCActor<CDestructActorSeparateThread> Actor{fg_Construct(), "TestThread"};

				for (umint iCall = 0; iCall < 200; ++iCall)
					Actor.f_Bind<tf_fFunction>() > Results;

				g_Dispatch(fg_ConcurrentActor()) / [Actor = fg_Move(Actor)]() mutable -> TCFuture<void>
					{
						co_await fg_Move(Actor).f_Destroy();
						co_return {};
					}
					> Destroyed
				;
			}

			co_await fg_AllDone(Results);
			co_await fg_AllDone(Destroyed);
		}

		co_return {};
	}

	struct CDestructActor : public CActor
	{
		void f_NoFuture();

		TCFuture<void> fp_Destroy();

		virtual TCFuture<void> f_FutureVirtual();

		TCFuture<void> f_Future();
	};

	void CDestructActor::f_NoFuture()
	{
		{
			fg_CurrentActor();
		}
	}

	TCFuture<void> CDestructActor::fp_Destroy()
	{
		fg_CurrentActor();
		co_return {};
	}

	TCFuture<void> CDestructActor::f_FutureVirtual()
	{
		{
			fg_CurrentActor();
		}
		co_return {};
	}

	TCFuture<void> CDestructActor::f_Future()
	{
		{
			fg_CurrentActor();
		}
		co_return {};
	}

	struct CPerformanceTestActorEmul : public CPerformanceTestActor
	{
		CPerformanceTestActorEmul();

		CPerformanceTestActorEmul(CPerformanceTestActorEmul &&_Other) = default;

		static int fs_Setup(CPerformanceTestActorEmul *_pThis);

		static constexpr bool mc_bAllowInternalAccess = true;
	};

	CPerformanceTestActorEmul::CPerformanceTestActorEmul()
		: CPerformanceTestActor(fs_Setup(this))
	{
		auto &ThreadLocal = fg_ConcurrencyThreadLocal();
#if DMibEnableSafeCheck > 0
		ThreadLocal.m_pCurrentlyConstructingActor = nullptr;
#endif
#if DMibConfig_Tests_Enable
		ThreadLocal.m_pCurrentlyProcessingActorHolder->f_TestDetach();
#endif
	}

	int CPerformanceTestActorEmul::fs_Setup(CPerformanceTestActorEmul *_pThis)
	{
		auto &ThreadLocal = fg_ConcurrencyThreadLocal();
#if DMibEnableSafeCheck > 0
		ThreadLocal.m_pCurrentlyConstructingActor = _pThis;
#endif
		return 0;
	}

	struct CExceptionActor : public CActor
	{
		virtual TCFuture<uint32> f_GetError();

		virtual TCFuture<uint32> f_GetNoError();

		virtual TCFuture<void> f_GetErrorVoid();

		virtual TCFuture<void> f_GetNoErrorVoid();

		virtual TCFuture<void> f_GetResultWasNotSet();
	};

	TCFuture<uint32> CExceptionActor::f_GetError()
	{
		TCPromise<uint32> Promise{CPromiseConstructConsume()};
		Promise.f_SetException(DMibErrorInstance("Error"));
		return Promise.f_MoveFutureConsumedResultSet();
	}

	TCFuture<uint32> CExceptionActor::f_GetNoError()
	{
		TCPromise<uint32> Promise{CPromiseConstructConsume()};
		Promise.f_SetResult(5);
		return Promise.f_MoveFutureConsumedResultSet();
	}

	TCFuture<void> CExceptionActor::f_GetErrorVoid()
	{
		TCPromise<void> Promise{CPromiseConstructConsume()};
		Promise.f_SetException(DMibErrorInstance("Error"));
		return Promise.f_MoveFutureConsumedResultSet();
	}

	TCFuture<void> CExceptionActor::f_GetNoErrorVoid()
	{
		TCPromise<void> Promise{CPromiseConstructConsume()};
		Promise.f_SetResult();
		return Promise.f_MoveFutureConsumedResultSet();
	}

	TCFuture<void> CExceptionActor::f_GetResultWasNotSet()
	{
		TCPromise<void> Promise{CPromiseConstructConsume()};
		return Promise.f_MoveFutureConsumed();
	}

	struct CBaseActor : public CActor
	{
		virtual uint32 f_GetValue();

		virtual uint32 f_GetSpecificValue(uint32 _Value);

		virtual TCFuture<uint32> f_SharedPointer(TCSharedPointer<CStr> _pValue) = 0;
		virtual TCFuture<uint32> f_UniquePointer(TCUniquePointer<CStr> _pValue) = 0;
	};

	uint32 CBaseActor::f_GetValue()
	{
		return 1;
	}

	uint32 CBaseActor::f_GetSpecificValue(uint32 _Value)
	{
		return 0;
	}

	struct CDerivedActor : public CBaseActor
	{
		virtual uint32 f_GetValue() override;

		virtual uint32 f_GetSpecificValue(uint32 _Value) override;

		virtual TCFuture<void> fp_Destroy() override;

		TCFuture<uint32> f_SharedPointer(TCSharedPointer<CStr> _pValue) override;

		TCFuture<uint32> f_UniquePointer(TCUniquePointer<CStr> _pValue) override;

		umint m_DummyMember0 = 0;
		umint m_DummyMember1 = 1;
	};

	uint32 CDerivedActor::f_GetValue()
	{
		return 2;
	}

	uint32 CDerivedActor::f_GetSpecificValue(uint32 _Value)
	{
		return _Value;
	}

	TCFuture<void> CDerivedActor::fp_Destroy()
	{
		TCPromise<void> Promise{CPromiseConstructConsume()};
		Promise.f_SetResult();
		return Promise.f_MoveFutureConsumedResultSet();
	}

	TCFuture<uint32> CDerivedActor::f_SharedPointer(TCSharedPointer<CStr> _pValue)
	{
		TCPromise<uint32> Promise{CPromiseConstructConsume()};
		Promise.f_SetResult(_pValue->f_ToInt());
		return Promise.f_MoveFutureConsumedResultSet();
	}

	TCFuture<uint32> CDerivedActor::f_UniquePointer(TCUniquePointer<CStr> _pValue)
	{
		TCPromise<uint32> Promise{CPromiseConstructConsume()};
		Promise.f_SetResult(_pValue->f_ToInt());
		return Promise.f_MoveFutureConsumedResultSet();
	}

	struct CCallbackActor : public CActor
	{
		TCFuture<CActorSubscription> f_RegisterCallback(TCActorFunctor<TCFuture<void> (int32 _Value)> _fCallback);

		void f_CallCallback(int32 _Value);

	private:
		TCActorFunctor<TCFuture<void> (int32 _Value)> mp_fCallback;
	};

	TCFuture<CActorSubscription> CCallbackActor::f_RegisterCallback(TCActorFunctor<TCFuture<void> (int32 _Value)> _fCallback)
	{
		mp_fCallback = fg_Move(_fCallback);

		co_return g_ActorSubscription / [this]() -> TCFuture<void>
			{
				co_await fg_Move(mp_fCallback).f_Destroy();
				co_return {};
			}
		;
	}

	void CCallbackActor::f_CallCallback(int32 _Value)
	{
		mp_fCallback.f_CallDiscard(_Value);
	}

	TCFuture<umint> fg_ReturnCoroOne()
	{
		co_return umint(1);
	}

	umint fg_ReturnOne()
	{
		return 1;
	}

	struct CActor_Tests : public NMib::NTest::CTest
	{
		struct CCreateContext
		{
			CTestPerformance &m_PerfTest;
			CTestPerformance &m_PerfTestDestroy;
			umint m_nIterations;
			NMemory::CMemoryManagerCheckout &m_Checkout;
		};

		void f_ConstructionTests();

		void f_DestructTests();

		void f_FunctionalTests();

		static TCUnsafeFuture<uint32> DMibWorkaroundUBSanSectionErrors fs_BranchedConcurrentCoroutine(uint32 _Start, uint32 _End, TCVector<TCActor<CActor>> *_pActors);

		void f_PerformanceTests_Message();

		inline_never void f_PerformanceTests_Create_Vector(CCreateContext const &_CreateContext);

		inline_never void f_PerformanceTests_Create_LinkedList(CCreateContext const &_CreateContext);

		inline_never void f_PerformanceTests_Create_ThreadSafeQueue(CCreateContext const &_CreateContext);

		inline_never void f_PerformanceTests_Create_ActorConcurrent(CCreateContext const &_CreateContext);

		inline_never void f_PerformanceTests_Create_Actor(CCreateContext const &_CreateContext);

		inline_never void f_PerformanceTests_Create_ActorOutside(CCreateContext const &_CreateContext);

		void f_PerformanceTests_Create();

		void f_PerformanceTests();

		void f_PromiseLimits();

		void f_TestPromisePair();

		void f_TestMoveAssignment();

		void f_DoTests();

	private:
		TCFunctionMovable<void ()> fp_GarbageCollectFunctor(bool _bGarbageCollect);

		void fp_BlockOnAllThreads(TCFutureVector<void> &_Results, bool _bGarbageCollect);

		void fp_BlockOnAllThreads(bool _bGarbageCollect);
	};

	void CActor_Tests::f_ConstructionTests()
	{
		DMibTestSuite("Construction")
		{
			auto fConstructActorConstructorException = []
				{
					TCActor<CConstructorExceptionActor> Actor;
					Actor = fg_Construct();
				}
			;

			auto fConstructActorConstructException = []
				{
					TCActor<CConstructExceptionActor> Actor = fg_Construct();
				}
			;

			DMibExpectException(fConstructActorConstructorException(), DMibErrorInstance("Test error"));
			DMibExpectException(fConstructActorConstructException(), DMibErrorInstance("Test error"));
		};
	}

	void CActor_Tests::f_DestructTests()
	{
		DMibTestSuite("Destruct")
		{
			TCActor<CActor> Actor = fg_Construct();

			auto fDoubleDestroy = [&]
				{
					(fg_TempCopy(Actor).f_Destroy() + fg_TempCopy(Actor).f_Destroy()).f_CallSync(g_Timeout / 2);
				}
			;

			DMibExpectException(fDoubleDestroy(), DMibImpExceptionInstance(CExceptionActorAlreadyDestroyed, "Actor destruction already in progress"));
		};
		DMibTestSuite("DestructSuspending") -> TCFuture<void>
		{
			// Test double f_Destroy() with an actor that suspends during fp_Destroy()
			struct CSuspendingDestroyActor : public CActor
			{
			private:
				TCFuture<void> fp_Destroy() override
				{
					co_await fg_Timeout(0.1);
					co_return {};
				}
			};

			TCActor<CSuspendingDestroyActor> Actor1 = fg_Construct<CSuspendingDestroyActor>();
			TCActor<CSuspendingDestroyActor> Actor2 = Actor1; // Copy reference

			// First destroy starts async destruction (will suspend in fp_Destroy)
			auto Future1 = fg_Move(Actor1).f_Destroy();

			// Give it a moment to start
			co_await fg_Timeout(0.01);

			// Second destroy should get "already in progress" exception
			auto Result2 = co_await fg_Move(Actor2).f_Destroy().f_Wrap();
			DMibExpectException(Result2.f_Access(), DMibImpExceptionInstance(CExceptionActorAlreadyDestroyed, "Actor destruction already in progress"));

			// First destroy should complete normally
			co_await fg_Move(Future1);

			co_return {};
		};
		DMibTestSuite("DestructCoalescedFunctor") -> TCFuture<void>
		{
			// Destruction completes once the function is gone from its actor
			TCActor<CActor> Actor = fg_Construct();
			NStorage::TCSharedPointer<int32> pCaptured = fg_Construct(0);
			umint nOwnReferences = pCaptured.f_GetRefCount();
			CActorFunctorWeakCoalesced fFunctor = g_ActorFunctorWeakCoalesced(Actor) / [pCaptured]() -> TCFuture<void>
				{
					co_return {};
				}
			;
			umint nReferencesWhileHeld = pCaptured.f_GetRefCount();
			DMibExpect(nReferencesWhileHeld, ==, nOwnReferences + 1);

			co_await fg_Move(fFunctor).f_Destroy();
			umint nReferencesAfterDestroy = pCaptured.f_GetRefCount();
			DMibExpect(nReferencesAfterDestroy, ==, nOwnReferences);

			co_return {};
		};
		DMibTestSuite("CoalescedFunctor") -> TCFuture<void>
		{
			// Calls made while a delivery is queued resolve at once and are covered by it. The target
			// actor is held busy so that delivery stays queued until it is released; it runs on its
			// own thread so that blocking it does not take a worker from the pool
			TCActor<CSeparateThreadActor> Actor(fg_Construct(), "CoalescedTarget");
			NStorage::TCSharedPointer<NAtomic::TCAtomic<umint>> pDelivered = fg_Construct(umint(0));
			NStorage::TCSharedPointer<NThread::CEvent> pRelease = fg_Construct();
			TCPromise<void> BusyPromise;
			CActorFunctorWeakCoalesced fFunctor = g_ActorFunctorWeakCoalesced(Actor) / [pDelivered]() -> TCFuture<void>
				{
					pDelivered->f_FetchAdd(1);
					co_return {};
				}
			;

			TCFuture<void> Busy = fg_Dispatch
				(
					Actor
					, [BusyPromise, pRelease]
					{
						BusyPromise.f_SetResult();
						pRelease->f_WaitTimeout(g_Timeout);
					}
				)
			;
			co_await BusyPromise.f_Future();

			TCFuture<void> First = fFunctor();
			TCFuture<void> Second = fFunctor();
			TCFuture<void> Third = fFunctor();
			co_await fg_Move(Second); // Covered by the first delivery, so these resolve while the actor is still busy
			co_await fg_Move(Third);
			pRelease->f_SetSignaled();
			co_await fg_Move(Busy);
			co_await fg_Move(First);
			umint nDeliveredAfterBurst = pDelivered->f_Load();
			DMibExpect(nDeliveredAfterBurst, ==, umint(1));

			co_await fFunctor();
			umint nDeliveredAfterReopen = pDelivered->f_Load();
			DMibExpect(nDeliveredAfterReopen, ==, umint(2));

			if (auto Locked = fFunctor.f_Lock())
				co_await (*Locked)();
			umint nDeliveredThroughLock = pDelivered->f_Load();
			DMibExpect(nDeliveredThroughLock, ==, umint(3));

			co_await fg_Move(fFunctor).f_Destroy();

			co_return {};
		};
		DMibTestSuite("CoalescedFunctorOnOwnActor") -> TCFuture<void>
		{
			// On the owning actor a direct call delivers at once, a direct call made while a queued delivery
			// is armed is covered by it, and destruction clears the function in place
			TCActor<CActor> Actor = fg_Construct();
			NStorage::TCSharedPointer<int32> pCaptured = fg_Construct(0);
			umint nOwnReferences = pCaptured.f_GetRefCount();
			NStorage::TCSharedPointer<NAtomic::TCAtomic<umint>> pDelivered = fg_Construct(umint(0));
			NStorage::TCSharedPointer<NAtomic::TCAtomic<umint>> pDeliveredAfterDirect = fg_Construct(umint(0));
			NStorage::TCSharedPointer<NAtomic::TCAtomic<umint>> pDeliveredWhileArmed = fg_Construct(umint(0));
			CActorFunctorWeakCoalesced fFunctor = g_ActorFunctorWeakCoalesced(Actor) / [pDelivered, pCaptured]() -> TCFuture<void>
				{
					pDelivered->f_FetchAdd(1);
					co_return {};
				}
			;

			co_await fg_Dispatch
				(
					Actor
					, [fFunctor = fg_Move(fFunctor), pDelivered, pDeliveredAfterDirect, pDeliveredWhileArmed]() mutable -> TCFuture<void>
					{
						co_await fFunctor.f_CallDirect();
						if (auto Locked = fFunctor.f_Lock())
							co_await Locked->f_CallDirect();
						pDeliveredAfterDirect->f_Store(pDelivered->f_Load());

						TCFuture<void> Queued = fFunctor();
						co_await fFunctor.f_CallDirect();
						pDeliveredWhileArmed->f_Store(pDelivered->f_Load());
						co_await fg_Move(Queued);

						co_await fg_Move(fFunctor).f_Destroy();
						co_return {};
					}
				)
			;
			umint nDeliveredAfterDirect = pDeliveredAfterDirect->f_Load();
			DMibExpect(nDeliveredAfterDirect, ==, umint(2));
			umint nDeliveredWhileArmed = pDeliveredWhileArmed->f_Load();
			DMibExpect(nDeliveredWhileArmed, ==, umint(2));
			umint nDeliveredAfterQueued = pDelivered->f_Load();
			DMibExpect(nDeliveredAfterQueued, ==, umint(3));
			umint nReferencesAfterDestroy = pCaptured.f_GetRefCount();
			DMibExpect(nReferencesAfterDestroy, ==, nOwnReferences);

			co_return {};
		};
		DMibTestSuite("DestructAutoWithNewRef") -> TCFuture<void>
		{
			// Test f_Destroy() called from a new reference created during automatic destruction's fp_Destroy()
			TCPromise<void> DestroyStarted;
			TCPromise<TCActor<CActor>> NewRefPromise;

			struct CCreateRefOnDestroy : public CActor
			{
				CCreateRefOnDestroy(TCPromise<void> const &_DestroyStarted, TCPromise<TCActor<CActor>> const &_NewRefPromise)
					: m_DestroyStarted(_DestroyStarted)
					, m_NewRefPromise(_NewRefPromise)
				{
				}

				TCPromise<void> m_DestroyStarted;
				TCPromise<TCActor<CActor>> m_NewRefPromise;

			private:
				TCFuture<void> fp_Destroy() override
				{
					// Signal that destruction has started
					m_DestroyStarted.f_SetResult();

					// Create new reference and send it out
					m_NewRefPromise.f_SetResult(self);

					// Suspend to allow the new reference to try f_Destroy()
					co_await fg_Timeout(0.2);
					co_return {};
				}
			};

			{
				TCActor<CCreateRefOnDestroy> Actor{fg_Construct(DestroyStarted, NewRefPromise)};
			}
			// Actor goes out of scope, automatic destruction starts via fsp_ScheduleActorDestroy

			// Wait for destruction to start
			co_await DestroyStarted.f_Future();

			// Get the new reference created during fp_Destroy
			TCActor<CActor> NewRef = co_await NewRefPromise.f_Future();

			// Try to destroy using the new reference - should fail
			auto DestroyAttemptResult = co_await fg_Move(NewRef).f_Destroy().f_Wrap();
			DMibExpectException(DestroyAttemptResult.f_Access(), DMibImpExceptionInstance(CExceptionActorAlreadyDestroyed, "Actor destruction already in progress"));

			co_return {};
		};
		DMibTestSuite("DestructRefCount") -> TCFuture<void>
		{
			{
				DMibTestPath("Future");
				bool bCrashed = false;
				TCFutureVector<void> Results;
				for (umint iActor = 0; iActor < 200; ++iActor)
				{
					TCActor<CDestructActor> Actor{fg_Construct()};

					for (umint iCall = 0; iCall < 200; ++iCall)
						Actor.f_Bind<&CDestructActor::f_Future>() > Results;

					g_Dispatch(fg_ConcurrentActor()) / [Actor = fg_Move(Actor)]
						{
						}
						> g_DiscardResult
					;
				}

				DMibExpectFalse(bCrashed);

				co_await fg_AllDone(Results);
			}
			{
				DMibTestPath("FutureVirtual");
				bool bCrashed = false;
				TCFutureVector<void> Results;
				for (umint iActor = 0; iActor < 200; ++iActor)
				{
					TCActor<CDestructActor> Actor{fg_Construct()};

					for (umint iCall = 0; iCall < 200; ++iCall)
						Actor.f_Bind<&CDestructActor::f_FutureVirtual>() > Results;

					g_Dispatch(fg_ConcurrentActor()) / [Actor = fg_Move(Actor)]
						{
						}
						> g_DiscardResult
					;
				}

				DMibExpectFalse(bCrashed);

				co_await fg_AllDone(Results);
			}
			{
				DMibTestPath("NoFuture");
				bool bCrashed = false;
				TCFutureVector<void> Results;
				for (umint iActor = 0; iActor < 200; ++iActor)
				{
					TCActor<CDestructActor> Actor{fg_Construct()};

					for (umint iCall = 0; iCall < 200; ++iCall)
						Actor.f_Bind<&CDestructActor::f_NoFuture>() > Results;

					g_Dispatch(fg_ConcurrentActor()) / [Actor = fg_Move(Actor)]
						{
						}
						> g_DiscardResult
					;
				}

				DMibExpectFalse(bCrashed);

				co_await fg_AllDone(Results);
			}
			{
				DMibTestPath("SeparateThreadFuture");
				co_await fg_DestructSeparateThreadActors<&CDestructActorSeparateThread::f_Future>();
			}
			{
				DMibTestPath("SeparateThreadFutureVirtual");
				co_await fg_DestructSeparateThreadActors<&CDestructActorSeparateThread::f_FutureVirtual>();
			}
			{
				DMibTestPath("SeparateThreadNoFuture");
				co_await fg_DestructSeparateThreadActors<&CDestructActorSeparateThread::f_NoFuture>();
			}

			co_return {};
		};
	}

	void CActor_Tests::f_FunctionalTests()
	{
		DMibTestSuite("Interface")
		{
			{
				DMibTestPath("One param");
				TCActor<CBaseActor> TestActor = fg_ConstructActor<CDerivedActor>();
				TCActor<CActor> ResultActor = fg_ConstructActor<CActor>();

				CEventAutoReset FinishedEvent;

				uint32 Value = 555;

				TestActor(&CBaseActor::f_GetSpecificValue, 2) > ResultActor / [&](TCAsyncResult<uint32> &&_Result0)
					{
						Value = _Result0.f_Get();
						FinishedEvent.f_Signal();
					}
				;
				FinishedEvent.f_Wait();

				DMibExpect(Value, ==, 2);
			}
			{
				DMibTestPath("Two param");
				TCActor<CBaseActor> TestActor = fg_ConstructActor<CDerivedActor>();
				TCActor<CActor> ResultActor = fg_ConstructActor<CActor>();
				CEventAutoReset FinishedEvent;
				uint32 Value = 555;

				TestActor(&CBaseActor::f_GetValue) + TestActor(&CBaseActor::f_GetValue) > ResultActor / [&](TCAsyncResult<uint32> &&_Result0, TCAsyncResult<uint32> &&_Result1)
					{
						Value = _Result0.f_Get() + _Result1.f_Get();
						FinishedEvent.f_Signal();
					}
				;

				FinishedEvent.f_Wait();

				DMibExpect(Value, ==, 4);
			}
			{
				DMibTestPath("Many param");
				TCActor<CBaseActor> TestActor = fg_ConstructActor<CDerivedActor>();
				TCActor<CActor> ResultActor = fg_ConstructActor<CActor>();
				CEventAutoReset FinishedEvent;
				uint32 Value = 555;

				TestActor(&CBaseActor::f_GetValue)
					+ TestActor(&CBaseActor::f_GetValue)
					+ TestActor(&CBaseActor::f_GetValue)
					+ TestActor(&CBaseActor::f_GetValue)
					+ TestActor(&CBaseActor::f_GetSpecificValue, 1)
					+ TestActor(&CBaseActor::f_GetSpecificValue, 2)
					+ TestActor(&CBaseActor::f_GetSpecificValue, 3)
					+ TestActor(&CBaseActor::f_GetSpecificValue, 4)
					> TestActor / [&]
					(
						TCAsyncResult<uint32> &&_Result0
						, TCAsyncResult<uint32> &&_Result1
						, TCAsyncResult<uint32> &&_Result2
						, TCAsyncResult<uint32> &&_Result3
						, TCAsyncResult<uint32> &&_Result4
						, TCAsyncResult<uint32> &&_Result5
						, TCAsyncResult<uint32> &&_Result6
						, TCAsyncResult<uint32> &&_Result7
					)
					{
						Value = _Result0.f_Get() + _Result1.f_Get() + _Result2.f_Get() + _Result3.f_Get() + _Result4.f_Get() + _Result5.f_Get() + _Result6.f_Get() + _Result7.f_Get();
						FinishedEvent.f_Signal();
					}
				;

				FinishedEvent.f_Wait();

				DMibExpect(Value, ==, 8 + 1 + 2 + 3 + 4);
			}
			{
				DMibTestPath("Dispatch");
				TCActor<CBaseActor> TestActor = fg_ConstructActor<CDerivedActor>();
				TCActor<CActor> ResultActor = fg_ConstructActor<CActor>();
				CEventAutoReset FinishedEvent;

				uint32 Value = 555;

				fg_Dispatch
					(
						TestActor
						, []
						{
							return 5;
						}
					)
					> ResultActor / [&](TCAsyncResult<int> &&_Result)
					{
						Value = *_Result;
						FinishedEvent.f_Signal();
					}
				;

				FinishedEvent.f_Wait();

				DMibExpect(Value, ==, 5);
			}
			{
				DMibTestPath("Pointer params");
				TCActor<CBaseActor> TestActor = fg_ConstructActor<CDerivedActor>();

				TCFuture<uint32> SharedPointerFuture = TestActor(&CBaseActor::f_SharedPointer, fg_Construct(CStr("5")));
				uint32 SharedPointerResult = fg_Move(SharedPointerFuture).f_CallSync(g_Timeout);
				DMibExpect(SharedPointerResult, ==, 5);

				TCFuture<uint32> UniquePointerFuture = TestActor(&CBaseActor::f_UniquePointer, fg_Construct(CStr("5")));
				uint32 UniquePointerResult = fg_Move(UniquePointerFuture).f_CallSync(g_Timeout);
				DMibExpect(UniquePointerResult, ==, 5);
			}
			{
				DMibTestPath("Weak actor");
				TCActor<CBaseActor> TestActor = fg_ConstructActor<CDerivedActor>();
				TCWeakActor<CBaseActor> WeakTestActor = TestActor;

				uint32 Value = WeakTestActor(&CBaseActor::f_GetSpecificValue, 2).f_CallSync(g_Timeout);
				DMibExpect(Value, ==, 2);

				fg_Move(TestActor).f_Destroy().f_CallSync();

				DMibExpectExceptionType(WeakTestActor(&CBaseActor::f_GetSpecificValue, 2).f_CallSync(g_Timeout), NException::CException);
			}
			auto fDispatchBoilerplate = [](auto const &_fToDispatch)
				{
					return fg_ConcurrentDispatch(_fToDispatch).f_CallSync();
				}
			;
			{
				DMibTestPath("Forward errors to promise");
				TCActor<CExceptionActor> TestActor = fg_ConstructActor<CExceptionActor>();

				uint32 Value = fDispatchBoilerplate
					(
						[TestActor]() -> TCFuture<uint32>
						{
							TCPromise<uint32> Promise;
							TestActor(&CExceptionActor::f_GetNoError) > Promise / [Promise](uint32 _Result)
								{
									Promise.f_SetResult(_Result);
								}
							;

							co_return co_await Promise.f_MoveFuture();
						}
					)
				;
				DMibExpect(Value, ==, 5);

				auto fCallWithError = [&]
					{
						fDispatchBoilerplate
							(
								[TestActor]() -> TCFuture<uint32>
								{
									TCPromise<uint32> Promise;
									TestActor(&CExceptionActor::f_GetError) > Promise / [Promise](uint32 _Result)
										{
											Promise.f_SetResult(_Result);
										}
									;
									co_return co_await Promise.f_MoveFuture();
								}
							)
						;
					}
				;
				DMibExpectException(fCallWithError(), DMibErrorInstance("Error"));

				auto fCallWithErrorString = [&](auto const &_Error)
					{
						fDispatchBoilerplate
							(
								[TestActor, Error = _Error]() -> TCFuture<uint32>
								{
									TCPromise<uint32> Promise;
									TestActor(&CExceptionActor::f_GetError) > Promise % Error / [Promise](uint32 _Result)
										{
											Promise.f_SetResult(_Result);
										}
									;
									co_return co_await Promise.f_MoveFuture();
								}
							)
						;
					}
				;
				DMibExpectException(fCallWithErrorString("Failed important call"), DMibErrorInstanceWrapped("Failed important call: Error", DMibErrorInstance("Error").f_ExceptionPointer()));
				DMibExpectException
					(
						fCallWithErrorString(NStr::CStr("Failed important call"))
						, DMibErrorInstanceWrapped("Failed important call: Error", DMibErrorInstance("Error").f_ExceptionPointer())
					)
				;
			}
			{
				DMibTestPath("Forward errors to promise void");
				TCActor<CExceptionActor> TestActor = fg_ConstructActor<CExceptionActor>();

				fDispatchBoilerplate
					(
						[TestActor]() -> TCFuture<void>
						{
							TCPromise<void> Promise;
							TestActor(&CExceptionActor::f_GetNoErrorVoid) > Promise / [Promise]()
								{
									Promise.f_SetResult();
								}
							;
							co_await Promise.f_MoveFuture();

							co_return {};
						}
					)
				;

				auto fCallWithError = [&]
					{
						fDispatchBoilerplate
							(
								[TestActor]() -> TCFuture<void>
								{
									TCPromise<void> Promise;
									TestActor(&CExceptionActor::f_GetErrorVoid) > Promise / [Promise]()
										{
											Promise.f_SetResult();
										}
									;
									co_await Promise.f_MoveFuture();

									co_return {};
								}
							)
						;
					}
				;
				DMibExpectException(fCallWithError(), DMibErrorInstance("Error"));

				auto fCallWithErrorString = [&](auto const &_Error)
					{
						fDispatchBoilerplate
							(
								[TestActor, Error = _Error]() -> TCFuture<uint32>
								{
									TCPromise<void> Promise;
									TestActor(&CExceptionActor::f_GetErrorVoid) > Promise % Error / [Promise]()
										{
											Promise.f_SetResult();
										}
									;
									co_await Promise.f_MoveFuture();

									co_return {};
								}
							)
						;
					}
				;
				DMibExpectException(fCallWithErrorString("Failed important call"), DMibErrorInstanceWrapped("Failed important call: Error", DMibErrorInstance("Error").f_ExceptionPointer()));
				DMibExpectException
					(
						fCallWithErrorString(NStr::CStr("Failed important call"))
						, DMibErrorInstanceWrapped("Failed important call: Error", DMibErrorInstance("Error").f_ExceptionPointer())
					)
				;
			}
			{
				DMibTestPath("Forward call pack errors to promise");
				TCActor<CExceptionActor> TestActor = fg_ConstructActor<CExceptionActor>();

				uint32 Value = fDispatchBoilerplate
					(
						[TestActor]() -> TCFuture<uint32>
						{
							TCPromise<uint32> Promise;
							TestActor(&CExceptionActor::f_GetNoError) + TestActor(&CExceptionActor::f_GetNoError) > Promise / [Promise](uint32 _Result0, uint32 _Result1)
								{
									Promise.f_SetResult(_Result0);
								}
							;
							co_return co_await Promise.f_MoveFuture();
						}
					)
				;
				DMibExpect(Value, ==, 5);

				auto fCallWithError = [&]
					{
						fDispatchBoilerplate
							(
								[TestActor]() -> TCFuture<uint32>
								{
									TCPromise<uint32> Promise;
									TestActor(&CExceptionActor::f_GetError) + TestActor(&CExceptionActor::f_GetError) > Promise / [Promise](uint32 _Result0, uint32 _Result1)
										{
											Promise.f_SetResult(_Result0);
										}
									;
									co_return co_await Promise.f_MoveFuture();
								}
							)
						;
					}
				;
				DMibExpectException(fCallWithError(), DMibErrorInstance("Error"));

				auto fCallWithErrorString = [&](auto const &_Error)
					{
						fDispatchBoilerplate
							(
								[TestActor, Error = _Error]() -> TCFuture<uint32>
								{
									TCPromise<uint32> Promise;
									TestActor(&CExceptionActor::f_GetNoError) + TestActor(&CExceptionActor::f_GetError) > Promise % Error / [Promise](uint32 _Result0, uint32 _Result1)
										{
											Promise.f_SetResult(_Result0);
										}
									;
									co_return co_await Promise.f_MoveFuture();
								}
							)
						;
					}
				;
				DMibExpectException(fCallWithErrorString("Failed important call"), DMibErrorInstanceWrapped("Failed important call: Error", DMibErrorInstance("Error").f_ExceptionPointer()));
				DMibExpectException
					(
						fCallWithErrorString(NStr::CStr("Failed important call"))
						, DMibErrorInstanceWrapped("Failed important call: Error", DMibErrorInstance("Error").f_ExceptionPointer())
					)
				;

				auto fCallWithErrorStringBind = [&](auto const &_Error)
					{
						fDispatchBoilerplate
							(
								[TestActor, Error = _Error]() -> TCFuture<uint32>
								{
									TCPromise<uint32> Promise;
									TestActor.f_Bind<&CExceptionActor::f_GetNoError>() + TestActor.f_Bind<&CExceptionActor::f_GetError>()
										> Promise % Error / [Promise](uint32 _Result0, uint32 _Result1)
										{
											Promise.f_SetResult(_Result0);
										}
									;
									co_return co_await Promise.f_MoveFuture();
								}
							)
						;
					}
				;
				DMibExpectException
					(
						fCallWithErrorStringBind("Failed important call")
						, DMibErrorInstanceWrapped("Failed important call: Error", DMibErrorInstance("Error").f_ExceptionPointer())
					)
				;
				DMibExpectException
					(
						fCallWithErrorStringBind(NStr::CStr("Failed important call"))
						, DMibErrorInstanceWrapped("Failed important call: Error", DMibErrorInstance("Error").f_ExceptionPointer())
					)
				;
			}
			{
				DMibTestPath("Forward call pack errors to promise void");
				TCActor<CExceptionActor> TestActor = fg_ConstructActor<CExceptionActor>();

				fDispatchBoilerplate
					(
						[TestActor]() -> TCFuture<uint32>
						{
							TCPromise<void> Promise;
							TestActor(&CExceptionActor::f_GetNoErrorVoid) + TestActor(&CExceptionActor::f_GetNoErrorVoid) > Promise / [Promise]()
								{
									Promise.f_SetResult();
								}
							;
							co_await Promise.f_MoveFuture();

							co_return {};
						}
					)
				;

				auto fCallWithError = [&]
					{
						fDispatchBoilerplate
							(
								[TestActor]() -> TCFuture<uint32>
								{
									TCPromise<void> Promise;
									TestActor(&CExceptionActor::f_GetErrorVoid) + TestActor(&CExceptionActor::f_GetError) > Promise / [Promise](CVoidTag _Void, uint32 _Value)
										{
											Promise.f_SetResult();
										}
									;
									co_await Promise.f_MoveFuture();

									co_return {};
								}
							)
						;
					}
				;
				DMibExpectException(fCallWithError(), DMibErrorInstance("Error"));

				auto fCallWithErrorString = [&](auto const &_Error)
					{
						fDispatchBoilerplate
							(
								[TestActor, Error = _Error]() -> TCFuture<uint32>
								{
									TCPromise<void> Promise;
									TestActor(&CExceptionActor::f_GetNoErrorVoid) + TestActor(&CExceptionActor::f_GetErrorVoid) > Promise % Error / [Promise]()
										{
											Promise.f_SetResult();
										}
									;
									co_await Promise.f_MoveFuture();

									co_return {};
								}
							)
						;
					}
				;
				DMibExpectException(fCallWithErrorString("Failed important call"), DMibErrorInstanceWrapped("Failed important call: Error", DMibErrorInstance("Error").f_ExceptionPointer()));
				DMibExpectException
					(
						fCallWithErrorString(NStr::CStr("Failed important call"))
						, DMibErrorInstanceWrapped("Failed important call: Error", DMibErrorInstance("Error").f_ExceptionPointer())
					)
				;
			}
			{
				DMibTestPath("Forward result to promise");
				TCActor<CExceptionActor> TestActor = fg_ConstructActor<CExceptionActor>();

				uint32 Value = fDispatchBoilerplate
					(
						[TestActor]() -> TCFuture<uint32>
						{
							TCPromise<uint32> Promise;
							TestActor(&CExceptionActor::f_GetNoError) > fg_TempCopy(Promise);
							co_return co_await Promise.f_MoveFuture();
						}
					)
				;
				DMibExpect(Value, ==, 5);

				auto fCallWithError = [&]
					{
						fDispatchBoilerplate
							(
								[TestActor]() -> TCFuture<uint32>
								{
									TCPromise<uint32> Promise;
									TestActor(&CExceptionActor::f_GetError) > fg_TempCopy(Promise);
									co_return co_await Promise.f_MoveFuture();
								}
							)
						;
					}
				;
				DMibExpectException(fCallWithError(), DMibErrorInstance("Error"));

				auto fCallWithErrorString = [&](auto const &_Error)
					{
						fDispatchBoilerplate
							(
								[TestActor, Error = _Error]() -> TCFuture<uint32>
								{
									TCPromise<uint32> Promise;
									TestActor(&CExceptionActor::f_GetError) > Promise % Error;
									co_return co_await Promise.f_MoveFuture();
								}
							)
						;
					}
				;
				DMibExpectException(fCallWithErrorString("Failed important call"), DMibErrorInstanceWrapped("Failed important call: Error", DMibErrorInstance("Error").f_ExceptionPointer()));
				DMibExpectException
					(
						fCallWithErrorString(NStr::CStr("Failed important call"))
						, DMibErrorInstanceWrapped("Failed important call: Error", DMibErrorInstance("Error").f_ExceptionPointer())
					)
				;
			}
			{
				DMibTestPath("Forward result to promise void");
				TCActor<CExceptionActor> TestActor = fg_ConstructActor<CExceptionActor>();

				fDispatchBoilerplate
					(
						[TestActor]() -> TCFuture<uint32>
						{
							TCPromise<void> Promise;
							TestActor(&CExceptionActor::f_GetNoErrorVoid) > fg_TempCopy(Promise);
							co_await Promise.f_MoveFuture();

							co_return {};
						}
					)
				;

				auto fCallWithError = [&]
					{
						fDispatchBoilerplate
							(
								[TestActor]() -> TCFuture<uint32>
								{
									TCPromise<void> Promise;
									TestActor(&CExceptionActor::f_GetErrorVoid) > fg_TempCopy(Promise);
									co_await Promise.f_MoveFuture();

									co_return {};
								}
							)
						;
					}
				;
				DMibExpectException(fCallWithError(), DMibErrorInstance("Error"));

				auto fCallWithErrorString = [&](auto const &_Error)
					{
						fDispatchBoilerplate
							(
								[TestActor, Error = _Error]() -> TCFuture<uint32>
								{
									TCPromise<void> Promise;
									TestActor(&CExceptionActor::f_GetErrorVoid) > Promise % Error;
									co_await Promise.f_MoveFuture();

									co_return {};
								}
							)
						;
					}
				;
				DMibExpectException(fCallWithErrorString("Failed important call"), DMibErrorInstanceWrapped("Failed important call: Error", DMibErrorInstance("Error").f_ExceptionPointer()));
				DMibExpectException
					(
						fCallWithErrorString(NStr::CStr("Failed important call"))
						, DMibErrorInstanceWrapped("Failed important call: Error", DMibErrorInstance("Error").f_ExceptionPointer())
					)
				;
			}
			{
				DMibTestPath("Return actor call to promise");
				TCActor<CExceptionActor> TestActor = fg_ConstructActor<CExceptionActor>();

				uint32 Value = fDispatchBoilerplate
					(
						[TestActor]() -> TCFuture<uint32>
						{
							co_return co_await TestActor(&CExceptionActor::f_GetNoError);
						}
					)
				;
				DMibExpect(Value, ==, 5);

				auto fCallWithError = [&]
					{
						fDispatchBoilerplate
							(
								[TestActor]() -> TCFuture<uint32>
								{
									co_return co_await TestActor(&CExceptionActor::f_GetError);
								}
							)
						;
					}
				;
				DMibExpectException(fCallWithError(), DMibErrorInstance("Error"));
			}
			{
				DMibTestPath("Return actor call to promise void");
				TCActor<CExceptionActor> TestActor = fg_ConstructActor<CExceptionActor>();

				fDispatchBoilerplate
					(
						[TestActor]() -> TCFuture<void>
						{
							co_return co_await TestActor(&CExceptionActor::f_GetNoErrorVoid);
						}
					)
				;

				auto fCallWithError = [&]
					{
						fDispatchBoilerplate
							(
								[TestActor]() -> TCFuture<void>
								{
									co_return co_await TestActor(&CExceptionActor::f_GetErrorVoid);
								}
							)
						;
					}
				;
				DMibExpectException(fCallWithError(), DMibErrorInstance("Error"));
			}
			{
				DMibTestPath("Result was not set");
				TCActor<CExceptionActor> TestActor = fg_ConstructActor<CExceptionActor>();

				DMibExpectException(TestActor(&CExceptionActor::f_GetResultWasNotSet).f_CallSync(), DMibImpExceptionInstance(CExceptionActorResultWasNotSet, "Result was not set"));
			}
		};

		DMibTestSuite("Inheritance")
		{
			TCActor<CBaseActor> TestActor = fg_ConstructActor<CDerivedActor>();
			TCActor<CActor> ResultActor = fg_ConstructActor<CActor>();
			CEventAutoReset FinishedEvent;
			uint32 Value = 555;
			TestActor(&CBaseActor::f_GetValue) > ResultActor / [&](TCAsyncResult<uint32> &&_Result)
				{
					Value = _Result.f_Get();
					FinishedEvent.f_Signal();
				}
			;

			FinishedEvent.f_Wait();

			DMibExpect(Value, ==, 2);
		};

		DMibTestSuite("Callbacks")
		{
			TCActor<CCallbackActor> TestActor = fg_ConstructActor<CCallbackActor>();

			CMutual Lock;
			CActorSubscription CallbackReference;
			struct CState
			{
				CEventAutoReset m_FinishedEvent;
				NAtomic::TCAtomic<uint32> m_CallbackValue;
			};

			NStorage::TCSharedPointer<CState> pState = fg_Construct();
			TestActor
				(
					&CCallbackActor::f_RegisterCallback
					, g_ActorFunctor(fg_ConcurrentActor()) / [pState](int32 _Value) -> TCFuture<void>
					{
						pState->m_CallbackValue = _Value;
						pState->m_FinishedEvent.f_Signal();

						co_return {};
					}
				)
				> fg_ConcurrentActor() / [&](TCAsyncResult<CActorSubscription> &&_Result)
				{
					DMibLock(Lock);
					CallbackReference = fg_Move(*_Result);
					pState->m_FinishedEvent.f_Signal();
				}
			;
			pState->m_FinishedEvent.f_Wait();

			DMibExpect(CallbackReference, !=, nullptr);

			TestActor.f_Bind<&CCallbackActor::f_CallCallback>(32).f_DiscardResult();

			pState->m_FinishedEvent.f_Wait();
			{
				DMibLock(Lock);
			}

			DMibExpect(pState->m_CallbackValue.f_Load(), ==, 32);
		};
	}

	TCUnsafeFuture<uint32> DMibWorkaroundUBSanSectionErrors CActor_Tests::fs_BranchedConcurrentCoroutine(uint32 _Start, uint32 _End, TCVector<TCActor<CActor>> *_pActors)
	{
		if (_End - _Start == 1)
			co_return 1;

		umint nActors = _pActors->f_GetLen();

		auto Mid = _Start + (_End - _Start) / 2;

		auto &LeftActor = (*_pActors)[_Start % nActors];
		auto &RightActor = (*_pActors)[Mid % nActors];

		auto [Result0, Result1] = co_await (LeftActor.f_Bind<fs_BranchedConcurrentCoroutine>(_Start, Mid, _pActors) + RightActor.f_Bind<fs_BranchedConcurrentCoroutine>(Mid, _End, _pActors));

		co_return Result0 + Result1;
	}

	void CActor_Tests::f_PerformanceTests_Message()
	{
		DMibTestSuite(CTestCategory("Message") << CTestGroup("Performance"))
		{
			auto Checkout = fg_GetSys()->f_MemoryManager_Checkout();
#if defined(DMibDebug) || defined(DMibSanitizerEnabled)
			umint nIterations = 1'000;
#elif DMibConfig_RefCountDebugging
			umint nIterations = 10'000;
#elif defined(DConfig_ReleaseDebug)
			umint nIterations = 500'000;
#else
			umint nIterations = 5'000'000;
#endif
			[[maybe_unused]] umint nIterationsFull = nIterations;
			CTestPerformance PerfTest(0.1);

#if DDoTest_Message_DispatchVector
			[&]() inline_never
			{
				DMibTestPath("Dispatch vector");
				fp_BlockOnAllThreads(true);
				CTestPerformanceMeasure DispatchMeasure("Dispatch vector");

				TCActor<CPerformanceTestActor> ActorEmulActor = fg_Construct();
				auto &ActorEmul = ActorEmulActor->f_AccessInternal();
				TCVector<TCFunction<void ()>> ToDispatch;
				ToDispatch.f_SetLen(nIterations);

				for (umint iRepetition = 0; iRepetition < gc_nRepetitions; ++iRepetition)
				{
					DMibTestScopeMeasure(DispatchMeasure, nIterations);
					for (auto &fDispatch : ToDispatch)
					{
						fDispatch = [&]
							{
								(void)ActorEmul.f_AddIntNoCoro(uint32(1));
							}
						;
					}
					for (auto &fDispatch : ToDispatch)
						fDispatch();
					fp_BlockOnAllThreads(false);
				}

				DMibExpect(ActorEmul.f_GetResult(), ==, nIterations*gc_nRepetitions);
				PerfTest.f_AddBaseline(DispatchMeasure);
			}();
#endif
#if DDoTest_Message_Dispatch
			[&]() inline_never
			{
				DMibTestPath("Dispatch");
				fp_BlockOnAllThreads(true);
				CTestPerformanceMeasure DispatchMeasure("Dispatch");
				TCActor<CPerformanceTestActor> ActorEmulActor = fg_Construct();
				auto &ActorEmul = ActorEmulActor->f_AccessInternal();
				TCLinkedList<TCFunction<void ()>> ToDispatch;

				for (umint iRepetition = 0; iRepetition < gc_nRepetitions; ++iRepetition)
				{
					DMibTestScopeMeasure(DispatchMeasure, nIterations);
					for (umint iIteration = 0; iIteration < nIterations; ++iIteration)
					{
						ToDispatch.f_Insert
							(
								[&]
								{
									(void)ActorEmul.f_AddIntNoCoro(uint32(1));
								}
							)
						;
					}
					while (!ToDispatch.f_IsEmpty())
					{
						auto &fFirst = ToDispatch.f_GetFirst();
						fFirst();
						ToDispatch.f_Remove(fFirst);
					}
					fp_BlockOnAllThreads(false);
				}

				DMibExpect(ActorEmul.f_GetResult(), ==, nIterations*gc_nRepetitions);
				PerfTest.f_AddReference(DispatchMeasure);
			}();
#endif
#if DDoTest_Message_DispatchThreaded
			[&]() inline_never
			{
				DMibTestPath("Dispatch threaded");
				fp_BlockOnAllThreads(true);
				CTestPerformanceMeasure DispatchMeasure("Dispatch threaded");
				TCActor<CPerformanceTestActor> ActorEmulActor = fg_Construct();
				auto &ActorEmul = ActorEmulActor->f_AccessInternal();
				TCThreadSafeQueue<TCFunction<void ()>> ToDispatch;

				for (umint iRepetition = 0; iRepetition < gc_nRepetitions; ++iRepetition)
				{
					DMibTestScopeMeasure(DispatchMeasure, nIterations);
					for (umint iIteration = 0; iIteration < nIterations; ++iIteration)
					{
						ToDispatch.f_Push
							(
								[&]
								{
									(void)ActorEmul.f_AddIntNoCoro(uint32(1));
								}
							)
						;
					}
					while (auto Dispatch = ToDispatch.f_Pop())
						(*Dispatch)();
					fp_BlockOnAllThreads(false);
				}

				DMibExpect(ActorEmul.f_GetResult(), ==, nIterations*gc_nRepetitions);
				PerfTest.f_AddReference(DispatchMeasure);
			}();
#endif
#if DDoTest_Message_ActorDiscard
			[&]() inline_never
			{
				DMibTestPath("Actor Discard");
				fp_BlockOnAllThreads(true);
				CTestPerformanceMeasure ActorMeasure("Actor->Discard");
				TCActor<CPerformanceTestActor> PerfTestActor = fg_ConstructActor<CPerformanceTestActor>();
				TCActor<CSeparateThreadActor> LaunchActor{fg_Construct(), "Test"};

				uint32 Result = 0;
				for (umint iRepetition = 0; iRepetition < gc_nRepetitions; ++iRepetition)
				{
					DMibTestScopeMeasure(ActorMeasure, nIterations);
					(
						g_Dispatch(LaunchActor) / [&]() -> TCUnsafeFuture<void>
						{
							for (umint iIteration = 0; iIteration < nIterations; ++iIteration)
							{
								if ((iIteration & gc_YieldMask) == gc_YieldMask)
									co_await g_Yield;

								PerfTestActor.f_Bind<&CPerformanceTestActor::f_AddInt>(uint32(1)).f_DiscardResult();
							}

							co_return {};
						}
					)
					.f_CallSync();

					Result = PerfTestActor.f_Bind<&CPerformanceTestActor::f_GetResult>().f_CallSync();

					fp_BlockOnAllThreads(false);
				}

				DMibExpect(Result, ==, nIterations*gc_nRepetitions);

				(g_Dispatch(LaunchActor) / fp_GarbageCollectFunctor(true)).f_CallSync();

				PerfTest.f_Add(ActorMeasure);
			}();
#endif
#if DDoTest_Message_ActorDiscardCoro
			[&]() inline_never
			{
				DMibTestPath("Actor Discard Coro");
				fp_BlockOnAllThreads(true);
				CTestPerformanceMeasure ActorMeasure("Actor->Discard Coro");
				TCActor<CPerformanceTestActor> PerfTestActor = fg_ConstructActor<CPerformanceTestActor>();

				TCActor<CSeparateThreadActor> LaunchActor{fg_Construct(), "Test"};

				uint32 Result = 0;
				for (umint iRepetition = 0; iRepetition < gc_nRepetitions; ++iRepetition)
				{
					DMibTestScopeMeasure(ActorMeasure, nIterations);
					(
						g_Dispatch(LaunchActor) / [&]() -> TCUnsafeFuture<void>
						{
							for (umint iIteration = 0; iIteration < nIterations; ++iIteration)
							{
								if ((iIteration & gc_YieldMask) == gc_YieldMask)
									co_await g_Yield;

								PerfTestActor.f_Bind<&CPerformanceTestActor::f_AddIntCoro>(uint32(1)).f_DiscardResult();
							}

							co_return {};
						}
					)
					.f_CallSync();

					Result = PerfTestActor.f_Bind<&CPerformanceTestActor::f_GetResult>().f_CallSync();

					fp_BlockOnAllThreads(false);
				}

				DMibExpect(Result, ==, nIterations*gc_nRepetitions);

				(g_Dispatch(LaunchActor) / fp_GarbageCollectFunctor(true)).f_CallSync();

				PerfTest.f_Add(ActorMeasure);
			}();
#endif
#if DDoTest_Message_ActorDiscardCoroVirtual
			[&]() inline_never
			{
				DMibTestPath("Actor Discard Coro Virtual");
				fp_BlockOnAllThreads(true);
				CTestPerformanceMeasure ActorMeasure("Actor->Discard CV");
				TCActor<CPerformanceTestActor> PerfTestActor = fg_ConstructActor<CPerformanceTestActor>();

				TCActor<CSeparateThreadActor> LaunchActor{fg_Construct(), "Test"};

				uint32 Result = 0;
				for (umint iRepetition = 0; iRepetition < gc_nRepetitions; ++iRepetition)
				{
					DMibTestScopeMeasure(ActorMeasure, nIterations);
					(
						g_Dispatch(LaunchActor) / [&]() -> TCUnsafeFuture<void>
						{
							for (umint iIteration = 0; iIteration < nIterations; ++iIteration)
							{
								if ((iIteration & gc_YieldMask) == gc_YieldMask)
									co_await g_Yield;

								PerfTestActor.f_Bind<&CPerformanceTestActor::f_AddIntCoroVirtual>(uint32(1)).f_DiscardResult();
							}

							co_return {};
						}
					)
					.f_CallSync();

					Result = PerfTestActor.f_Bind<&CPerformanceTestActor::f_GetResult>().f_CallSync();

					fp_BlockOnAllThreads(false);
				}

				DMibExpect(Result, ==, nIterations*gc_nRepetitions);

				(g_Dispatch(LaunchActor) / fp_GarbageCollectFunctor(true)).f_CallSync();

				PerfTest.f_Add(ActorMeasure);
			}();
#endif
#if DDoTest_Message_ActorDirect
			DDoSleepOuter;
			[&]() inline_never
			{
				auto Checkout = fg_GetSys()->f_MemoryManager_Checkout();

				DMibTestPath("Actor Direct");
				fp_BlockOnAllThreads(true);
				CTestPerformanceMeasure ActorMeasure("Actor->Direct");
				TCActor<CPerformanceTestActor> PerfTestActor = fg_ConstructActor<CPerformanceTestActor>();
				TCActor<CSeparateThreadActor> LaunchActor{fg_Construct(), "Test"};

				uint32 Result = 0;
				for (umint iRepetition = 0; iRepetition < gc_nRepetitions; ++iRepetition)
				{
					DDoSleep;
					DMibTestScopeMeasure(ActorMeasure, nIterations);
					(
						g_Dispatch(LaunchActor) / [&]() -> TCUnsafeFuture<void>
						{
							for (umint iIteration = 0; iIteration < nIterations; ++iIteration)
							{
								if ((iIteration & gc_YieldMask) == gc_YieldMask)
									co_await g_Yield;

								PerfTestActor.f_Bind<&CPerformanceTestActor::f_AddInt>(uint32(1)) > g_DirectResult / [](TCAsyncResult<void> &&_Result)
									{
									}
								;
							}

							co_return {};
						}
					)
					.f_CallSync();

					Result = PerfTestActor.f_Bind<&CPerformanceTestActor::f_GetResult>().f_CallSync();

					fp_BlockOnAllThreads(false);
				}

				DMibExpect(Result, ==, nIterations*gc_nRepetitions);

				(g_Dispatch(LaunchActor) / fp_GarbageCollectFunctor(true)).f_CallSync();

				PerfTest.f_Add(ActorMeasure);
			}();
			DDoSleepOuter;
			[&]() inline_never
			{
				auto Checkout = fg_GetSys()->f_MemoryManager_Checkout();

				DMibTestPath("Actor Direct NoFuture");
				fp_BlockOnAllThreads(true);
				CTestPerformanceMeasure ActorMeasure("Actor->Direct NoFuture");
				TCActor<CPerformanceTestActor> PerfTestActor = fg_ConstructActor<CPerformanceTestActor>();
				TCActor<CSeparateThreadActor> LaunchActor{fg_Construct(), "Test"};

				uint32 Result = 0;
				for (umint iRepetition = 0; iRepetition < gc_nRepetitions; ++iRepetition)
				{
					DDoSleep;
					DMibTestScopeMeasure(ActorMeasure, nIterations);
					(
						g_Dispatch(LaunchActor) / [&]() -> TCUnsafeFuture<void>
						{
							for (umint iIteration = 0; iIteration < nIterations; ++iIteration)
							{
								if ((iIteration & gc_YieldMask) == gc_YieldMask)
									co_await g_Yield;

								PerfTestActor.f_Bind<&CPerformanceTestActor::f_AddIntNoFuture>(uint32(1)) > g_DirectResult / [](TCAsyncResult<void> &&_Result)
									{
									}
								;
							}

							co_return {};
						}
					)
					.f_CallSync();

					Result = PerfTestActor.f_Bind<&CPerformanceTestActor::f_GetResult>().f_CallSync();

					fp_BlockOnAllThreads(false);
				}

				DMibExpect(Result, ==, nIterations*gc_nRepetitions);

				(g_Dispatch(LaunchActor) / fp_GarbageCollectFunctor(true)).f_CallSync();

				PerfTest.f_Add(ActorMeasure);
			}();
			DDoSleepOuter;
			[&]() inline_never
			{
				auto Checkout = fg_GetSys()->f_MemoryManager_Checkout();

				DMibTestPath("Actor Direct Coro");
				fp_BlockOnAllThreads(true);
				CTestPerformanceMeasure ActorMeasure("Actor->Direct Coro");
				TCActor<CPerformanceTestActor> PerfTestActor = fg_ConstructActor<CPerformanceTestActor>();
				TCActor<CSeparateThreadActor> LaunchActor{fg_Construct(), "Test"};

				uint32 Result = 0;
				for (umint iRepetition = 0; iRepetition < gc_nRepetitions; ++iRepetition)
				{
					DDoSleep;
					DMibTestScopeMeasure(ActorMeasure, nIterations);
					(
						g_Dispatch(LaunchActor) / [&]() -> TCUnsafeFuture<void>
						{
							for (umint iIteration = 0; iIteration < nIterations; ++iIteration)
							{
								if ((iIteration & gc_YieldMask) == gc_YieldMask)
									co_await g_Yield;

								PerfTestActor.f_Bind<&CPerformanceTestActor::f_AddIntCoro>(uint32(1)) > g_DirectResult / [](TCAsyncResult<void> &&_Result)
									{
									}
								;
							}

							co_return {};
						}
					)
					.f_CallSync();

					Result = PerfTestActor.f_Bind<&CPerformanceTestActor::f_GetResult>().f_CallSync();

					fp_BlockOnAllThreads(false);
				}

				DMibExpect(Result, ==, nIterations*gc_nRepetitions);

				(g_Dispatch(LaunchActor) / fp_GarbageCollectFunctor(true)).f_CallSync();

				PerfTest.f_Add(ActorMeasure);
			}();
			DDoSleepOuter;
#endif
#if DDoTest_Message_ActorToOther
			[&]() inline_never
			{
				DMibTestPath("Actor->Other");
				fp_BlockOnAllThreads(true);
				umint nIterations = nIterationsFull;

				CTestPerformanceMeasure ActorMeasure("Actor->Other");
				TCActor<CPerformanceTestActor> PerfTestActor = fg_ConstructActor<CPerformanceTestActor>();
				TCActor<CActor> LaunchActor{fg_Construct()};

				uint32 Result = 0;
				auto ReplyActor = fg_ConstructActor<CActor>();
				for (umint iRepetition = 0; iRepetition < gc_nRepetitions; ++iRepetition)
				{
					DMibTestScopeMeasureThreads(ActorMeasure, nIterations, 2);
					(
						g_Dispatch(LaunchActor) / [&]() -> TCUnsafeFuture<void>
						{
							for (umint iIteration = 0; iIteration < nIterations; ++iIteration)
							{
								if ((iIteration & gc_YieldMask) == gc_YieldMask)
									co_await g_Yield;

								PerfTestActor.f_Bind<&CPerformanceTestActor::f_AddInt>(uint32(1)) > ReplyActor / [](TCAsyncResult<void> &&_Result)
									{
									}
								;
							}

							co_return {};
						}
					)
					.f_CallSync();

					Result = PerfTestActor.f_Bind<&CPerformanceTestActor::f_GetResult>().f_CallSync();
					fp_BlockOnAllThreads(false);
				}

				DMibExpect(Result, ==, nIterations*gc_nRepetitions);

				PerfTest.f_Add(ActorMeasure);
			}();
#endif
#if DDoTest_Message_ActorToOtherCoroutine
			[&]() inline_never
			{
				DMibTestPath("Actor->Other Coro");
				fp_BlockOnAllThreads(true);
				umint nIterations = nIterationsFull;
				TCActor<CActor> LaunchActor{fg_Construct()};

				CTestPerformanceMeasure ActorMeasure("Actor->Other Coro");
				TCActor<CPerformanceTestActor> PerfTestActor = fg_ConstructActor<CPerformanceTestActor>();

				uint32 Result = 0;
				for (umint i = 0; i < gc_nRepetitions; ++i)
				{
					DMibTestScopeMeasureThreads(ActorMeasure, nIterations, 2);
					(
						g_Dispatch(LaunchActor) / [&]() -> TCFuture<void>
						{
							for (umint i = 0; i < nIterations; ++i)
							{
								if ((i & gc_YieldMask) == gc_YieldMask)
									co_await g_Yield;

								co_await PerfTestActor.f_Bind<&CPerformanceTestActor::f_AddInt>(uint32(1));
							}

							co_return {};
						}
					)
					.f_CallSync();

					Result = PerfTestActor.f_Bind<&CPerformanceTestActor::f_GetResult>().f_CallSync();
					fp_BlockOnAllThreads(false);
				}

				DMibExpect(Result, ==, nIterations*gc_nRepetitions);

				PerfTest.f_Add(ActorMeasure);
			}();
#endif
#if DDoTest_Message_ActorToSame
			[&]() inline_never
			{
				DMibTestPath("Actor->Same");
				fp_BlockOnAllThreads(true);
				umint nIterations = nIterationsFull;

				CTestPerformanceMeasure ActorMeasure("Actor->Same");
				TCActor<CPerformanceTestActor> PerfTestActor = fg_ConstructActor<CPerformanceTestActor>();

				uint32 Result = 0;
				for (umint iRepetition = 0; iRepetition < gc_nRepetitions; ++iRepetition)
				{
					DMibTestScopeMeasure(ActorMeasure, nIterations);
					(
						g_Dispatch(PerfTestActor) / [&]() -> TCUnsafeFuture<void>
						{
							for (umint iIteration = 0; iIteration < nIterations; ++iIteration)
							{
								if ((iIteration & gc_YieldMask) == gc_YieldMask)
									co_await g_Yield;

								PerfTestActor.f_Bind<&CPerformanceTestActor::f_AddInt>(uint32(1)) > PerfTestActor / [](TCAsyncResult<void> &&_Result)
									{
									}
								;
							}

							co_return {};
						}
					)
					.f_CallSync();

					Result = PerfTestActor.f_Bind<&CPerformanceTestActor::f_GetResult>().f_CallSync();
					fp_BlockOnAllThreads(false);
				}

				DMibExpect(Result, ==, nIterations*gc_nRepetitions);

				PerfTest.f_Add(ActorMeasure);
			}();
#endif
#if DDoTest_Message_ActorToSameCoroutine
			[&]() inline_never
			{
				DMibTestPath("Actor->Same Coro");
				fp_BlockOnAllThreads(true);
				umint nIterations = nIterationsFull;

				CTestPerformanceMeasure ActorMeasure("Actor->Same Coro");
				TCActor<CPerformanceTestActor> PerfTestActor = fg_ConstructActor<CPerformanceTestActor>();

				uint32 Result = 0;
				for (umint iRepetition = 0; iRepetition < gc_nRepetitions; ++iRepetition)
				{
					DMibTestScopeMeasure(ActorMeasure, nIterations);
					(
						g_Dispatch(PerfTestActor) / [&]() -> TCUnsafeFuture<void>
						{
							for (umint iIteration = 0; iIteration < nIterations; ++iIteration)
							{
								if ((iIteration & gc_YieldMask) == gc_YieldMask)
									co_await g_Yield;

								co_await PerfTestActor.f_Bind<&CPerformanceTestActor::f_AddIntCoro>(uint32(1));
							}
							co_return {};
						}
					)
					.f_CallSync();

					Result = PerfTestActor.f_Bind<&CPerformanceTestActor::f_GetResult>().f_CallSync();
					fp_BlockOnAllThreads(false);
				}

				DMibExpect(Result, ==, nIterations*gc_nRepetitions);

				PerfTest.f_Add(ActorMeasure);
			}();
#endif
#if DDoTest_Message_PCActorToDiscard
			[&]() inline_never
			{
				DMibTestPath("PC Actor->Discard");
				fp_BlockOnAllThreads(true);

				CTestPerformanceMeasure ActorMeasure("PC Actor->Discard");

				uint32 Result = 0;
				umint nSplits = NSys::fg_Thread_GetVirtualCores();
				umint nIterations = nIterationsFull;
				umint nIterationsPerSplit = nIterations / nSplits;
				nIterations = nIterationsPerSplit * nSplits;
				TCVector<TCActor<CPerformanceTestActor>> PerfTestActors;
				PerfTestActors.f_SetLen(nSplits);
				for (umint iSplit = 0; iSplit < nSplits; ++iSplit)
					PerfTestActors[iSplit] = fg_ConstructActor<CPerformanceTestActor>();

				for (umint iRepetition = 0; iRepetition < gc_nRepetitions; ++iRepetition)
				{
					DMibTestScopeMeasureThreads(ActorMeasure, nIterations, NSys::fg_Thread_GetPhysicalCores());
					TCFutureVector<void> Results;
					Results.f_SetLen(nSplits);
					for (umint iSplit = 0; iSplit < nSplits; ++iSplit)
					{
						fg_ConcurrentDispatch
							(
								[nIterationsPerSplit, Actor = PerfTestActors[iSplit]]() -> TCFuture<void>
								{
									for (umint iIteration = 0; iIteration < nIterationsPerSplit; ++iIteration)
									{
										if ((iIteration & gc_YieldMask) == gc_YieldMask)
											co_await g_Yield;

										Actor.f_Bind<&CPerformanceTestActor::f_AddIntNoFuture>(uint32(1)).f_DiscardResult();
									}

									co_return {};
								}
							)
							> Results
						;
					}
					fg_AllDoneWrapped(Results).f_CallSync();
					Result = PerfTestActors[0].f_Bind<&CPerformanceTestActor::f_GetResult>().f_CallSync();
					for (umint iSplit = 1; iSplit < nSplits; ++iSplit)
						Result += PerfTestActors[iSplit].f_Bind<&CPerformanceTestActor::f_GetResult>().f_CallSync();
					fp_BlockOnAllThreads(false);
				}

				DMibExpect(Result, ==, nIterations*gc_nRepetitions);

				PerfTest.f_Add(ActorMeasure);
			}();
#endif
#if DDoTest_Message_PCActorToDiscardCoro
			[&]() inline_never
			{
				DMibTestPath("PC Actor->DiscardCo");
				fp_BlockOnAllThreads(true);

				CTestPerformanceMeasure ActorMeasure("PC Actor->DiscardCo");

				uint32 Result = 0;
				umint nSplits = NSys::fg_Thread_GetVirtualCores();
				umint nIterations = nIterationsFull;
				umint nIterationsPerSplit = nIterations / nSplits;
				nIterations = nIterationsPerSplit * nSplits;
				TCVector<TCActor<CPerformanceTestActor>> PerfTestActors;
				PerfTestActors.f_SetLen(nSplits);
				for (umint iSplit = 0; iSplit < nSplits; ++iSplit)
					PerfTestActors[iSplit] = fg_ConstructActor<CPerformanceTestActor>();

				for (umint iRepetition = 0; iRepetition < gc_nRepetitions; ++iRepetition)
				{
					DMibTestScopeMeasureThreads(ActorMeasure, nIterations, NSys::fg_Thread_GetPhysicalCores());
					TCFutureVector<void> Results;
					Results.f_SetLen(nSplits);
					for (umint iSplit = 0; iSplit < nSplits; ++iSplit)
					{
						fg_ConcurrentDispatch
							(
								[nIterationsPerSplit, Actor = PerfTestActors[iSplit]]() -> TCFuture<void>
								{
									for (umint iIteration = 0; iIteration < nIterationsPerSplit; ++iIteration)
									{
										if ((iIteration & gc_YieldMask) == gc_YieldMask)
											co_await g_Yield;

										Actor.f_Bind<&CPerformanceTestActor::f_AddIntCoro>(uint32(1)).f_DiscardResult();
									}

									co_return {};
								}
							)
							> Results
						;
					}
					fg_AllDoneWrapped(Results).f_CallSync();
					Result = PerfTestActors[0].f_Bind<&CPerformanceTestActor::f_GetResult>().f_CallSync();
					for (umint iSplit = 1; iSplit < nSplits; ++iSplit)
						Result += PerfTestActors[iSplit].f_Bind<&CPerformanceTestActor::f_GetResult>().f_CallSync();
					fp_BlockOnAllThreads(false);
				}

				DMibExpect(Result, ==, nIterations*gc_nRepetitions);

				PerfTest.f_Add(ActorMeasure);
			}();
#endif
#if DDoTest_Message_PCActorToResMap
			[&]() inline_never
			{
				DMibTestPath("PC Actor->ResMap");
				fp_BlockOnAllThreads(true);

				CTestPerformanceMeasure ActorMeasure("PC Actor->ResMap");

				uint32 Result = 0;
				umint nSplits = NSys::fg_Thread_GetVirtualCores();
				umint nIterations = nIterationsFull;
				umint nIterationsPerSplit = nIterations / nSplits;
				nIterations = nIterationsPerSplit * nSplits;
				TCVector<TCActor<CPerformanceTestActor>> PerfTestActors;
				PerfTestActors.f_SetLen(nSplits);
				for (umint iSplit = 0; iSplit < nSplits; ++iSplit)
					PerfTestActors[iSplit] = fg_ConstructActor<CPerformanceTestActor>();

				for (umint iRepetition = 0; iRepetition < gc_nRepetitions; ++iRepetition)
				{
					TCFutureVector<uint32> Dispatches;
					Dispatches.f_SetLen(nSplits);

					DMibTestScopeMeasureThreads(ActorMeasure, nIterations, NSys::fg_Thread_GetPhysicalCores());
					for (umint iSplit = 0; iSplit < nSplits; ++iSplit)
					{
						fg_ConcurrentDispatch
							(
								[nIterationsPerSplit, Actor = PerfTestActors[iSplit]]() -> TCFuture<uint32>
								{
									TCFutureMap<uint32, void> ResultMap;

									for (umint iIteration = 0; iIteration < nIterationsPerSplit; ++iIteration)
									{
										if ((iIteration & gc_YieldMask) == gc_YieldMask)
											co_await g_Yield;

										Actor.f_Bind<&CPerformanceTestActor::f_AddIntNoFuture>(uint32(1)) > ResultMap[iIteration];
									}

									co_await fg_AllDoneWrapped(ResultMap);

									co_return co_await Actor.f_Bind<&CPerformanceTestActor::f_ExchangeResult>();
								}
							)
							> Dispatches
						;
					}
					auto DispatchResults = fg_AllDoneWrapped(Dispatches).f_CallSync();
					for (auto &DispatchResult : DispatchResults)
						Result += *DispatchResult;
					fp_BlockOnAllThreads(false);
				}

				DMibExpect(Result, ==, nIterations*gc_nRepetitions);

				PerfTest.f_Add(ActorMeasure);
			}();
#endif
#if DDoTest_Message_PCActorToMap
			[&]() inline_never
			{
				DMibTestPath("PC Actor->Map");
				fp_BlockOnAllThreads(true);

				CTestPerformanceMeasure ActorMeasure("PC Actor->Map");

				uint32 Result = 0;
				umint nSplits = NSys::fg_Thread_GetVirtualCores();
				umint nIterations = nIterationsFull;
				umint nIterationsPerSplit = nIterations / nSplits;
				nIterations = nIterationsPerSplit * nSplits;
				TCVector<TCActor<CPerformanceTestActor>> PerfTestActors;
				PerfTestActors.f_SetLen(nSplits);
				for (umint iSplit = 0; iSplit < nSplits; ++iSplit)
					PerfTestActors[iSplit] = fg_ConstructActor<CPerformanceTestActor>();

				for (umint iRepetition = 0; iRepetition < gc_nRepetitions; ++iRepetition)
				{
					TCFutureVector<uint32> Dispatches;
					Dispatches.f_SetLen(nSplits);

					DMibTestScopeMeasureThreads(ActorMeasure, nIterations, NSys::fg_Thread_GetPhysicalCores());
					for (umint iSplit = 0; iSplit < nSplits; ++iSplit)
					{
						fg_ConcurrentDispatch
							(
								[nIterationsPerSplit, Actor = PerfTestActors[iSplit]]() -> TCFuture<uint32>
								{
									TCMapOfFutures<uint32, void> ResultMap;

									for (umint iIteration = 0; iIteration < nIterationsPerSplit; ++iIteration)
									{
										if ((iIteration & gc_YieldMask) == gc_YieldMask)
											co_await g_Yield;

										Actor.f_Bind<&CPerformanceTestActor::f_AddIntNoFuture>(uint32(1)) > ResultMap(iIteration);
									}

									co_await fg_AllDoneWrapped(ResultMap);

									co_return co_await Actor.f_Bind<&CPerformanceTestActor::f_ExchangeResult>();
								}
							)
							> Dispatches
						;
					}
					auto DispatchResults = fg_AllDoneWrapped(Dispatches).f_CallSync();
					for (auto &DispatchResult : DispatchResults)
						Result += *DispatchResult;
					fp_BlockOnAllThreads(false);
				}

				DMibExpect(Result, ==, nIterations*gc_nRepetitions);

				PerfTest.f_Add(ActorMeasure);
			}();
#endif
#if DDoTest_Message_PCActorToVector
			[&]() inline_never
			{
				DMibTestPath("PC Actor->Vector");
				fp_BlockOnAllThreads(true);

				CTestPerformanceMeasure ActorMeasure("PC Actor->Vector");

				uint32 Result = 0;
				umint nSplits = NSys::fg_Thread_GetVirtualCores();
				umint nIterations = nIterationsFull;
				umint nIterationsPerSplit = nIterations / nSplits;
				nIterations = nIterationsPerSplit * nSplits;
				TCVector<TCActor<CPerformanceTestActor>> PerfTestActors;
				PerfTestActors.f_SetLen(nSplits);
				for (umint iSplit = 0; iSplit < nSplits; ++iSplit)
					PerfTestActors[iSplit] = fg_ConstructActor<CPerformanceTestActor>();

				for (umint iRepetition = 0; iRepetition < gc_nRepetitions; ++iRepetition)
				{
					TCVectorOfFutures<uint32> Dispatches;
					Dispatches.f_Reserve(nSplits);

					DMibTestScopeMeasureThreads(ActorMeasure, nIterations, NSys::fg_Thread_GetPhysicalCores());
					for (umint iSplit = 0; iSplit < nSplits; ++iSplit)
					{
						fg_ConcurrentDispatch
							(
								[nIterationsPerSplit, Actor = PerfTestActors[iSplit]]() -> TCFuture<uint32>
								{
									TCVectorOfFutures<void> ResultVector;
									ResultVector.f_Reserve(nIterationsPerSplit);

									for (umint iIteration = 0; iIteration < nIterationsPerSplit; ++iIteration)
									{
										if ((iIteration & gc_YieldMask) == gc_YieldMask)
											co_await g_Yield;

										Actor.f_Bind<&CPerformanceTestActor::f_AddIntNoFuture>(uint32(1)) > ResultVector;
									}

									co_await fg_AllDoneWrapped(ResultVector);

									co_return co_await Actor.f_Bind<&CPerformanceTestActor::f_ExchangeResult>();
								}
							)
							> Dispatches
						;
					}
					auto DispatchResults = fg_AllDoneWrapped(Dispatches).f_CallSync();
					for (auto &DispatchResult : DispatchResults)
						Result += *DispatchResult;
					fp_BlockOnAllThreads(false);
				}

				DMibExpect(Result, ==, nIterations*gc_nRepetitions);

				PerfTest.f_Add(ActorMeasure);
			}();
#endif
#if DDoTest_Message_PCActorToResVector
			[&]() inline_never
			{
				DMibTestPath("PC Actor->ResVector");
				fp_BlockOnAllThreads(true);

				CTestPerformanceMeasure ActorMeasure("PC Actor->ResVector");

				uint32 Result = 0;
				umint nSplits = NSys::fg_Thread_GetVirtualCores();
				umint nIterations = nIterationsFull;
				umint nIterationsPerSplit = nIterations / nSplits;
				nIterations = nIterationsPerSplit * nSplits;
				TCVector<TCActor<CPerformanceTestActor>> PerfTestActors;
				PerfTestActors.f_SetLen(nSplits);
				for (umint iSplit = 0; iSplit < nSplits; ++iSplit)
					PerfTestActors[iSplit] = fg_ConstructActor<CPerformanceTestActor>();

				for (umint iRepetition = 0; iRepetition < gc_nRepetitions; ++iRepetition)
				{
					TCFutureVector<uint32> Dispatches;
					Dispatches.f_SetLen(nSplits);

					DMibTestScopeMeasureThreads(ActorMeasure, nIterations, NSys::fg_Thread_GetPhysicalCores());
					for (umint iSplit = 0; iSplit < nSplits; ++iSplit)
					{
						fg_ConcurrentDispatch
							(
								[nIterationsPerSplit, Actor = PerfTestActors[iSplit]]() -> TCFuture<uint32>
								{
									TCFutureVector<void> ResultVector;
									ResultVector.f_SetLen(nIterationsPerSplit);

									for (umint iIteration = 0; iIteration < nIterationsPerSplit; ++iIteration)
									{
										if ((iIteration & gc_YieldMask) == gc_YieldMask)
											co_await g_Yield;

										Actor.f_Bind<&CPerformanceTestActor::f_AddIntNoFuture>(uint32(1)) > ResultVector;
									}

									co_await fg_AllDoneWrapped(ResultVector);

									co_return co_await Actor.f_Bind<&CPerformanceTestActor::f_ExchangeResult>();
								}
							)
							> Dispatches
						;
					}
					auto DispatchResults = fg_AllDoneWrapped(Dispatches).f_CallSync();
					for (auto &DispatchResult : DispatchResults)
						Result += *DispatchResult;
					fp_BlockOnAllThreads(false);
				}

				DMibExpect(Result, ==, nIterations*gc_nRepetitions);

				PerfTest.f_Add(ActorMeasure);
			}();
#endif
#if DDoTest_Message_PCActorToResVectorDyn
			[&]() inline_never
			{
				DMibTestPath("PC Actor->ResVecD");
				fp_BlockOnAllThreads(true);

				CTestPerformanceMeasure ActorMeasure("PC Actor->ResVecD");

				uint32 Result = 0;
				umint nSplits = NSys::fg_Thread_GetVirtualCores();
				umint nIterations = nIterationsFull;
				umint nIterationsPerSplit = nIterations / nSplits;
				nIterations = nIterationsPerSplit * nSplits;
				TCVector<TCActor<CPerformanceTestActor>> PerfTestActors;
				PerfTestActors.f_SetLen(nSplits);
				for (umint iSplit = 0; iSplit < nSplits; ++iSplit)
					PerfTestActors[iSplit] = fg_ConstructActor<CPerformanceTestActor>();

				for (umint iRepetition = 0; iRepetition < gc_nRepetitions; ++iRepetition)
				{
					TCFutureVector<uint32> Dispatches;
					Dispatches.f_SetLen(nSplits);

					DMibTestScopeMeasureThreads(ActorMeasure, nIterations, NSys::fg_Thread_GetPhysicalCores());
					for (umint iSplit = 0; iSplit < nSplits; ++iSplit)
					{
						fg_ConcurrentDispatch
							(
								[nIterationsPerSplit, Actor = PerfTestActors[iSplit]]() -> TCFuture<uint32>
								{
									TCFutureVector<void> ResultVector;

									for (umint iIteration = 0; iIteration < nIterationsPerSplit; ++iIteration)
									{
										if ((iIteration & gc_YieldMask) == gc_YieldMask)
											co_await g_Yield;

										Actor.f_Bind<&CPerformanceTestActor::f_AddIntNoFuture>(uint32(1)) > ResultVector;
									}

									co_await fg_AllDoneWrapped(ResultVector);

									co_return co_await Actor.f_Bind<&CPerformanceTestActor::f_ExchangeResult>();
								}
							)
							> Dispatches
						;
					}
					auto DispatchResults = fg_AllDoneWrapped(Dispatches).f_CallSync();
					for (auto &DispatchResult : DispatchResults)
						Result += *DispatchResult;
					fp_BlockOnAllThreads(false);
				}

				DMibExpect(Result, ==, nIterations*gc_nRepetitions);

				PerfTest.f_Add(ActorMeasure);
			}();
#endif
#if DDoTest_Message_PCActorToResVectorCoro
			[&]() inline_never
			{
				DMibTestPath("PC Actor->ResVecCo");
				fp_BlockOnAllThreads(true);

				CTestPerformanceMeasure ActorMeasure("PC Actor->ResVecCo");

				uint32 Result = 0;
				umint nSplits = NSys::fg_Thread_GetVirtualCores();
				umint nIterations = nIterationsFull;
				umint nIterationsPerSplit = nIterations / nSplits;
				nIterations = nIterationsPerSplit * nSplits;
				TCVector<TCActor<CPerformanceTestActor>> PerfTestActors;
				PerfTestActors.f_SetLen(nSplits);
				for (umint iSplit = 0; iSplit < nSplits; ++iSplit)
					PerfTestActors[iSplit] = fg_ConstructActor<CPerformanceTestActor>();

				for (umint iRepetition = 0; iRepetition < gc_nRepetitions; ++iRepetition)
				{
					TCFutureVector<uint32> Dispatches;
					Dispatches.f_SetLen(nSplits);

					DMibTestScopeMeasureThreads(ActorMeasure, nIterations, NSys::fg_Thread_GetPhysicalCores());
					for (umint iSplit = 0; iSplit < nSplits; ++iSplit)
					{
						fg_ConcurrentDispatch
							(
								[nIterationsPerSplit, Actor = PerfTestActors[iSplit]]() -> TCFuture<uint32>
								{
									TCFutureVector<void> ResultVector;
									ResultVector.f_SetLen(nIterationsPerSplit);

									for (umint iIteration = 0; iIteration < nIterationsPerSplit; ++iIteration)
									{
										if ((iIteration & gc_YieldMask) == gc_YieldMask)
											co_await g_Yield;

										Actor.f_Bind<&CPerformanceTestActor::f_AddIntCoro>(uint32(1)) > ResultVector;
									}

									co_await fg_AllDoneWrapped(ResultVector);

									co_return co_await Actor.f_Bind<&CPerformanceTestActor::f_ExchangeResult>();
								}
							)
							> Dispatches
						;
					}
					auto DispatchResults = fg_AllDoneWrapped(Dispatches).f_CallSync();
					for (auto &DispatchResult : DispatchResults)
						Result += *DispatchResult;
					fp_BlockOnAllThreads(false);
				}

				DMibExpect(Result, ==, nIterations*gc_nRepetitions);

				PerfTest.f_Add(ActorMeasure);
			}();
#endif
#if DDoTest_Message_CActorToResVector
			[&]() inline_never
			{
				DMibTestPath("C Actor->ResVector");
				fp_BlockOnAllThreads(true);

				CTestPerformanceMeasure ActorMeasure("C Actor->ResVector");

				uint32 Result = 0;
				umint nIterations = nIterationsFull;
				umint nSplits = NSys::fg_Thread_GetVirtualCores();
				umint nIterationsPerSplit = nIterations / nSplits;
				nIterations = nIterationsPerSplit * nSplits;

				for (umint iRepetition = 0; iRepetition < gc_nRepetitions; ++iRepetition)
				{
					DMibTestScopeMeasureThreads(ActorMeasure, nIterations, NSys::fg_Thread_GetPhysicalCores());
					TCFutureVector<TCVector<umint>> Dispatches;
					Dispatches.f_SetLen(nSplits);

					for (umint iSplit = 0; iSplit < nSplits; ++iSplit)
					{
						fg_ConcurrentDispatch
							(
								[&]() -> TCUnsafeFuture<TCVector<umint>>
								{
									auto &ConcurrentActor = fg_ConcurrencyManager().f_GetConcurrentActorForThisThread(EPriority_Normal);
									TCFutureVector<umint> Results;
									Results.f_SetLen(nIterationsPerSplit);
									for (umint iIteration = 0; iIteration < nIterationsPerSplit; ++iIteration)
									{
										if ((iIteration & gc_YieldMask) == gc_YieldMask)
											co_await g_Yield;

										ConcurrentActor.f_Bind<fg_ReturnOne>() > Results;
									}

									co_return co_await fg_AllDone(Results);
								}
							)
							> Dispatches
						;
					}
					for (auto &ResultVector : fg_AllDoneWrapped(Dispatches).f_CallSync())
					{
						for (auto &Results : *ResultVector)
							Result += Results;
					}

					fp_BlockOnAllThreads(false);
				}

				DMibExpect(Result, ==, nIterations*gc_nRepetitions);

				PerfTest.f_Add(ActorMeasure);
			}();
#endif
#if DDoTest_Message_CActorToResVectorCoro
			[&]() inline_never
			{
				DMibTestPath("C Actor->ResVectorC");
				fp_BlockOnAllThreads(true);

				CTestPerformanceMeasure ActorMeasure("C Actor->ResVectorC");

				uint32 Result = 0;
				umint nIterations = nIterationsFull;
				umint nSplits = NSys::fg_Thread_GetVirtualCores();
				umint nIterationsPerSplit = nIterations / nSplits;
				nIterations = nIterationsPerSplit * nSplits;

				for (umint iRepetition = 0; iRepetition < gc_nRepetitions; ++iRepetition)
				{
					DMibTestScopeMeasureThreads(ActorMeasure, nIterations, NSys::fg_Thread_GetPhysicalCores());
					TCFutureVector<TCVector<umint>> Dispatches;
					Dispatches.f_SetLen(nSplits);

					for (umint iSplit = 0; iSplit < nSplits; ++iSplit)
					{
						fg_ConcurrentDispatch
							(
								[&]() -> TCUnsafeFuture<TCVector<umint>>
								{
									auto &ConcurrentActor = fg_ConcurrencyManager().f_GetConcurrentActorForThisThread(EPriority_Normal);
									TCFutureVector<umint> Results;
									Results.f_SetLen(nIterationsPerSplit);
									for (umint iIteration = 0; iIteration < nIterationsPerSplit; ++iIteration)
									{
										if ((iIteration & gc_YieldMask) == gc_YieldMask)
											co_await g_Yield;

										ConcurrentActor.f_Bind<fg_ReturnCoroOne>() > Results;
									}

									co_return co_await fg_AllDone(Results);
								}
							)
							> Dispatches
						;
					}
					for (auto &ResultVector : fg_AllDoneWrapped(Dispatches).f_CallSync())
					{
						for (auto &Results : *ResultVector)
							Result += Results;
					}

					fp_BlockOnAllThreads(false);
				}

				DMibExpect(Result, ==, nIterations*gc_nRepetitions);

				PerfTest.f_Add(ActorMeasure);
			}();
#endif
#if DDoTest_Message_BranchedConcurrentActor
			[&]() inline_never
			{
				fp_BlockOnAllThreads(true);
				umint nIterations = nIterationsFull / 2;
				DMibTestPath("Branched");
				CTestPerformanceMeasure ActorMeasure("Branched");

				TCSharedPointer<TCVector<TCActor<CActor>>> pActors = fg_Construct();
				pActors->f_SetLen(NSys::fg_Thread_GetPhysicalCores());
				for (auto &Actor : *pActors)
					Actor = fg_Construct();

				auto fActor = [&](this auto &_fThis, uint32 _Start, uint32 _End) -> TCUnsafeFuture<uint32>
					{
						if ((_End - _Start) == 1)
							co_return 1;

						auto Mid = _Start + (_End - _Start) / 2;

						auto nActors = pActors->f_GetLen();
						auto &LeftActor = (*pActors)[_Start % nActors];
						auto &RightActor = (*pActors)[Mid % nActors];

						auto [Result0, Result1] = co_await
							(
								LeftActor.f_Bind<&CActor::f_DispatchWithReturn<TCFuture<uint32>, uint32, uint32>>(_fThis, _Start, Mid)
								+ RightActor.f_Bind<&CActor::f_DispatchWithReturn<TCFuture<uint32>, uint32, uint32>>(_fThis, Mid, _End)
							)
						;
						co_return Result0 + Result1;
					}
				;

				uint32 Result = 0;

				TCActor<CActor> TempActor = fg_Construct();

				for (umint iRepetition = 0; iRepetition < gc_nRepetitions; ++iRepetition)
				{
					DMibTestScopeMeasureThreads(ActorMeasure, nIterationsFull, NSys::fg_Thread_GetPhysicalCores());
					Result += TempActor.f_Bind<&CActor::f_DispatchWithReturn<TCFuture<uint32>>>
						(
							[&]() -> TCUnsafeFuture<uint32>
							{
								co_return co_await fActor(0, nIterations);
							}
						)
						.f_CallSync(g_Timeout / 3)
					;
					fp_BlockOnAllThreads(false);
				}

				DMibExpect(Result, ==, nIterations*gc_nRepetitions);

				PerfTest.f_Add(ActorMeasure);
			}();
#endif
#if DDoTest_Message_BranchedConcurrentActorCoroutine
			[&]() inline_never
			{
				fp_BlockOnAllThreads(true);
				umint nIterations = nIterationsFull / 2;
				DMibTestPath("Branched Coro");
				CTestPerformanceMeasure ActorMeasure("Branched Coro");

				uint32 Result = 0;

				TCSharedPointer<TCVector<TCActor<CActor>>> pActors = fg_Construct();
				pActors->f_SetLen(NSys::fg_Thread_GetPhysicalCores() * 16);
				for (auto &Actor : *pActors)
					Actor = fg_Construct();

				for (umint iRepetition = 0; iRepetition < gc_nRepetitions; ++iRepetition)
				{
					DMibTestScopeMeasureThreads(ActorMeasure, nIterationsFull, NSys::fg_Thread_GetPhysicalCores());
					Result +=
						(
							g_Dispatch((*pActors)[0]) / [&]() -> TCUnsafeFuture<uint32>
							{
								co_return co_await fs_BranchedConcurrentCoroutine(0, nIterations, pActors.f_Get());
							}
						)
						.f_CallSync(g_Timeout / 3)
					;

					fp_BlockOnAllThreads(false);
				}

				DMibExpect(Result, ==, nIterations*gc_nRepetitions);

				PerfTest.f_Add(ActorMeasure);
			}();
#endif
#if 0
			[&]() inline_never
			{
				fp_BlockOnAllThreads(true);
				umint nIterations = nIterationsFull / 6;
				DMibTestPath("Branched std::async");
				CTestPerformanceMeasure ActorMeasure("Branched std::async");
				TCFunction<uint32 (uint32 _Start, uint32 _End)> Actor;
				Actor = [&Actor](uint32 _Start, uint32 _End) -> uint32
					{
						if ((_End - _Start) == 1)
							return 1;

						auto Result1 = std::async(std::launch::deferred, Actor, _Start, _Start + (_End - _Start) / 2);
						auto Result2 = std::async(std::launch::deferred, Actor, _Start + (_End - _Start) / 2, _End);

						return Result1.get() + Result2.get();
					}
				;

				uint32 Result = 0;

				for (umint i = 0; i < gc_nRepetitions; ++i)
				{
					DMibTestScopeMeasureThreads(ActorMeasure, nIterations * 2, NSys::fg_Thread_GetPhysicalCores());

					Result += Actor(0, nIterations);
					fp_BlockOnAllThreads(false);
				}

				DMibExpect(Result, ==, nIterations*gc_nRepetitions);

				PerfTest.f_Add(ActorMeasure);
			}();
#endif
			DMibExpectTrue(PerfTest);
		};
	}

	inline_never void CActor_Tests::f_PerformanceTests_Create_Vector(CCreateContext const &_CreateContext)
	{
#if DDoTest_Create_Vector
		umint nIterations = _CreateContext.m_nIterations;

		fp_BlockOnAllThreads(true);
		DMibTestPath("Vector");
		CTestPerformanceMeasure DispatchMeasure("Vector");
		CTestPerformanceMeasure DispatchMeasureDestroy("Vector");

		auto &ConcurrencyManager = fg_ConcurrencyManager();
		TCActorInternal<CActor> Holder{&ConcurrencyManager, nullptr};
		auto &ThreadLocal = fg_ConcurrencyThreadLocal();
		CCurrentActorScope ProcessingScope(ThreadLocal, &Holder);

		TCVector<TCOptional<CPerformanceTestActorEmul>> Actors;
		Actors.f_SetLen(nIterations);

		for (umint iRepetition = 0; iRepetition < gc_nRepetitions; ++iRepetition)
		{
			{
				DMibTestScopeMeasure(DispatchMeasure, nIterations);
				for (auto &Actor : Actors)
					Actor.f_Set<1>();
			}
			{
				DMibTestScopeMeasure(DispatchMeasureDestroy, nIterations);
				for (auto &Actor : Actors)
					Actor.f_Set<0>();
			}
		}
		Actors.f_Clear();
#	ifdef DDoGarbageCollection
		_CreateContext.m_Checkout.f_GarbageCollectLocalArena(DDoGarbageCollection); // Garbage collect memory
#	endif
		_CreateContext.m_PerfTest.f_AddBaseline(DispatchMeasure);
		_CreateContext.m_PerfTestDestroy.f_AddBaseline(DispatchMeasureDestroy);
#endif
	}

	inline_never void CActor_Tests::f_PerformanceTests_Create_LinkedList(CCreateContext const &_CreateContext)
	{
#if DDoTest_Create_LinkedList
		umint nIterations = _CreateContext.m_nIterations;

		fp_BlockOnAllThreads(true);
		DMibTestPath("Linked List");
		CTestPerformanceMeasure DispatchMeasure("Linked List");
		CTestPerformanceMeasure DispatchMeasureDestroy("Linked List");

		auto &ConcurrencyManager = fg_ConcurrencyManager();
		TCActorInternal<CActor> Holder{&ConcurrencyManager, nullptr};
		auto &ThreadLocal = fg_ConcurrencyThreadLocal();
		CCurrentActorScope ProcessingScope(ThreadLocal, &Holder);

		TCLinkedList<CPerformanceTestActorEmul> ToDispatch;

		for (umint iRepetition = 0; iRepetition < gc_nRepetitions; ++iRepetition)
		{
			{
				DMibTestScopeMeasure(DispatchMeasure, nIterations);
				for (umint iIteration = 0; iIteration < nIterations; ++iIteration)
					ToDispatch.f_Insert();
			}
			{
				DMibTestScopeMeasure(DispatchMeasureDestroy, nIterations);
				ToDispatch.f_Clear();
			}
		}
#	ifdef DDoGarbageCollection
		_CreateContext.m_Checkout.f_GarbageCollectLocalArena(DDoGarbageCollection); // Garbage collect memory
#	endif
		_CreateContext.m_PerfTest.f_AddReference(DispatchMeasure);
		_CreateContext.m_PerfTestDestroy.f_AddReference(DispatchMeasureDestroy);
#endif
	}

	inline_never void CActor_Tests::f_PerformanceTests_Create_ThreadSafeQueue(CCreateContext const &_CreateContext)
	{
#if DDoTest_Create_ThreadSafeQueue
		umint nIterations = _CreateContext.m_nIterations;

		fp_BlockOnAllThreads(true);
		DMibTestPath("Thread safe queue");
		CTestPerformanceMeasure DispatchMeasure("Thread safe queue");
		CTestPerformanceMeasure DispatchMeasureDestroy("Thread safe queue");

		auto &ConcurrencyManager = fg_ConcurrencyManager();
		TCActorInternal<CActor> Holder{&ConcurrencyManager, nullptr};
		auto &ThreadLocal = fg_ConcurrencyThreadLocal();

		CCurrentActorScope ProcessingScope(ThreadLocal, &Holder);

		TCThreadSafeQueue<CPerformanceTestActorEmul> ToDispatch;

		for (umint iRepetition = 0; iRepetition < gc_nRepetitions; ++iRepetition)
		{
			{
				DMibTestScopeMeasure(DispatchMeasure, nIterations);
				for (umint iIteration = 0; iIteration < nIterations; ++iIteration)
					ToDispatch.f_Push();
			}
			{
				DMibTestScopeMeasure(DispatchMeasureDestroy, nIterations);
				ToDispatch.f_Clear();
			}
		}
#	ifdef DDoGarbageCollection
		_CreateContext.m_Checkout.f_GarbageCollectLocalArena(DDoGarbageCollection); // Garbage collect memory
#	endif
		_CreateContext.m_PerfTest.f_AddReference(DispatchMeasure);
		_CreateContext.m_PerfTestDestroy.f_AddReference(DispatchMeasureDestroy);
#endif
	}

	inline_never void CActor_Tests::f_PerformanceTests_Create_ActorConcurrent(CCreateContext const &_CreateContext)
	{
#if DDoTest_Create_ActorConcurrent
		umint nIterations = _CreateContext.m_nIterations;

		fp_BlockOnAllThreads(true);
		DMibTestPath("ActorConcurrent");
		CTestPerformanceMeasure ActorMeasure("ActorConcurrent");
		CTestPerformanceMeasure ActorMeasureDestroy("D ActorConcurent");
		TCVector<TCActor<CPerformanceTestActor>> PerfTestActors;

		umint nThreads = NSys::fg_Thread_GetVirtualCores();
		umint nIterationsPerThread = nIterations / nThreads;
		nIterations = nIterationsPerThread * nThreads;

		for (umint iRepetition = 0; iRepetition < gc_nRepetitions; ++iRepetition)
		{
			fp_BlockOnAllThreads(true);
			PerfTestActors.f_SetLen(nIterations);

			TCVector<NConcurrency::TCActor<NConcurrency::CConcurrentActor>> ConcurrentActors;
			ConcurrentActors.f_SetLen(nThreads);
			for (auto &Actor : ConcurrentActors)
				Actor = fg_ConcurrentActor();
			{
				TCFutureVector<void> ThreadResults;
				DMibTestScopeMeasureThreads(ActorMeasure, nIterations, NSys::fg_Thread_GetPhysicalCores());
				for (umint iThread = 0; iThread < nThreads; ++iThread)
				{
					fg_Dispatch
						(
							ConcurrentActors[iThread]
							, [&, iStart = iThread * nIterationsPerThread]() -> TCUnsafeFuture<void>
							{
								auto pArray = PerfTestActors.f_GetArray();
								auto pEnd = pArray + iStart + nIterationsPerThread;
								for (auto pPerfTestActor = pArray + iStart; pPerfTestActor != pEnd; ++pPerfTestActor)
								{
									if (((pPerfTestActor - pArray) & gc_YieldMask) == gc_YieldMask)
										co_await g_Yield;

									*pPerfTestActor = fg_ConstructActor<CPerformanceTestActor>();
								}

								TCFutureVector<void> Results;
								fp_BlockOnAllThreads(Results, false);
								co_await fg_AllDone(Results);

								co_return {};
							}
						)
						> ThreadResults
					;
				}
				fg_AllDoneWrapped(ThreadResults).f_CallSync();
				fp_BlockOnAllThreads(false);
			}
			{
				TCFutureVector<void> ThreadResults;
				DMibTestScopeMeasureThreads(ActorMeasureDestroy, nIterations, NSys::fg_Thread_GetPhysicalCores());
				for (umint iThread = 0; iThread < nThreads; ++iThread)
				{
					fg_Dispatch
						(
							ConcurrentActors[iThread]
							, [&, iStart = iThread * nIterationsPerThread]() -> TCUnsafeFuture<void>
							{
								auto pArray = PerfTestActors.f_GetArray();
								auto pEnd = pArray + iStart + nIterationsPerThread;
								TCFutureVector<void> Results;
								Results.f_SetLen(nIterationsPerThread);

								for (auto pPerfTestActor = pArray + iStart; pPerfTestActor != pEnd; ++pPerfTestActor)
								{
									if (((pPerfTestActor - pArray) & gc_YieldMask) == gc_YieldMask)
										co_await g_Yield;

									fg_Move(*pPerfTestActor).f_Destroy() > Results;
								}

								co_await fg_AllDone(Results);

								TCFutureVector<void> BlockResults;
								BlockResults.f_SetLen(nThreads);
								fp_BlockOnAllThreads(BlockResults, false);

								co_await fg_AllDone(BlockResults);

								co_return {};
							}
						)
						> ThreadResults
					;
				}
				fg_AllDoneWrapped(ThreadResults).f_CallSync();
				fp_BlockOnAllThreads(false);
			}
		}

		_CreateContext.m_PerfTest.f_Add(ActorMeasure);
		_CreateContext.m_PerfTestDestroy.f_Add(ActorMeasureDestroy);
#endif
	}

	inline_never void CActor_Tests::f_PerformanceTests_Create_Actor(CCreateContext const &_CreateContext)
	{
#if DDoTest_Create_Actor
		umint nIterations = _CreateContext.m_nIterations;

		fp_BlockOnAllThreads(true);
		DMibTestPath("Actor");
		CTestPerformanceMeasure ActorMeasure("Actor");
		CTestPerformanceMeasure ActorMeasureDestroy("D Actor");
		TCVector<TCActor<CPerformanceTestActor>> PerfTestActors;

		auto &ConcurrentActor = fg_ConcurrentActor();

		for (umint iRepetition = 0; iRepetition < gc_nRepetitions; ++iRepetition)
		{
			PerfTestActors.f_SetLen(nIterations);
			{
				DMibTestScopeMeasure(ActorMeasure, nIterations);
				fg_Dispatch
					(
						ConcurrentActor
						, [&]() -> TCUnsafeFuture<void>
						{
							umint iActor = 0;
							for (auto &PerfTestActor : PerfTestActors)
							{
								if ((iActor & gc_YieldMask) == gc_YieldMask)
									co_await g_Yield;
								++iActor;

								PerfTestActor = fg_ConstructActor<CPerformanceTestActor>();
							}

							co_return {};
						}
					)
					.f_CallSync()
				;
				fp_BlockOnAllThreads(false);
			}
			{
				DMibTestScopeMeasure(ActorMeasureDestroy, nIterations);
				fg_Dispatch
					(
						ConcurrentActor
						, [&]() -> TCUnsafeFuture<void>
						{
							TCFutureVector<void> Results;
							Results.f_SetLen(PerfTestActors.f_GetLen());
							umint iActor = 0;
							for (auto &PerfTestActor : PerfTestActors)
							{
								if ((iActor & gc_YieldMask) == gc_YieldMask)
									co_await g_Yield;
								++iActor;

								fg_Move(PerfTestActor).f_Destroy() > Results;
							}

							co_await fg_AllDone(Results);

							co_return {};
						}
					)
					.f_CallSync()
				;
				fp_BlockOnAllThreads(false);
			}
		}

		_CreateContext.m_PerfTest.f_Add(ActorMeasure);
		_CreateContext.m_PerfTestDestroy.f_Add(ActorMeasureDestroy);
#endif
	}

	inline_never void CActor_Tests::f_PerformanceTests_Create_ActorOutside(CCreateContext const &_CreateContext)
	{
#if DDoTest_Create_ActorOutside
		umint nIterations = _CreateContext.m_nIterations;

		fp_BlockOnAllThreads(true);
		DMibTestPath("Actor Outside");
		CTestPerformanceMeasure ActorMeasure("ActorOutside");
		CTestPerformanceMeasure ActorMeasureDestroy("D ActorOutside");
		TCVector<TCActor<CPerformanceTestActor>> PerfTestActors;

		for (umint iRepetition = 0; iRepetition < gc_nRepetitions; ++iRepetition)
		{
			PerfTestActors.f_SetLen(nIterations);
			{
				DMibTestScopeMeasure(ActorMeasure, nIterations);
				for (auto &PerfTestActor : PerfTestActors)
					PerfTestActor = fg_ConstructActor<CPerformanceTestActor>();
			}
			{
				DMibTestScopeMeasure(ActorMeasureDestroy, nIterations);
				TCFutureVector<void> Results;
				Results.f_SetLen(PerfTestActors.f_GetLen());

				for (auto &PerfTestActor : PerfTestActors)
					fg_Move(PerfTestActor).f_Destroy() > Results;

				fg_AllDoneWrapped(Results).f_CallSync();
				fp_BlockOnAllThreads(false);
			}
		}
#	ifdef DDoGarbageCollection
		_CreateContext.m_Checkout.f_GarbageCollectLocalArena(DDoGarbageCollection); // Garbage collect memory
#	endif
		_CreateContext.m_PerfTest.f_Add(ActorMeasure);
		_CreateContext.m_PerfTestDestroy.f_Add(ActorMeasureDestroy);
#endif
	}

	void CActor_Tests::f_PerformanceTests_Create()
	{
		DMibTestSuite(CTestCategory("Lifetime") << CTestGroup("Performance"))
		{
			auto Checkout = fg_GetSys()->f_MemoryManager_Checkout();
#if defined(DMibDebug) || defined(DMibSanitizerEnabled)
			umint nIterations = 1'000;
#elif DMibConfig_RefCountDebugging
			umint nIterations = 10'000;
#else
			umint nIterations = 1'000'000;
#endif
			[[maybe_unused]] umint nIterationsFull = nIterations;
			CTestPerformance PerfTest(0.1);
			CTestPerformance PerfTestDestroy(0.01);
			CCreateContext CreateContext{PerfTest, PerfTestDestroy, nIterations, Checkout};

			f_PerformanceTests_Create_Vector(CreateContext);
			f_PerformanceTests_Create_LinkedList(CreateContext);
			f_PerformanceTests_Create_ThreadSafeQueue(CreateContext);
			f_PerformanceTests_Create_ActorConcurrent(CreateContext);
			f_PerformanceTests_Create_Actor(CreateContext);
			f_PerformanceTests_Create_ActorOutside(CreateContext);

			DMibExpectTrue(PerfTest);
			DMibExpectTrue(PerfTestDestroy);
		};
	}

	void CActor_Tests::f_PerformanceTests()
	{
		f_PerformanceTests_Create();
		f_PerformanceTests_Message();
	}

	void CActor_Tests::f_PromiseLimits()
	{
#if DMibEnableSafeCheck > 0
		DMibTestSuite("Promise Limits")
		{
			using CRefCount = NConcurrency::NPrivate::CPromiseDataBaseRefCount;

			auto fIncreasePromiseCount = [](int32 _InitialCount)
				{
					CRefCount RefCount(_InitialCount);
					DIfRefCountDebugging(NStorage::CRefCountDebugReference Reference);
					auto Cleanup = g_OnScopeExit / [&]
						{
							DIfRefCountDebugging(if (Reference.m_pCallstack) RefCount.f_Remove(Reference));
							RefCount.m_RefCount.f_Store(0);
						}
					;

					return RefCount.f_Increase(DIfRefCountDebugging(Reference));
				}
			;

			DMibExpect(fIncreasePromiseCount(CRefCount::mc_PromiseMask - 2), ==, CRefCount::mc_PromiseMask - 2);
			DMibExpectViolatesSafeCheck
				(
					fIncreasePromiseCount(CRefCount::mc_PromiseMask - 1)
					, "(Return & mc_PromiseMask) == mc_PromiseMask || (Return & mc_PromiseMask) < (mc_PromiseMask - 1) 'Promise reference overflow'"
				)
			;

			CRefCount RefCount;
			auto Cleanup = g_OnScopeExit / [&]
				{
					RefCount.m_RefCount.f_Store(0);
				}
			;

			RefCount.f_IncreaseFuture();
			RefCount.f_IncreaseFuture();
			RefCount.f_IncreaseFuture();

			DMibExpect(RefCount.f_GetFutureCount(), ==, 3);
			DMibExpectViolatesSafeCheck(RefCount.f_IncreaseFuture(), "fs_GetFutureCount(Return) <= 2 'Maximum three futures'");
		};
#endif
	}

	void CActor_Tests::f_TestPromisePair()
	{
		DMibTestSuite("Promise Pair") -> TCFuture<void>
		{
			TCPromiseFuturePair<void> Promise;

			Promise.m_Promise.f_SetResult();
			Promise.m_Promise.f_ClearResultSet();

			co_await fg_Move(Promise.m_Future);

			co_return {};
		};
	}

	void CActor_Tests::f_TestMoveAssignment()
	{
		DMibTestSuite("Future and Promise Assignment")
		{
			DMibTestCategory("Promise Move Assignment") -> TCFuture<void>
			{
				TCPromise<void> Promise;
				TCFuture<void> Future = Promise.f_Future();

				Promise = TCPromise<void>();

				DMibAssertTrue(Future.f_IsSet());

				auto Result = co_await fg_Move(Future).f_Wrap();

				DMibExpectFalse(Result);

				co_return {};
			};

			DMibTestCategory("Promise Copy Assignment") -> TCFuture<void>
			{
				TCPromise<void> Promise;
				TCFuture<void> Future = Promise.f_Future();
				TCPromise<void> Other;

				Promise = Other;

				DMibAssertTrue(Future.f_IsSet());

				auto Result = co_await fg_Move(Future).f_Wrap();

				DMibExpectFalse(Result);

				Other.f_SetResult();

				DMibExpectTrue(Promise.f_IsSet());

				co_return {};
			};

			DMibTestCategory("Future Move Assignment")
			{
				TCSharedPointer<int32> pValue = fg_Construct(5);
				umint nOwnReferences = pValue.f_GetRefCount();

				{
					TCPromise<TCSharedPointer<int32>> Promise;
					TCFuture<TCSharedPointer<int32>> Future = Promise.f_Future();

					Future = TCFuture<TCSharedPointer<int32>>();

					Promise.f_SetResult(pValue);
				}

				DMibExpect(pValue.f_GetRefCount(), ==, nOwnReferences);
			};
		};
	}

	void CActor_Tests::f_DoTests()
	{
		f_ConstructionTests();
		f_DestructTests();
		f_FunctionalTests();
		f_PerformanceTests();
		f_PromiseLimits();
		f_TestPromisePair();
		f_TestMoveAssignment();
	}

	TCFunctionMovable<void ()> CActor_Tests::fp_GarbageCollectFunctor(bool _bGarbageCollect)
	{
		return [_bGarbageCollect]
			{
				(void)_bGarbageCollect;
				auto Checkout = fg_GetSys()->f_MemoryManager_Checkout();
#ifdef DDoGarbageCollection
				if (_bGarbageCollect)
					Checkout.f_GarbageCollectLocalArena(DDoGarbageCollection); // Garbage collect memory
				else
#endif
#ifdef DDoCheckMessages
					Checkout.f_CheckMessages();
#else
					;
#endif
			}
		;
	}

	void CActor_Tests::fp_BlockOnAllThreads(TCFutureVector<void> &_Results, bool _bGarbageCollect)
	{
		umint nThreads = NSys::fg_Thread_GetVirtualCores();
		for (umint iThread = 0; iThread < nThreads; ++iThread)
			fg_ConcurrentDispatch(fp_GarbageCollectFunctor(_bGarbageCollect)) > _Results;
	}

	void CActor_Tests::fp_BlockOnAllThreads(bool _bGarbageCollect)
	{
		umint nThreads = NSys::fg_Thread_GetVirtualCores();
		TCFutureVector<void> Results;
		Results.f_SetLen(nThreads);

		fp_BlockOnAllThreads(Results, _bGarbageCollect);
		fg_AllDoneWrapped(Results).f_CallSync();
		fp_GarbageCollectFunctor(_bGarbageCollect)();
	}

	DMibTestRegister(CActor_Tests, Malterlib::Concurrency);
}
