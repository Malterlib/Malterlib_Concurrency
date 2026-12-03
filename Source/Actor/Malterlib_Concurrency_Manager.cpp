// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <Mib/Core/Core>
#include <Mib/Concurrency/ConcurrencyManager>
#include <Mib/Concurrency/LogError>
#include <Mib/Concurrency/AsyncDestroy>

#include "Malterlib_Concurrency_ArenaGC.h"

//#define DDoWorkPolling

#if DMibConfig_Concurrency_SchedulerStats
#	define DSchedulerStat(d_Queue, d_Member) (d_Queue).m_SchedulerStats.d_Member.f_FetchAdd(1, NMib::NAtomic::gc_MemoryOrder_Relaxed)
#	define DSchedulerStatAdd(d_Queue, d_Member, d_Count) (d_Queue).m_SchedulerStats.d_Member.f_FetchAdd(d_Count, NMib::NAtomic::gc_MemoryOrder_Relaxed)
#else
#	define DSchedulerStat(d_Queue, d_Member) ((void)0)
#	define DSchedulerStatAdd(d_Queue, d_Member, d_Count) ((void)0)
#endif

namespace NMib
{
	NConcurrency::CConcurrencyThreadLocal &CPromiseThreadLocal::f_ConcurrencyThreadLocal()
	{
		if (!m_pConcurrencyThreadLocal) [[unlikely]]
			m_pConcurrencyThreadLocal = &NConcurrency::fg_ConcurrencyThreadLocal();

		// NOLINTNEXTLINE(malterlib-thread-local-storage): m_pConcurrencyThreadLocal caches fg_ConcurrencyThreadLocal() of this thread in this thread's own data (what a pointer member points to isn't a part of the object, so DMibReturnsPart doesn't state it; waiting for a form for a cached pointer)
		return *m_pConcurrencyThreadLocal;
	}

#if DMibEnableSafeCheck > 0
	CPromiseThreadLocal::~CPromiseThreadLocal()
	{
		DMibFastCheck(!m_pCoroutinePromiseAllocation);
		DMibFastCheck(m_PreviousCoroutinePromiseAllocations.f_IsEmpty());
	}
#endif

	inline_never void CPromiseThreadLocal::fp_PushAllocationSlowPath(void *_pAllocation)
	{
		m_PreviousCoroutinePromiseAllocations.f_InsertLast(m_pCoroutinePromiseAllocation);
		m_pCoroutinePromiseAllocation = _pAllocation;
	}

	inline_never void *CPromiseThreadLocal::fp_PopAllocationSlowPath()
	{
		auto pRet = m_pCoroutinePromiseAllocation;
		m_pCoroutinePromiseAllocation = m_PreviousCoroutinePromiseAllocations.f_PopBack();

		return pRet;
	}

	inline_always_lto void CPromiseThreadLocal::f_PushAllocation(void *_pAllocation)
	{
		if (!m_pCoroutinePromiseAllocation) [[likely]]
		{
			m_pCoroutinePromiseAllocation = _pAllocation;
			return;
		}

		fp_PushAllocationSlowPath(_pAllocation);
	}

	inline_always_lto void *CPromiseThreadLocal::f_PopAllocation()
	{
		if (m_PreviousCoroutinePromiseAllocations.f_IsEmpty()) [[likely]]
			return fg_Exchange(m_pCoroutinePromiseAllocation, nullptr);

		return fp_PopAllocationSlowPath();
	}
}

namespace NMib::NConcurrency
{
	DMibImpErrorClassImplement(CExceptionActorDeleted);
	DMibImpErrorClassImplement(CExceptionActorAlreadyDestroyed);
	DMibImpErrorClassImplement(CExceptionActorIsBeingDestroyed);
	DMibImpErrorClassImplement(CExceptionActorResultWasNotSet);

	namespace NPrivate
	{
		constinit NAtomic::TCAtomic<umint> g_nDefaultThreadCount{0}; // Read while the concurrency subsystem's thread locals are being constructed.

		umint fg_DefaultThreadCount()
		{
#ifdef DMibConcurrency
			return DMibConcurrency;
#else
			umint nThreads = g_nDefaultThreadCount.f_Load(NAtomic::gc_MemoryOrder_Relaxed);
			return nThreads ? nThreads : NSys::fg_Thread_GetVirtualCores();
#endif
		}

		struct CSubSystem_ConcurrencyInit : public CSubSystem
		{
			CSubSystem_ConcurrencyInit();
		};

		CSubSystem_ConcurrencyInit::CSubSystem_ConcurrencyInit()
		{
			NMisc::fg_Random(); // Fix deadlock
		}

		struct CSubSystem_Concurrency : public CSubSystem_ConcurrencyInit
		{
			void f_PreDestroyThreadSpecific() override;

			CConcurrencyManager &f_GetConcurrencyManager();

			NThread::CMutual m_ConcurrencyManagerLock;
			NStorage::TCUniquePointer<NConcurrency::CConcurrencyManager, NMemory::CAllocator_NonTrackedHeap> m_pConcurrencyManager;
#if DMibConfig_Concurrency_DebugFutures
			CDebugFutures m_DebugFutures;
#endif
			NThread::TCThreadLocal<CConcurrencyThreadLocal, NMemory::CAllocator_Heap, NThread::EThreadLocalFlag_AlwaysCreated> m_ThreadLocal;
			EExecutionPriority m_DefaultExecutionPriority[EPriority_Max]
#ifdef DPlatformFamily_macOS
				// Low is the background quality of service class there, which also throttles I/O
				= {EExecutionPriority_BelowNormal, EExecutionPriority_Normal, EExecutionPriority_Normal}
#else
				= {EExecutionPriority_Low, EExecutionPriority_Normal, EExecutionPriority_Normal}
#endif
			;
			EPriority m_PriorityClamp = EPriority_Low;
		};

		void CSubSystem_Concurrency::f_PreDestroyThreadSpecific()
		{
			DMibLock(m_ConcurrencyManagerLock);
			if (m_pConcurrencyManager)
			{
				{
					DMibUnlock(m_ConcurrencyManagerLock);
					m_pConcurrencyManager->f_Stop();
				}
				m_pConcurrencyManager.f_Clear();
			}
		}

		CConcurrencyManager &CSubSystem_Concurrency::f_GetConcurrencyManager()
		{
			if (!m_pConcurrencyManager)
			{
				DMibLock(m_ConcurrencyManagerLock);
				if (!m_pConcurrencyManager)
				{
					m_pConcurrencyManager = fg_Construct(m_DefaultExecutionPriority, m_PriorityClamp);
#if DMibConfig_Concurrency_DebugFutures
					m_pConcurrencyManager->m_bReportFutures = true;
#endif
					m_pConcurrencyManager->f_Init();
				}

				return *m_pConcurrencyManager;
			}
			return *m_pConcurrencyManager;
		}

		constinit TCSubSystem<CSubSystem_Concurrency, ESubSystemDestruction_BeforeMemoryManager> g_SubSystem_Concurrency = {DAggregateInit};

#if DMibConfig_Concurrency_DebugFutures
		CDebugFutures &fg_DebugFutures()
		{
			return g_SubSystem_Concurrency->m_DebugFutures;
		}
#endif
	}

	void fg_SetConcurrencyManagerDefaultExecutionPriority(EPriority _Priority, EExecutionPriority _ExecutionPriority)
	{
		NPrivate::g_SubSystem_Concurrency->m_DefaultExecutionPriority[_Priority] = _ExecutionPriority;
	}

	void fg_SetConcurrencyManagerDefaultPriorityClamp(EPriority _MinimumPriority)
	{
		NPrivate::g_SubSystem_Concurrency->m_PriorityClamp = _MinimumPriority;
	}

	// Configure before creating actors. Zero uses the virtual-core count; existing managers keep their count.
	// DMibConcurrency overrides this default. The MibConcurrencyThreads override is clamped to 1..2 * virtual cores when a manager is constructed.
	void fg_SetConcurrencyManagerDefaultThreadCount(umint _nThreads)
	{
		NPrivate::g_nDefaultThreadCount.f_Store(_nThreads, NAtomic::gc_MemoryOrder_Relaxed);
	}

	NConcurrency::CConcurrencyManager &fg_ConcurrencyManager()
	{
		return NPrivate::g_SubSystem_Concurrency->f_GetConcurrencyManager();
	}

	NConcurrency::TCActor<NConcurrency::CConcurrentActor> const &fg_ConcurrentActor()
	{
		return fg_ConcurrencyManager().f_GetConcurrentActor();
	}

	NConcurrency::TCActor<NConcurrency::CConcurrentActor> const &fg_ConcurrentActorLowPrio()
	{
		return fg_ConcurrencyManager().f_GetConcurrentActorLowPrio();
	}

	NConcurrency::TCActor<NConcurrency::CConcurrentActor> const &fg_ConcurrentActorHighCPU()
	{
		return fg_ConcurrencyManager().f_GetConcurrentActorHighCPU();
	}

	CBlockingActorCheckout fg_BlockingActor()
	{
		return fg_ConcurrencyManager().f_GetBlockingActor();
	}

	TCActor<CDirectCallActor> const &fg_DirectCallActor()
	{
		return fg_ConcurrencyManager().f_GetDirectCallActor();
	}

	TCActor<CThisConcurrentActor> const &fg_ThisConcurrentActor()
	{
		return fg_ConcurrencyManager().f_GetThisConcurrentActor();
	}

	TCActor<CThisConcurrentActorLowPrio> const &fg_ThisConcurrentActorLowPrio()
	{
		return fg_ConcurrencyManager().f_GetThisConcurrentActorLowPrio();
	}

	TCActor<CThisConcurrentActorHighCPU> const &fg_ThisConcurrentActorHighCPU()
	{
		return fg_ConcurrencyManager().f_GetThisConcurrentActorHighCPU();
	}

	TCActor<COtherConcurrentActor> const &fg_OtherConcurrentActor()
	{
		return fg_ConcurrencyManager().f_GetOtherConcurrentActor();
	}

	TCActor<COtherConcurrentActorLowPrio> const &fg_OtherConcurrentActorLowPrio()
	{
		return fg_ConcurrencyManager().f_GetOtherConcurrentActorLowPrio();
	}

	TCActor<COtherConcurrentActorHighCPU> const &fg_OtherConcurrentActorHighCPU()
	{
		return fg_ConcurrencyManager().f_GetOtherConcurrentActorHighCPU();
	}

	TCActor<CDynamicConcurrentActor> const &fg_DynamicConcurrentActor()
	{
		return fg_ConcurrencyManager().f_GetDynamicConcurrentActor();
	}

	TCActor<CDynamicConcurrentActorLowPrio> const &fg_DynamicConcurrentActorLowPrio()
	{
		return fg_ConcurrencyManager().f_GetDynamicConcurrentActorLowPrio();
	}

	TCActor<CDynamicConcurrentActorHighCPU> const &fg_DynamicConcurrentActorHighCPU()
	{
		return fg_ConcurrencyManager().f_GetDynamicConcurrentActorHighCPU();
	}

	CConcurrencyThreadLocal::CConcurrencyThreadLocal(NThread::CThreadLocalConstructionContext const &_Context)
		: m_SystemThreadLocal(fg_SystemThreadLocal(_Context.m_ThreadID))
	{
		m_SystemThreadLocal.m_PromiseThreadLocal.m_pConcurrencyThreadLocal = this;

		umint nThreads = NPrivate::fg_DefaultThreadCount();
		for (umint iQueue = 0; iQueue < EPriority_Max; ++iQueue)
		{
			NMisc::CRandomShiftRNG RandomGenerator
				{
					uint32(NTime::NPlatform::fg_Timer_CyclesFast() & constant_int64(0xFFFFFFFF))
					, uint32(NTime::NPlatform::fg_Timer_CyclesFast() & constant_int64(0xFFFFFFFF))
					, uint32(NTime::NPlatform::fg_Timer_CyclesFast() & constant_int64(0xFFFFFFFF))
				}
			;
			m_JobQueueIndex[iQueue] = RandomGenerator.f_GetValue<uint32>(0, nThreads);
			m_ConcurrentActorIndex[iQueue] = RandomGenerator.f_GetValue<uint32>(0, nThreads);
		}
	}

	CConcurrencyThreadLocal::~CConcurrencyThreadLocal() = default;

	void fg_ConcurrencyThreadLocalInit()
	{
		[[maybe_unused]] auto &Local = *NPrivate::g_SubSystem_Concurrency->m_ThreadLocal;
	}

	mark_nodebug inline_always_lto CConcurrencyThreadLocal &fg_ConcurrencyThreadLocal()
	{
#ifdef DMibConfig_ManualForeignThreadInitialization
		DMibFastCheck(NPrivate::g_SubSystem_Concurrency.f_WasCreated() && NPrivate::g_SubSystem_Concurrency.f_GetUnsafe()->m_ThreadLocal.f_TryGet());
		// Make sure to call fg_SystemThreadInit() on non-Malterlib threads.

		return *NPrivate::g_SubSystem_Concurrency.f_GetUnsafe()->m_ThreadLocal.f_TryGet();
#else
		return *NPrivate::g_SubSystem_Concurrency->m_ThreadLocal;
#endif
	}

	CAllowWrongThreadDestroy::~CAllowWrongThreadDestroy()
	{
#if DMibEnableSafeCheck > 0
		++fg_ConcurrencyThreadLocal().m_AllowWrongThreadDestroySequence;
#endif
	}

	CAllowWrongThreadDestroy g_AllowWrongThreadDestroy;

	///
	/// CConcurrencyManager
	/// ===================

	CConcurrencyManager::CConcurrencyManager(EExecutionPriority _ExecutionPriority[EPriority_Max], EPriority _PriorityClamp)
	{
		// Init time before starting any threads
		NTime::CSystem_Time::fs_TimeInitDone();
		mp_TimerStopwatch.f_Start();

		umint nThreads = NPrivate::fg_DefaultThreadCount();
		{
			auto ThreadOverride = fg_GetSys()->f_GetEnvironmentVariable("MibConcurrencyThreads");
			if (!ThreadOverride.f_IsEmpty())
			{
				smint MaxThreads = smint(NSys::fg_Thread_GetVirtualCores()) * 2;
				nThreads = umint(fg_Clamp(ThreadOverride.f_ToIntExact(smint(nThreads)), smint(1), MaxThreads));
			}
		}
		mp_nThreads = nThreads;
		mp_PriorityClamp = _PriorityClamp;

		// Constructor failure skips the destructor. No workers exist yet, so raw loop handles can be destroyed directly.
		auto LoopCleanup = g_OnScopeExit / [&]
			{
				for (EPriority Priority = EPriority_Low; Priority < EPriority_Max; Priority = static_cast<EPriority>(Priority + 1))
				{
					for (auto &Queue : mp_Queues[Priority])
					{
						if (Queue.m_TimerActor)
						{
							// Unpublished actors have no jobs or timers; dispose directly without starting workers.
							mp_bDestroyingAlwaysAliveActors.f_Store(true);
							Queue.m_TimerActor->mp_Destroyed.f_Store(2);
							Queue.m_TimerActor.f_Clear();
							Queue.m_TimerActorRef.f_Clear();
						}

						if (!Queue.m_pIoLoop)
							continue;

						NSys::ICIoLoop *pLoop = Queue.m_pIoLoop;
						Queue.m_pIoLoop = nullptr;
						NSys::fg_DestroyIoLoop(pLoop);
					}
				}
			}
		;

		for (EPriority Priority = EPriority_Low; Priority < EPriority_Max; Priority = static_cast<EPriority>(Priority + 1))
		{
			mp_ExecutionPriority[Priority] = _ExecutionPriority[Priority];
			auto &Queues = mp_Queues[Priority];
			Queues.f_SetLen(nThreads);

			// Publish loop pointers before starting workers; readers rely on them being startup constants.
			{
#if DMibConfig_IoDebug_Enable
				smint nLoops = fg_GetSys()->f_GetEnvironmentVariable("MalterlibIoLoops").f_ToInt(smint(-1));
#else
				smint nLoops = -1;
#endif
				umint nLoopQueues = nLoops < 0 ? nThreads : fg_Min(umint(nLoops), nThreads);

				for (umint iQueue = 0; iQueue < nLoopQueues; ++iQueue)
				{
					NSys::ICIoLoop *pLoop = NSys::fg_CreateIoLoop();
					if (!pLoop)
						break; // This platform has no loops of its own

					auto &Queue = Queues[iQueue];
					Queue.m_pIoLoop = pLoop;
					Queue.m_pIoLoop->f_SetParkEvent(&Queue.m_Event);
					Queue.m_bIoLoopParksOnEvent = Queue.m_pIoLoop->f_ParksOnQueueEvent();
					mp_NumIoLoopQueues[Priority] = iQueue + 1;
				}
			}

			auto &nActors = (mp_NumActorsPerQueue[Priority] = NContainer::TCVector<CNumActorsPerQueue>(nThreads));
			mp_NumActorsPerQueueArray[Priority] = nActors.f_GetArray();

#if DMibConfig_Concurrency_LocalFirstScheduler
			{
				// A queue whose thread was never created counts as idle so distribution can expand the pool
				constexpr umint c_BitsPerChunk = sizeof(umint) * 8;
				auto &Masks = (mp_IdleQueueMasks[Priority] = NContainer::TCVector<CIdleQueueMask>((nThreads + c_BitsPerChunk - 1) / c_BitsPerChunk));
				umint nChunks = Masks.f_GetLen();
				for (umint iChunk = 0; iChunk < nChunks; ++iChunk)
				{
					umint nBitsInChunk = fg_Min(nThreads - iChunk * c_BitsPerChunk, c_BitsPerChunk);
					umint Mask = nBitsInChunk == c_BitsPerChunk ? ~umint(0) : ((umint(1) << nBitsInChunk) - 1);
					Masks[iChunk].m_Mask.f_Store(Mask, NAtomic::gc_MemoryOrder_Relaxed);
				}
			}
#endif

			for (umint iThread = 0; iThread < nThreads; ++iThread)
			{
				auto *pQueue = &Queues[iThread];
				pQueue->m_iQueue = iThread;
				pQueue->m_Priority = Priority;
			}
		}

		mp_ActorsOtherMask = fg_RoundPowerOfTwoUp(nThreads) - 1;
		mp_nActorsOther = NContainer::TCVector<CNumActorsOther>(mp_ActorsOtherMask + 1);

		for (auto &Queues : mp_Queues)
		{
			for (auto &Queue : Queues)
			{
				TCActorHolderSharedPointer<TCActorInternal<CTimerActorImpl>> pTimer = fg_Construct(this, nullptr, &Queue);
				auto ConstructionCleanup = g_OnScopeExit / [&]
					{
						if (pTimer)
							pTimer->mp_Destroyed.f_Store(2);
					}
				;
				Queue.m_TimerActor = f_ConstructFromInternalActor<CTimerActorImpl>(fg_Move(pTimer), fg_Construct<CTimerActorImpl>());
				ConstructionCleanup.f_Clear();
				Queue.m_TimerActorRef = Queue.m_TimerActor;
			}
		}

		LoopCleanup.f_Clear();

		// Signalling may start workers, so all loops and queues must exist first.
		for (auto &Queue : mp_Queues[EPriority_Normal])
			Queue.f_Signal(this);

		mp_DirectCallActor = f_ConstructActor(fg_Construct<CDirectCallActorImpl>());
		mp_ThisConcurrentActor = f_ConstructActor(fg_Construct<CThisConcurrentActorImpl>());
		mp_ThisConcurrentActorLowPrio = f_ConstructActor(fg_Construct<CThisConcurrentActorLowPrioImpl>());
		mp_ThisConcurrentActorHighCPU = f_ConstructActor(fg_Construct<CThisConcurrentActorHighCPUImpl>());
		mp_OtherConcurrentActor = f_ConstructActor(fg_Construct<COtherConcurrentActorImpl>());
		mp_OtherConcurrentActorLowPrio = f_ConstructActor(fg_Construct<COtherConcurrentActorLowPrioImpl>());
		mp_OtherConcurrentActorHighCPU = f_ConstructActor(fg_Construct<COtherConcurrentActorHighCPUImpl>());
		mp_DynamicConcurrentActor = f_ConstructActor(fg_Construct<CDynamicConcurrentActorImpl>());
		mp_DynamicConcurrentActorLowPrio = f_ConstructActor(fg_Construct<CDynamicConcurrentActorLowPrioImpl>());
		mp_DynamicConcurrentActorHighCPU = f_ConstructActor(fg_Construct<CDynamicConcurrentActorHighCPUImpl>());

		mp_DirectCallActorRef = mp_DirectCallActor;
		mp_ThisConcurrentActorRef = mp_ThisConcurrentActor;
		mp_ThisConcurrentActorLowPrioRef = mp_ThisConcurrentActorLowPrio;
		mp_ThisConcurrentActorHighCPURef = mp_ThisConcurrentActorHighCPU;
		mp_OtherConcurrentActorRef = mp_OtherConcurrentActor;
		mp_OtherConcurrentActorLowPrioRef = mp_OtherConcurrentActorLowPrio;
		mp_OtherConcurrentActorHighCPURef = mp_OtherConcurrentActorHighCPU;
		mp_DynamicConcurrentActorRef = mp_DynamicConcurrentActor;
		mp_DynamicConcurrentActorLowPrioRef = mp_DynamicConcurrentActorLowPrio;
		mp_DynamicConcurrentActorHighCPURef = mp_DynamicConcurrentActorHighCPU;
	}

#if DMibEnableSafeCheck > 0

	namespace
	{
		struct CCoroutineActor : public CActor
		{
			TCFuture<void> f_ReferenceCoroutine(uint32 _Reference);
		};

		TCFuture<void> CCoroutineActor::f_ReferenceCoroutine(uint32 _Reference)
		{
			co_return {};
		}
	}

#endif

	// Lazy construction can run on a worker of another manager, so the calls below must target this one.
	void CConcurrencyManager::f_Init()
	{
#if DMibEnableSafeCheck > 0
		// Initialize callstack locations for valid reference coroutines

		TCActor<CCoroutineActor> CoroutineActor = f_ConstructActor(fg_Construct<CCoroutineActor>());
		CoroutineActor.f_Bind<&CCoroutineActor::f_ReferenceCoroutine, EVirtualCall::mc_NotVirtual>(5).f_CallSync();

		(
			g_Dispatch(f_GetConcurrentActor()) / []() -> TCFuture<uint32>
			{
				co_return 0;
			}
		)
		.f_CallSync();
#endif
	}

	void CConcurrencyManager::f_Stop()
	{
		f_BlockOnDestroy();

#if DMibConfig_Concurrency_SchedulerStats
		if (mp_bShutdownLogging)
			fp_DumpSchedulerStats();
#endif

		mp_bStopped = true;

#if DMibConfig_Concurrency_LocalFirstScheduler
		// Stop cooperative distribution from targeting quitting threads; any handoff that races
		// this is drained by fProcessQueues below
		for (umint Prio = 0; Prio < EPriority_Max; ++Prio)
		{
			for (auto &MaskChunk : mp_IdleQueueMasks[Prio])
				MaskChunk.m_Mask.f_Store(0);
		}
#endif

		// Signal thread quit
		for (umint Prio = 0; Prio < EPriority_Max; ++Prio)
		{
			auto &Queue = mp_Queues[Prio];
			for (auto &Queue : Queue)
			{
				if (Queue.m_pThread)
				{
					Queue.m_pThread->f_Stop(false);
					Queue.m_Event.f_Signal();

					// A thread parked in a loop does not watch the event, so it would sit there
					// until something else happened to arrive
					if (Queue.m_pIoLoop)
						Queue.m_pIoLoop->f_Wake();
				}
			}
		}

		for (umint Prio = 0; Prio < EPriority_Max; ++Prio)
		{
			auto &Queue = mp_Queues[Prio];
			for (auto &Queue : Queue)
			{
				if (Queue.m_pThread)
				{
					Queue.m_pThread->f_Stop(true);
					Queue.m_pThread.f_Clear();
				}
			}
		}

		auto &ThreadLocal = fg_ConcurrencyThreadLocal();

		auto fProcessQueues = [&]()
			{
				bool bDoneSomething = true;
				while (bDoneSomething)
				{
					bDoneSomething = false;
					for (umint Prio = 0; Prio < EPriority_Max; ++Prio)
					{
						auto &Queue = mp_Queues[Prio];
						for (auto &Queue : Queue)
						{
							Queue.m_JobQueue.f_TransferThreadSafeQueue(Queue.m_JobQueueLocal);
							if (!Queue.m_JobQueueLocal.m_LocalQueue.f_GetFirst())
								continue;
							bDoneSomething = true;
							while (auto pEntry = Queue.m_JobQueueLocal.f_PopFirst())
								pEntry->f_Call(ThreadLocal);
						}
					}
				}
			}
		;

		fProcessQueues();

		// Finally delete the concurrent actor
		{
			DMibLock(mp_ConcurrentActorLock);
			for (umint Prio = EPriority_Low; Prio < EPriority_Max; ++Prio)
			{
				for (auto &Actor : mp_ConcurrentActors[Prio])
					Actor->fp_Terminate();
			}
			for (umint Prio = EPriority_Low; Prio < EPriority_Max; ++Prio)
				mp_ConcurrentActors[Prio].f_Clear();

			mp_nThreads = 0;
		}

		fProcessQueues();

		// Workers are joined and user actors destroyed; enabled loops have drained on their owners.
		// Unclaimed loops must have no registrations before their handles are destroyed.
		for (umint Prio = 0; Prio < EPriority_Max; ++Prio)
		{
			for (auto &Queue : mp_Queues[Prio])
			{
				if (!Queue.m_pIoLoop)
					continue;

				NSys::ICIoLoop *pLoop = Queue.m_pIoLoop;
				Queue.m_pIoLoop = nullptr;
				NSys::fg_DestroyIoLoop(pLoop);
			}
		}
	}

	CConcurrencyManager::~CConcurrencyManager()
	{
		if (!mp_bStopped)
			f_Stop();

		for (umint iPriority = 0; iPriority < EPriority_Max; ++iPriority)
		{
			for (auto &Queue : mp_Queues[iPriority])
			{
				(void)Queue;
				DMibCheck(Queue.m_pThread.f_IsEmpty());
				DMibCheck(Queue.m_JobQueue.f_IsEmpty(Queue.m_JobQueueLocal));
			}
		}
#if DMibConfig_Concurrency_DebugFutures
		if (m_bReportFutures)
		{
			auto &DebugFutures = NPrivate::fg_DebugFutures();
			DMibLock(DebugFutures.m_Lock);
			if (!DebugFutures.m_Futures.f_IsEmpty())
			{
				DMibTrace("Futures alive in ~CConcurrencyManager():{\n}", 0);
				for (auto &Future : DebugFutures.m_Futures)
				{
					DMibTrace("    TCFuture<{}>   RefCount {}{\n}", Future.m_FutureTypeName, Future.m_RefCount.f_Get());

#	if DMibConfig_RefCountDebugging
					[[maybe_unused]] umint iCallstack = 0;
					DMibLock(Future.m_RefCount.m_Debug->m_Lock);
					for (auto &Callstack : Future.m_RefCount.m_Debug->m_Callstacks)
					{
						DMibTrace("        Reference callstack {} {}\n", iCallstack, Callstack.m_CallstackLen);
						Callstack.f_Trace(12);
						++iCallstack;
					}
#	endif
				}
			}
			DMibFastCheck(DebugFutures.m_Futures.f_IsEmpty());
		}
#endif
	}

	CConcurrencyManager::CQueue::CQueue(CQueue &&_Other)
	{
		DMibFastCheck(false);
	}

	CConcurrencyManager::CQueue::CQueue()
	{
	}

	inline_never void CConcurrencyManager::CQueue::fp_CreateThread(CConcurrencyManager *_pThis)
	{
		DMibLock(_pThis->mp_ThreadCreateLock);
		if (m_pThread)
			return;

		NStr::CStr Name;
		EExecutionPriority ThreadPrio = _pThis->mp_ExecutionPriority[m_Priority];
		switch (m_Priority)
		{
		case EPriority_Low: Name = NStr::gc_Str<"LP">; break;
		case EPriority_NormalHighCPU: Name = NStr::gc_Str<"HC">; break;
		case EPriority_Normal: break;
		case EPriority_Max: DMibFastCheck(false); break;
		}

		m_pThread =
			(
				NThread::CThreadObjectNonTracked::fs_StartThread
				(
					[_pThis, this](NThread::CThreadObjectNonTracked *_pThread) -> aint
					{
						_pThis->fp_RunThread(*this, _pThread);
						return 0;
					}
					, NStr::CStrNonTracked::CFormat("Pool{} {}") << Name << m_iQueue
					, ThreadPrio
					, 2 * 1024 * 1024
				)
			)
		;
		m_bThreadCreated.f_Exchange(true);
	}

	inline_always void CConcurrencyManager::CQueue::f_Signal(CConcurrencyManager *_pThis)
	{
		DSchedulerStat(*this, m_nSignals);
		m_Event.f_Signal();

		// Event-parking loops wake through m_Event; other loops need an explicit wake. Loop pointers are startup constants.
		if (m_pIoLoop && !m_bIoLoopParksOnEvent) [[unlikely]]
			m_pIoLoop->f_Wake();

		if (!m_bThreadCreated.f_Load(NAtomic::gc_MemoryOrder_Relaxed)) [[unlikely]]
			fp_CreateThread(_pThis);
	}

	void CConcurrencyManager::f_SetExecutionPriority(EPriority _Priority, EExecutionPriority _ExecutionPriority)
	{
		mp_ExecutionPriority[_Priority] = _ExecutionPriority;

		bool bLoggedRefusal = false;

		for (auto &Queue : mp_Queues[_Priority])
		{
			// Unprivileged processes cannot raise thread priority on most systems, and the queues then keep the priority they have
			if (Queue.m_pThread && !Queue.m_pThread->f_TrySetPriority(_ExecutionPriority) && !bLoggedRefusal)
			{
				bLoggedRefusal = true;
				DMibLog(Info, "The OS refused the execution priority of the concurrency queue threads");
			}
		}
	}

	EExecutionPriority CConcurrencyManager::f_GetExecutionPriority(EPriority _Priority)
	{
		return mp_ExecutionPriority[_Priority];
	}

	void CConcurrencyManager::fp_DispatchOnCurrentThreadOrConcurrentFirst(EPriority _Priority, FActorQueueDispatchNoAlloc &&_fToQueue, CConcurrencyThreadLocal &_ThreadLocal)
	{
		if (_ThreadLocal.m_pThisQueue)
		{
			_ThreadLocal.m_pThisQueue->m_JobQueue.f_AddToQueueLocalFirst(fg_Move(_fToQueue), _ThreadLocal.m_pThisQueue->m_JobQueueLocal);
			return;
		}

		umint nActors = mp_nConcurrentActors.f_Load(NAtomic::gc_MemoryOrder_Acquire);
		if (!nActors)
			nActors = fp_InitConcurrentActors();

		if (_ThreadLocal.m_ConcurrentActorIndex[_Priority] >= nActors)
			_ThreadLocal.m_ConcurrentActorIndex[_Priority] = 0;
		auto &Queue = mp_Queues[_Priority].f_GetArray()[_ThreadLocal.m_ConcurrentActorIndex[_Priority]];
		++_ThreadLocal.m_ConcurrentActorIndex[_Priority];

		if (fp_AddToQueue(Queue, fg_Move(_fToQueue), _ThreadLocal))
			Queue.f_Signal(this);
	}

	void CConcurrencyManager::f_DispatchOnCurrentThreadOrConcurrentFirst(EPriority _Priority, FActorQueueDispatchNoAlloc &&_fToQueue)
	{
		fp_DispatchOnCurrentThreadOrConcurrentFirst(_Priority, fg_Move(_fToQueue), fg_ConcurrencyThreadLocal());
	}

	void CConcurrencyManager::fp_DispatchOnCurrentThreadOrConcurrent(EPriority _Priority, FActorQueueDispatchNoAlloc &&_fToQueue, CConcurrencyThreadLocal &_ThreadLocal)
	{
		if (_ThreadLocal.m_pThisQueue)
		{
			_ThreadLocal.m_pThisQueue->m_JobQueue.f_AddToQueueLocal(fg_Move(_fToQueue), _ThreadLocal.m_pThisQueue->m_JobQueueLocal);
			return;
		}

		umint nActors = mp_nConcurrentActors.f_Load(NAtomic::gc_MemoryOrder_Acquire);
		if (!nActors)
			nActors = fp_InitConcurrentActors();

		if (_ThreadLocal.m_ConcurrentActorIndex[_Priority] >= nActors)
			_ThreadLocal.m_ConcurrentActorIndex[_Priority] = 0;
		auto &Queue = mp_Queues[_Priority].f_GetArray()[_ThreadLocal.m_ConcurrentActorIndex[_Priority]];
		++_ThreadLocal.m_ConcurrentActorIndex[_Priority];

		if (fp_AddToQueue(Queue, fg_Move(_fToQueue), _ThreadLocal))
			Queue.f_Signal(this);
	}

	void CConcurrencyManager::f_DispatchOnCurrentThreadOrConcurrent(EPriority _Priority, FActorQueueDispatchNoAlloc &&_fToQueue)
	{
		fp_DispatchOnCurrentThreadOrConcurrent(_Priority, fg_Move(_fToQueue), fg_ConcurrencyThreadLocal());
	}

	void CConcurrencyManager::fp_QueueJob(EPriority _Priority, umint _iFixedQueue, umint _iLastQueue, FActorQueueDispatchNoAlloc &&_fToQueue, CConcurrencyThreadLocal &_ThreadLocal)
	{
		auto pQueueEntry = CConcurrentRunQueueNonVirtualNoAlloc::fs_QueueEntry(fg_Move(_fToQueue));
#if DMibConfig_Concurrency_LocalFirstScheduler && DMibConfig_Concurrency_LocalFirstDistribution
		pQueueEntry->m_bMigratable = _iFixedQueue >= mp_nThreads;
#endif

		umint iJobQueue;
		if (_iFixedQueue < mp_nThreads)
		{
			iJobQueue = _iFixedQueue;
			DSchedulerStat(mp_Queues[_Priority].f_GetArray()[iJobQueue], m_nFixedSelections);
		}
		else
		{
			do
			{
				umint iThisQueue = TCLimitsInt<umint>::mc_Max;
				if (auto pThisQueue = _ThreadLocal.m_pThisQueue)
				{
					iThisQueue = pThisQueue->m_iQueue;
					auto ThisQueuePriority = pThisQueue->m_Priority;
#if DMibConfig_Concurrency_LocalFirstScheduler
					bool bForceNonLocal = _ThreadLocal.m_bForceNonLocal;
#	if DMibConfig_Tests_Enable && !defined(DTests_PerfTests)
					// Keep the perturbation tests exercising cross-thread interleavings under local-first
					bForceNonLocal |= _ThreadLocal.m_bForceWakeUp;
#	endif
					if (bForceNonLocal) [[unlikely]]
					{
#	if DMibConfig_Concurrency_LocalFirstDistribution
						if (ThisQueuePriority == _Priority)
						{
							umint iIdleQueue = fp_ClaimIdleQueue(_Priority, iThisQueue);
							if (iIdleQueue != gc_InvalidQueue)
							{
								iJobQueue = iIdleQueue;
								DSchedulerStat(mp_Queues[_Priority].f_GetArray()[iJobQueue], m_nIdleClaims);
								break;
							}
						}
#	endif
						iJobQueue = iThisQueue;
						DSchedulerStat(*pThisQueue, m_nForcedNonLocalSelections);
						break;
					}

					if (ThisQueuePriority == _Priority)
					{
						iJobQueue = iThisQueue;
						DSchedulerStat(*pThisQueue, m_nCurrentThreadSelections);
						break;
					}
#else
					if (_ThreadLocal.m_bForceNonLocal) [[unlikely]]
					{
						iJobQueue = iThisQueue;
						DSchedulerStat(*pThisQueue, m_nForcedNonLocalSelections);
						break;
					}

					if ((ThisQueuePriority == _Priority) && pThisQueue->m_JobQueue.f_IsEmpty(pThisQueue->m_JobQueueLocal))
					{
						_Priority = ThisQueuePriority;
						iJobQueue = iThisQueue;
						DSchedulerStat(*pThisQueue, m_nCurrentThreadSelections);
						break;
					}
#endif
				}

				if (_ThreadLocal.m_pCurrentlyProcessingActorHolder && _ThreadLocal.m_bCurrentlyProcessingInActorHolder)
				{
					umint iCurrentQueue = _ThreadLocal.m_pCurrentlyProcessingActorHolder->mp_iFixedQueue;
					if (iCurrentQueue < mp_nThreads)
					{
						iJobQueue = iCurrentQueue;
						DSchedulerStat(mp_Queues[_Priority].f_GetArray()[iJobQueue], m_nFixedSelections);
						break;
					}
				}

#if !(DMibConfig_Concurrency_LocalFirstScheduler && DMibConfig_Concurrency_LocalFirstDistribution)
				if (_iLastQueue < mp_nThreads)
				{
					auto &Queue = mp_Queues[_Priority].f_GetArray()[_iLastQueue];
					if (Queue.m_JobQueue.f_AddToQueueIfEmpty(fg_Move(pQueueEntry)))
					{
						DSchedulerStat(Queue, m_nLastQueueSelections);
						DSchedulerStat(Queue, m_nAtomicEnqueues);

						umint Value = Queue.m_Working.f_FetchAdd(1);
						if (Value == 0)
							Queue.f_Signal(this);
						return;
					}
				}
#else
				if (_iLastQueue < mp_nThreads)
				{
					auto &Queue = mp_Queues[_Priority].f_GetArray()[_iLastQueue];
					DSchedulerStat(Queue, m_nLastQueueSelections);

					if (fp_AddToQueue(Queue, fg_Move(pQueueEntry), _ThreadLocal))
						Queue.f_Signal(this);
					return;
				}

				{
					umint iIdleQueue = fp_ClaimIdleQueue(_Priority, iThisQueue);
					if (iIdleQueue != gc_InvalidQueue)
					{
						iJobQueue = iIdleQueue;
						DSchedulerStat(mp_Queues[_Priority].f_GetArray()[iJobQueue], m_nIdleClaims);
						break;
					}
				}
#endif

				auto &iJobQueueNew = _ThreadLocal.m_JobQueueIndex[_Priority];
				if (iJobQueueNew == iThisQueue) // Don't queue new actors on the same queue
					++iJobQueueNew;
				if (iJobQueueNew >= mp_nThreads)
					iJobQueueNew = 0;
				iJobQueue = iJobQueueNew;
				++iJobQueueNew;
				DSchedulerStat(mp_Queues[_Priority].f_GetArray()[iJobQueue], m_nRoundRobinSelections);
			}
			while (false)
				;
		}

		auto &Queue = mp_Queues[_Priority].f_GetArray()[iJobQueue];
		if (fp_AddToQueue(Queue, fg_Move(pQueueEntry), _ThreadLocal))
			Queue.f_Signal(this);
	}

	static constexpr umint const gc_ProcessingMask = DMibBitTyped(sizeof(umint) * 8 - 1, umint);

	auto CConcurrencyManager::fp_AddToQueue
		(
			CQueue &_Queue
			, NStorage::TCUniquePointer<CConcurrentRunQueueEntry_FunctorNonVirtualNoAlloc> &&_pQueueEntry
			, CConcurrencyThreadLocal &_ThreadLocal
		)
		-> bool
	{
		if (_ThreadLocal.m_pThisQueue == &_Queue)
		{
			if (!_ThreadLocal.m_bForceNonLocal) [[likely]]
			{
				DSchedulerStat(_Queue, m_nLocalEnqueues);
				_Queue.m_JobQueue.f_AddToQueueLocal(fg_Move(_pQueueEntry), _Queue.m_JobQueueLocal);
#if DMibConfig_Concurrency_LocalFirstScheduler && DMibConfig_Concurrency_LocalFirstDistribution
				// A long enqueue burst never reaches a job boundary; offer the backlog to idle
				// cores once it exceeds twice the target size so parallelism isn't deferred until
				// the current job finishes
				if (_Queue.m_JobQueueLocal.m_nEntries >= DMibConfig_Concurrency_LocalQueueTargetSize * 2) [[unlikely]]
					fp_OfferExcessWork(_Queue, true);
#endif
				return false;
			}
		}
		DSchedulerStat(_Queue, m_nAtomicEnqueues);
		_Queue.m_JobQueue.f_AddToQueue(fg_Move(_pQueueEntry));

		umint Value = _Queue.m_Working.f_FetchAdd(1);
		return Value == 0;
	}

	bool CConcurrencyManager::fp_AddToQueue(CQueue &_Queue, FActorQueueDispatchNoAlloc &&_fFunctor, CConcurrencyThreadLocal &_ThreadLocal)
	{
		if (_ThreadLocal.m_pThisQueue == &_Queue)
		{
			if (!_ThreadLocal.m_bForceNonLocal) [[likely]]
			{
				DSchedulerStat(_Queue, m_nLocalEnqueues);
				_Queue.m_JobQueue.f_AddToQueueLocal(fg_Move(_fFunctor), _Queue.m_JobQueueLocal);
#if DMibConfig_Concurrency_LocalFirstScheduler && DMibConfig_Concurrency_LocalFirstDistribution
				// A long enqueue burst never reaches a job boundary; offer the backlog to idle
				// cores once it exceeds twice the target size so parallelism isn't deferred until
				// the current job finishes
				if (_Queue.m_JobQueueLocal.m_nEntries >= DMibConfig_Concurrency_LocalQueueTargetSize * 2) [[unlikely]]
					fp_OfferExcessWork(_Queue, true);
#endif
				return false;
			}
		}
		DSchedulerStat(_Queue, m_nAtomicEnqueues);
		_Queue.m_JobQueue.f_AddToQueue(fg_Move(_fFunctor));

		umint Value = _Queue.m_Working.f_FetchAdd(1);
		return Value == 0;
	}

	bool CConcurrencyManager::fp_CheckTimers(CQueue &_Queue)
	{
		if (!_Queue.m_bTimerWorkEnabled)
			return false;

		auto *pTimer = _Queue.m_TimerActorRef.f_Get();
		auto &Owner = pTimer->f_ConcurrencyManager();
		if (_Queue.m_TimerDeadline >= 0.0 && _Queue.m_TimerDeadline <= Owner.mp_TimerStopwatch.f_GetTime())
		{
			_Queue.m_TimerDeadline = -1.0;
			_Queue.m_TimerActorRef.f_Bind<&CTimerActor::fp_ProcessTimers>().f_DiscardResult();
			return true;
		}

		return false;
	}

	// Long job and mailbox drains must offer queued work and poll bound I/O without returning to the pool loop.
	// Short drains retain the batching threshold to avoid adding a wakeup to each exchange.
	void CConcurrencyManager::fp_DrainCheckpoint(CQueue &_Queue, umint _OfferTargetSize)
	{
		if (fp_CheckTimers(_Queue))
		{
			auto *pCurrent = fg_ConcurrencyThreadLocal().m_pCurrentlyProcessingActorHolder;
			if (pCurrent)
				pCurrent->f_Yield();
		}
#if DMibConfig_Concurrency_LocalFirstScheduler && DMibConfig_Concurrency_LocalFirstDistribution
		fp_OfferExcessWork(_Queue, true, _OfferTargetSize);
#else
		(void)_OfferTargetSize;
#endif

		if (_Queue.m_bIoLoopParkActive) [[unlikely]]
			_Queue.m_pIoLoop->f_PollAndDispatch();
	}

#if DMibConfig_Concurrency_LocalFirstScheduler
	static constexpr umint const gc_IdleMaskBitsPerChunk = sizeof(umint) * 8;

	umint CConcurrencyManager::fp_ClaimIdleQueue(EPriority _Priority, umint _iExclude)
	{
		auto &Masks = mp_IdleQueueMasks[_Priority];
		umint nChunks = Masks.f_GetLen();
		if (!nChunks)
			return gc_InvalidQueue;

		// Start scanning after the excluded queue so concurrent claimers spread across cores
		// instead of converging on the lowest indices
		umint iStart = _iExclude < mp_nThreads ? _iExclude + 1 : 0;
		umint iStartChunk = (iStart / gc_IdleMaskBitsPerChunk) % nChunks;
		umint StartBit = iStart % gc_IdleMaskBitsPerChunk;

		for (umint iPass = 0; iPass <= nChunks; ++iPass)
		{
			umint iChunk = (iStartChunk + iPass) % nChunks;
			auto &Chunk = Masks.f_GetArray()[iChunk].m_Mask;

			umint IgnoreMask = 0;
			if (iPass == 0 && StartBit)
				IgnoreMask = (umint(1) << StartBit) - 1;
			if (_iExclude / gc_IdleMaskBitsPerChunk == iChunk)
				IgnoreMask |= umint(1) << (_iExclude % gc_IdleMaskBitsPerChunk);

			while (true)
			{
				umint Mask = Chunk.f_Load(NAtomic::gc_MemoryOrder_Relaxed) & ~IgnoreMask;
				if (!Mask)
					break;

				umint Bit = Mask & (~Mask + 1);
				umint Previous = Chunk.f_FetchAnd(~Bit);
				if (Previous & Bit)
					return iChunk * gc_IdleMaskBitsPerChunk + umint(fg_GetLowestBitSetNoZero(Bit));
			}
		}

		return gc_InvalidQueue;
	}

	void CConcurrencyManager::fp_SetQueueIdle(CQueue &_Queue)
	{
		auto &Chunk = mp_IdleQueueMasks[_Queue.m_Priority].f_GetArray()[_Queue.m_iQueue / gc_IdleMaskBitsPerChunk].m_Mask;
		Chunk.f_FetchOr(umint(1) << (_Queue.m_iQueue % gc_IdleMaskBitsPerChunk));
	}

	void CConcurrencyManager::fp_ClearQueueIdle(CQueue &_Queue)
	{
		auto &Chunk = mp_IdleQueueMasks[_Queue.m_Priority].f_GetArray()[_Queue.m_iQueue / gc_IdleMaskBitsPerChunk].m_Mask;
		Chunk.f_FetchAnd(~(umint(1) << (_Queue.m_iQueue % gc_IdleMaskBitsPerChunk)));
	}

#	if DMibConfig_Concurrency_LocalFirstDistribution
	void CConcurrencyManager::fp_OfferExcessWork(CQueue &_Queue, bool _bTransfer, umint _TargetSize)
	{
		constexpr umint c_MaxChunkSize = DMibConfig_Concurrency_LocalQueueTargetSize;

		auto &LocalQueueData = _Queue.m_JobQueueLocal;

		// Include work still sitting on the atomic side in the backlog considered for distribution
		if (_bTransfer)
			_Queue.m_JobQueue.f_TransferThreadSafeQueue(LocalQueueData);

		// The in-drain offer (_TargetSize == 0) ships the whole backlog: jobs queued behind a
		// long drain are blocked for its entire duration, so a handful of large jobs must not
		// stay hoarded below the batching target. Spread them evenly across the currently idle
		// cores, down to one job per core; recipients that start their own long drains cascade
		// the remainder further
		umint nSpreadTargets = 1;
		if (_TargetSize == 0)
		{
			for (auto &MaskChunk : mp_IdleQueueMasks[_Queue.m_Priority])
				nSpreadTargets += fg_NumBitsSet(MaskChunk.m_Mask.f_Load(NAtomic::gc_MemoryOrder_Relaxed));
		}

		// Ship the excess above the target queue size in bounded chunks, splitting large
		// backlogs across several idle cores; every chunk goes to a claimed idle core so each
		// signal buys parallelism
		while (LocalQueueData.m_nEntries > _TargetSize)
		{
			auto *pNewest = LocalQueueData.m_LocalQueue.f_GetLast();
			if (!pNewest || !pNewest->m_bMigratable)
				return;

			// The migratable check above guarantees at least one entry ships, so a claimed idle
			// bit is never dropped without a signal
			umint iTarget = fp_ClaimIdleQueue(_Queue.m_Priority, _Queue.m_iQueue);
			if (iTarget == gc_InvalidQueue)
				return;

			if (nSpreadTargets > 1)
				--nSpreadTargets;

			// Pop the newest entries into a chain published with a single atomic splice; the
			// consumer's transfer reverses the chain, so the oldest shipped entry still runs first
			umint nExcess = LocalQueueData.m_nEntries - _TargetSize;
			umint nChunk = fg_Min((nExcess + nSpreadTargets - 1) / nSpreadTargets, c_MaxChunkSize);
			CConcurrentRunQueueEntry_FunctorNonVirtualNoAlloc *pChainFirst = nullptr;
			CConcurrentRunQueueEntry_FunctorNonVirtualNoAlloc *pChainLast = nullptr;
			umint nPopped = 0;
			while (nPopped < nChunk)
			{
				auto *pEntry = LocalQueueData.m_LocalQueue.f_GetLast();
				if (!pEntry || !pEntry->m_bMigratable)
					break;

				pEntry->m_Link.f_UnsafeUnlink();
				--LocalQueueData.m_nEntries;

				if (pChainLast)
					pChainLast->m_pNextQueued.f_Store(pEntry, NAtomic::gc_MemoryOrder_Relaxed);
				else
					pChainFirst = pEntry;
				pChainLast = pEntry;
				++nPopped;
			}

			auto &Target = mp_Queues[_Queue.m_Priority].f_GetArray()[iTarget];
			DSchedulerStatAdd(_Queue, m_nHandoffs, nPopped);
			DSchedulerStatAdd(Target, m_nAtomicEnqueues, nPopped);
			DSchedulerStat(Target, m_nIdleClaims);
			Target.m_JobQueue.f_AddChainToQueue(pChainFirst, pChainLast);

			umint Value = Target.m_Working.f_FetchAdd(nPopped);
			if (Value == 0)
				Target.f_Signal(this);
		}
	}
#	endif
#endif

	void CConcurrencyManager::fp_RunThread(CQueue &_Queue, NThread::CThreadObjectNonTracked *_pThread)
	{
#if DMibPPtrBits > 32
		{
			auto Checkout = fg_GetSys()->f_MemoryManager_Checkout();
			Checkout.f_TakeOwnership(); // Make each thread own it's memory manager
		}
#endif
		auto &ThreadLocal = fg_ConcurrencyThreadLocal();

		// Hoist the startup-constant pointer off the cache line dirtied by signallers.
		NSys::ICThreadIoLoop *pIoLoop = _Queue.m_pIoLoop;
		ThreadLocal.m_pThisQueue = &_Queue;
#if DMibPPtrBits > 32
		auto Checkout = fg_GetSys()->f_MemoryManager_Checkout();
#endif
		while (_pThread->f_GetState() != NThread::EThreadState_EventWantQuit)
		{
#if DMibConfig_Concurrency_LocalFirstScheduler
			fp_ClearQueueIdle(_Queue);
#endif
			fp_CheckTimers(_Queue);

#if DMibConfig_Concurrency_EagerArenaGC && DMibPPtrBits > 32
			// Collect the backlog that accumulated while this thread slept before it starts
			// allocating for new work
			Checkout.f_GarbageCollectLocalArenaIfPending();
			ThreadLocal.m_nRunsSinceGarbageCollect = 0;
#endif
#ifdef DDoWorkPolling
			NTime::CCyclesStopwatch Stopwatch;
			Stopwatch.f_Start();
#endif

			while (true)
			{
				bool bDoMore = true;
				while (bDoMore)
				{
					bDoMore = false;
					umint OriginalWorking = _Queue.m_Working.f_FetchOr(gc_ProcessingMask);
					if ((OriginalWorking & gc_ProcessingMask) == 0)
					{
						auto UnLock = fg_OnScopeExit
							(
								[&]
								{
									umint NewWorking = _Queue.m_Working.f_Exchange(0);
									if ((NewWorking & (~gc_ProcessingMask)) != OriginalWorking)
										bDoMore = true;
								}
							)
						;

						bool bDoneSomething = true;
						while (bDoneSomething)
						{
							bDoneSomething = false;
							if (_Queue.m_JobQueue.f_TransferThreadSafeQueue(_Queue.m_JobQueueLocal))
							{
								bDoneSomething = true;
#if DMibConfig_Concurrency_LocalFirstScheduler && DMibConfig_Concurrency_LocalFirstDistribution
								if (_Queue.m_JobQueueLocal.m_nEntries >= DMibConfig_Concurrency_LocalQueueTargetSize * 2)
									fp_OfferExcessWork(_Queue, false);
#endif
							}

							while (auto *pJob = _Queue.m_JobQueueLocal.f_PopFirst())
							{
#if DMibPPtrBits > 32
								if (!Checkout.f_IsCheckedOut())
									Checkout = fg_GetSys()->f_MemoryManager_Checkout();
#endif
								pJob->f_Call(ThreadLocal);

								// Pool jobs and actor messages share the same checkpoint tally.
								if ((++ThreadLocal.m_nProcessedEntries & 63) == 0)
									fp_DrainCheckpoint(_Queue, DMibConfig_Concurrency_LocalQueueTargetSize);
#if DMibConfig_Concurrency_LocalFirstScheduler && DMibConfig_Concurrency_LocalFirstDistribution
								else if (_Queue.m_JobQueueLocal.m_nEntries >= DMibConfig_Concurrency_LocalQueueTargetSize * 2)
									fp_OfferExcessWork(_Queue, true);
#endif

								bDoneSomething = true;
							}

							if (_Queue.m_bIoLoopParkActive) [[unlikely]]
							{
								if (pIoLoop->f_PollAndDispatch())
									bDoneSomething = true;
							}
						}
					}
				}

#if DMibPPtrBits > 32
#	if DMibConfig_Concurrency_EagerArenaGC && DMibConfig_Concurrency_EagerArenaGC != 3
				// Leave a clean arena behind before parking; the background cleanup thread rarely
				// wins the arena lock, so this is the last reliable collect until the next wake
				Checkout.f_GarbageCollectLocalArenaIfPending();
				ThreadLocal.m_nRunsSinceGarbageCollect = 0;
#	endif

				// Releasing the checkout registers the arena for the background cleanup thread,
				// which handles any still-pending cross-thread frees while this thread sleeps
				Checkout = NMemory::CMemoryManagerCheckout(nullptr);
#endif
#ifdef DDoWorkPolling
				if (Stopwatch.f_GetTime() > 0.000'035) // Loop for at least 35 µs before going to kernel
					break;
#else
				break;
#endif
			}
			if (fp_CheckTimers(_Queue))
				continue;

#if DMibConfig_Concurrency_LocalFirstScheduler
			fp_SetQueueIdle(_Queue);
#endif
			DSchedulerStat(_Queue, m_nSleeps);

			if (_Queue.m_bIoLoopParkActive) [[unlikely]]
			{
				if (_pThread->f_GetState() == NThread::EThreadState_EventWantQuit)
					break;

				if (_Queue.m_TimerDeadline < 0.0)
					pIoLoop->f_WaitAndDispatch();
				else
					pIoLoop->f_WaitAndDispatchTimeout(fg_Max(fp64(0.0), _Queue.m_TimerDeadline - mp_TimerStopwatch.f_GetTime()).f_Get());
			}
			else if (_Queue.m_TimerDeadline < 0.0)
				_Queue.m_Event.f_Wait();
			else
				_Queue.m_Event.f_WaitTimeout(fg_Max(fp64(0.0), _Queue.m_TimerDeadline - mp_TimerStopwatch.f_GetTime()));
		}

		// Drain to quiescence before the owner exits; multistage cancellation and deferred destruction need further iterations.
		if (_Queue.m_bIoLoopParkActive) [[unlikely]]
			pIoLoop->f_DrainForShutdown();
	}

	// One singleton at a time in reverse creation order, so a singleton that was created from another one
	// has finished its teardown before that one starts destroying. Static, as a coroutine that keeps a this
	// pointer across a suspension may only be called through the actor that owns it
	TCFuture<void> CConcurrencyManager::fsp_DestroySingletons(NContainer::TCVector<NStorage::TCUniquePointer<CSingleton>> _Singletons, NContainer::TCVector<umint> _CreationOrder)
	{
		for (auto &iSingleton : fg_Move(_CreationOrder).f_Reverse())
		{
			// Wrapped, as a teardown that fails must not leave the remaining singletons alive
			auto Result = co_await _Singletons[iSingleton]->f_Destroy().f_Wrap();

			if (!Result)
				DMibLog(Info, "Shutting down concurrency manager: A singleton failed to destroy: {}", Result.f_GetExceptionStr());

			_Singletons[iSingleton].f_Clear();
		}

		co_return {};
	}

	void CConcurrencyManager::fp_AddedActor()
	{
		DMibFastCheck(!mp_bFinishedDestroying);

		auto &ThreadLocal = fg_ConcurrencyThreadLocal();
		if (ThreadLocal.m_pThisQueue)
		{
			auto &Queue = *ThreadLocal.m_pThisQueue;
			mp_NumActorsPerQueueArray[Queue.m_Priority][Queue.m_iQueue].m_nActors.f_FetchAdd(1, NAtomic::gc_MemoryOrder_Relaxed);
			return;
		}

		mp_nActorsOther[(ThreadLocal.m_nActorsIndex & mp_ActorsOtherMask)].m_nActors.f_FetchAdd(1, NAtomic::gc_MemoryOrder_Relaxed);
	}

	void CConcurrencyManager::fp_RemovedActor()
	{
		auto &ThreadLocal = fg_ConcurrencyThreadLocal();
		if (ThreadLocal.m_pThisQueue)
		{
			auto &Queue = *ThreadLocal.m_pThisQueue;
			mp_NumActorsPerQueueArray[Queue.m_Priority][Queue.m_iQueue].m_nActors.f_FetchSub(1, NAtomic::gc_MemoryOrder_Release);
			return;
		}

		mp_nActorsOther[(ThreadLocal.m_nActorsIndex & mp_ActorsOtherMask)].m_nActors.f_FetchSub(1, NAtomic::gc_MemoryOrder_Release);
	}

	umint CConcurrencyManager::fp_NumActors()
	{
		smint nActorsSum = 0;
		for (auto &nActors : mp_nActorsOther)
			nActorsSum += nActors.m_nActors.f_Load();

		for (auto &nActorsPerQueue : mp_NumActorsPerQueue)
		{
			for (auto &nActors : nActorsPerQueue)
				nActorsSum += nActors.m_nActors.f_Load();
		}

		return nActorsSum;
	}

	void CConcurrencyManager::f_EnableShutdownLogging(bool _bEnabled)
	{
		mp_bShutdownLogging = _bEnabled;
	}

	CConcurrencyManager::CSingleton::~CSingleton()
	{
	}

	namespace NPrivate
	{
		// Allocating under the lock keeps one index per type even when several threads ask for it at once
		umint fg_AllocateSingletonIndex(NAtomic::TCAtomic<umint> &_Index)
		{
			static constinit NThread::CLowLevelLockAggregate s_Lock; // Constant initialized, as Windows builds compile without thread safe function local statics
			static constinit umint s_nSingletons = 0;

			DMibLock(s_Lock);

			umint Index = _Index.f_Load(NAtomic::gc_MemoryOrder_Relaxed);

			if (!Index)
			{
				Index = ++s_nSingletons; // The stored value is the index plus one
				_Index.f_Store(Index, NAtomic::gc_MemoryOrder_Relaxed);
			}

			return Index;
		}
	}

	void CConcurrencyManager::f_BlockOnDestroy()
	{
		if (mp_bDestroyed)
			return;
		fp_InitConcurrentActors(); // Make sure concurrent actors are created

		// Destroyed here so that a singleton is torn down while the actor system still runs, and so that
		// whatever outlives it is part of the wait for user actors below
		{
			NContainer::TCVector<NStorage::TCUniquePointer<CSingleton>> Singletons;
			NContainer::TCVector<umint> CreationOrder;

			{
				DMibLockTyped(NThread::CMutual, mp_SingletonLock);

				mp_bSingletonsDestroyed = true;
				Singletons = fg_Move(mp_Singletons);
				CreationOrder = fg_Move(mp_SingletonCreationOrder);
			}

			// On a concurrent actor, as this thread is not an actor and a coroutine has nothing to suspend
			// on here, and outside the lock, as a teardown can ask for the singleton lock. The destroys are
			// not waited for, so that the wait below, which keeps firing timeouts, is what drives them
			(
				g_Dispatch(f_GetConcurrentActor()) / [Singletons = fg_Move(Singletons), CreationOrder = fg_Move(CreationOrder)]() mutable
				{
					fsp_DestroySingletons(fg_Move(Singletons), fg_Move(CreationOrder)).f_DiscardResult();
				}
			)
			.f_DiscardResult();
		}

		auto fCallTimerActors = [this](void (CTimerActor:: *_fMember)())
			{
				TCFutureVector<void> Results;
				for (auto &Queues : mp_Queues)
				{
					for (auto &Queue : Queues)
					{
						if (Queue.m_bThreadCreated.f_Load())
							Queue.m_TimerActorRef(_fMember) > Results;
					}
				}
				fg_AllDone(Results).f_CallSync();
			}
		;

		mp_bDestroyed = true;

		NTime::CStopwatch FireTimersStopwatch{true};
		NTime::CStopwatch TimerCheckStopwatch{true};
#if DMibConfig_Concurrency_DebugBlockDestroy
		NTime::CStopwatch DebugBlockDestroyStopwatch{true};
#endif

		static constexpr umint c_nShutdownYields = 4000;
		umint nTimerActors = mp_nThreads * EPriority_Max;

		static constexpr umint c_nDirectDeleteActors
			= sizeof(mp_DirectCallActor) / sizeof(mp_DirectCallActor) // NOLINT
			+ sizeof(mp_ThisConcurrentActor) / sizeof(mp_ThisConcurrentActor) // NOLINT
			+ sizeof(mp_ThisConcurrentActorLowPrio) / sizeof(mp_ThisConcurrentActorLowPrio) // NOLINT
			+ sizeof(mp_ThisConcurrentActorHighCPU) / sizeof(mp_ThisConcurrentActorHighCPU) // NOLINT
			+ sizeof(mp_OtherConcurrentActor) / sizeof(mp_OtherConcurrentActor) // NOLINT
			+ sizeof(mp_OtherConcurrentActorLowPrio) / sizeof(mp_OtherConcurrentActorLowPrio) // NOLINT
			+ sizeof(mp_OtherConcurrentActorHighCPU) / sizeof(mp_OtherConcurrentActorHighCPU) // NOLINT
			+ sizeof(mp_DynamicConcurrentActor) / sizeof(mp_DynamicConcurrentActor) // NOLINT
			+ sizeof(mp_DynamicConcurrentActorLowPrio) / sizeof(mp_DynamicConcurrentActorLowPrio) // NOLINT
			+ sizeof(mp_DynamicConcurrentActorHighCPU) / sizeof(mp_DynamicConcurrentActorHighCPU) // NOLINT
		;

		if (mp_bShutdownLogging)
			DMibLog(Info, "Shutting down concurrency manager: Waiting for actors to dissapear");

#if DMibConfig_Concurrency_DebugBlockDestroy
		bool bAborted = false;
#endif
		{
			// Disregard concurrent actors, timer actor and direct delete actors from destroy
			auto fHasUserActors = [&]
				{
					DMibLock(mp_BlockingActorsLock);
					umint nExpectedActors
						= mp_ConcurrentActors[EPriority_Normal].f_GetLen()
						+ mp_ConcurrentActors[EPriority_NormalHighCPU].f_GetLen()
						+ mp_ConcurrentActors[EPriority_Low].f_GetLen()
						+ nTimerActors
						+ c_nDirectDeleteActors
						+ mp_nBlockingActors
					;

					return fp_NumActors() > nExpectedActors;
				}
			;
#if DMibConfig_Concurrency_DebugBlockDestroy
			static bool volatile s_bAbortLoop = false;
#endif
			fCallTimerActors(&CTimerActor::f_FireAtExit);

			bool bLoggedLongTimeShutdown = false;

			// Yield before sleeping to keep short shutdown waits responsive; prolonged waits eventually sleep.
			NThread::CThreadSpinWaiter SpinWaiter(c_nShutdownYields);

			while (fHasUserActors())
			{
				if (TimerCheckStopwatch.f_GetTime() > 0.010)
				{
					if (FireTimersStopwatch.f_GetTime() > 10.0)
					{
						fCallTimerActors(&CTimerActor::f_FireAllTimeouts);
						if (mp_bShutdownLogging && !bLoggedLongTimeShutdown)
						{
							bLoggedLongTimeShutdown = true;
							DMibLog(Info, "Shutting down concurrency manager: Shutdown is taking a long time, firing all timeouts", bLoggedLongTimeShutdown);
						}
						FireTimersStopwatch.f_Start();
					}
					else
						fCallTimerActors(&CTimerActor::f_FireAtExit);
					TimerCheckStopwatch.f_Start();
				}

				SpinWaiter.f_Wait();
#if DMibConfig_Concurrency_DebugBlockDestroy
				if (DebugBlockDestroyStopwatch.f_GetTime() > 10.0)
				{
					DMibTrace("Shutting down of actors is taking a long time. Waiting for actors:{\n}", 0);
					{
						DMibLock(mp_ActorListLock);
						for (auto &Actor : this->mp_Actors)
						{
							if
							(
								Actor.m_ActorTypeName.f_Find("NMib::NConcurrency::CConcurrentActorImpl") >= 0
								|| Actor.m_ActorTypeName.f_Find("NMib::NConcurrency::CConcurrentActorLowPrioImpl") >= 0
								|| Actor.m_ActorTypeName.f_Find("NMib::NConcurrency::CConcurrentActorHighCPUImpl") >= 0
								|| Actor.m_ActorTypeName.f_Find("NMib::NConcurrency::CTimerActor") >= 0
								|| Actor.m_ActorTypeName.f_Find("NMib::NConcurrency::CDirectCallActorImpl") >= 0
								|| Actor.m_ActorTypeName.f_Find("NMib::NConcurrency::CThisConcurrentActorImpl") >= 0
								|| Actor.m_ActorTypeName.f_Find("NMib::NConcurrency::CThisConcurrentActorLowPrioImpl") >= 0
								|| Actor.m_ActorTypeName.f_Find("NMib::NConcurrency::CThisConcurrentActorHighCPUImpl") >= 0
								|| Actor.m_ActorTypeName.f_Find("NMib::NConcurrency::COtherConcurrentActorImpl") >= 0
								|| Actor.m_ActorTypeName.f_Find("NMib::NConcurrency::COtherConcurrentActorLowPrioImpl") >= 0
								|| Actor.m_ActorTypeName.f_Find("NMib::NConcurrency::COtherConcurrentActorHighCPUImpl") >= 0
								|| Actor.m_ActorTypeName.f_Find("NMib::NConcurrency::CDynamicConcurrentActorImpl") >= 0
								|| Actor.m_ActorTypeName.f_Find("NMib::NConcurrency::CDynamicConcurrentActorLowPrioImpl") >= 0
								|| Actor.m_ActorTypeName.f_Find("NMib::NConcurrency::CDynamicConcurrentActorHighCPUImpl") >= 0
								|| Actor.m_ActorTypeName.f_Find("NMib::NConcurrency::CBlockingActor") >= 0
							)
							{
								continue;
							}

							DMibTrace
								(
									"    {}   Destroyed {}   RefCount {}   WeakCount {}{\n}"
									, Actor.m_ActorTypeName
									, Actor.mp_Destroyed.f_Load()
									, Actor.m_RefCount.f_Get()
									, Actor.m_RefCount.f_WeakGet()
								)
							;

#	if DMibConfig_RefCountDebugging
							[[maybe_unused]] umint iCallstack = 0;
							DMibLock(Actor.m_RefCount.m_Debug->m_Lock);
							for (auto &Callstack : Actor.m_RefCount.m_Debug->m_Callstacks)
							{
								DMibTrace("        Reference callstack {} {}\n", iCallstack, Callstack.m_CallstackLen);
								Callstack.f_Trace(12);
								++iCallstack;
							}
							iCallstack = 0;
							for (auto &Callstack : Actor.m_RefCount.m_Debug->m_WeakCallstacks)
							{
								DMibTrace("        Weak reference callstack {} {}\n", iCallstack, Callstack.m_CallstackLen);
								Callstack.f_Trace(12);
								++iCallstack;
							}
#	endif
						}
					}

#	if DMibConfig_Concurrency_DebugFutures
					if (m_bReportFutures)
					{
						auto &DebugFutures = NPrivate::fg_DebugFutures();
						DMibLock(DebugFutures.m_Lock);
						if (!DebugFutures.m_Futures.f_IsEmpty())
						{
							DMibTrace("Futures alive:{\n}", 0);
							for (auto &Future : DebugFutures.m_Futures)
							{
								DMibTrace("    TCFuture<{}>   RefCount {}{\n}", Future.m_FutureTypeName, Future.m_RefCount.f_Get());

#		if DMibConfig_RefCountDebugging
								[[maybe_unused]] umint iCallstack = 0;
								DMibLock(Future.m_RefCount.m_Debug->m_Lock);
								for (auto &Callstack : Future.m_RefCount.m_Debug->m_Callstacks)
								{
									DMibTrace("        Reference callstack {} {}\n", iCallstack, Callstack.m_CallstackLen);
									Callstack.f_Trace(12);
									++iCallstack;
								}
#		endif
							}
						}
					}
#	endif
					DebugBlockDestroyStopwatch.f_Start();
				}
				if (s_bAbortLoop)
				{
					bAborted = true;
					break;
				}
#endif
			}
		}

#if DMibConfig_Concurrency_DebugBlockDestroy
		if (bAborted)
			return;
#endif

		auto fDestroyFreeBlockingActors = [&]()
			{
				DMibLock(mp_BlockingActorsLock);
				NContainer::TCVector<umint> ToRemove;
				for (auto &pActor : mp_BlockingActors)
				{
					if (pActor->m_Link.f_IsInList())
						ToRemove.f_Insert(&pActor - mp_BlockingActors.f_GetArray());
				}

				for (auto &iRemove : ToRemove.f_Reverse())
				{
					mp_BlockingActors.f_Remove(iRemove);
					--mp_nBlockingActors;
				}
			}
		;

		fDestroyFreeBlockingActors();

		auto fWaitForAllDone = [&]()
			{
				for (bool bAllDone = false; !bAllDone;)
				{
					TCFutureVector<bool> ConcurrentActorSyncs;
					for (auto &Queues : mp_Queues)
					{
						for (auto &Queue : Queues)
						{
							if (!Queue.m_TimerActor || !Queue.m_bThreadCreated.f_Load())
								continue;

							g_Dispatch(Queue.m_TimerActorRef) / []() -> bool
								{
									auto pInternalActor = fg_GetActorInternal(fg_CurrentActor());
									return pInternalActor->mp_ConcurrentRunQueue.f_OneOrLessInQueue(pInternalActor->mp_ConcurrentRunQueueLocal);
								}
								> ConcurrentActorSyncs
							;
						}
					}

					{
						DMibLock(mp_ThreadCreateLock);
						for (umint Prio = EPriority_Low; Prio < EPriority_Max; ++Prio)
						{
							for (auto &Actor : mp_ConcurrentActors[Prio])
							{
								DMibFastCheck(Actor->mp_iFixedQueue != gc_InvalidQueue);
								if (!mp_Queues[Prio][Actor->mp_iFixedQueue].m_bThreadCreated.f_Load())
									continue;

								g_Dispatch(Actor) / []() -> bool
									{
										auto pInternalActor = fg_GetActorInternal(fg_CurrentActor());
										return pInternalActor->mp_ConcurrentRunQueue.f_OneOrLessInQueue(pInternalActor->mp_ConcurrentRunQueueLocal);
									}
									> ConcurrentActorSyncs
								;
							}
						}
					}

					auto Done = fg_AllDoneWrapped(ConcurrentActorSyncs).f_CallSync();
					bAllDone = true;
					for (auto &Done : Done)
					{
						if (Done && !*Done)
						{
							bAllDone = false;
							break;
						}
					}
				}
			}
		;

		if (mp_bShutdownLogging)
			DMibLog(Info, "Shutting down concurrency manager: Waiting for built in actors to exit");
		fWaitForAllDone();

		// Blocking actors can still depend on timers while releasing their checkouts.
		{
			umint nExpectedActors
				= mp_ConcurrentActors[EPriority_Normal].f_GetLen()
				+ mp_ConcurrentActors[EPriority_NormalHighCPU].f_GetLen()
				+ mp_ConcurrentActors[EPriority_Low].f_GetLen()
				+ nTimerActors
				+ c_nDirectDeleteActors
			;
			TimerCheckStopwatch.f_Start();
			{
				bool bLoggedBlockingActorShutdown = false;
				NThread::CThreadSpinWaiter SpinWaiter(c_nShutdownYields);
				while (fp_NumActors() > nExpectedActors)
				{
					fDestroyFreeBlockingActors();
					SpinWaiter.f_Wait();
					if (TimerCheckStopwatch.f_GetTime() > 10.0)
					{
						if (mp_bShutdownLogging && !bLoggedBlockingActorShutdown)
						{
							bLoggedBlockingActorShutdown = true;
							DMibLog(Info, "Shutting down concurrency manager: Waiting for blocking actor checkouts to be released");
						}
#if DMibConfig_Concurrency_DebugBlockDestroy
						DMibLock(mp_BlockingActorsLock);
						for (auto &pActor : mp_BlockingActors)
						{
							if (!pActor->m_Link.f_IsInList())
							{
								DMibTrace("Blocking actor still checked out:{\n}", 0);
								DMibLock(pActor->m_CheckoutCallstackLock);
								pActor->m_CheckoutCallstack.f_Trace(8);
							}
						}
#endif
						TimerCheckStopwatch.f_Start();
					}
				}
			}
		}

		if (mp_bShutdownLogging)
			DMibLog(Info, "Shutting down concurrency manager: Waiting for blocking actors to exit");
		fWaitForAllDone(); // Sync up to make sure nothing is still waiting to process on actors

		// Callback destruction can dispatch to concurrent actors, so release pending callbacks while those actors are alive.
		fCallTimerActors(&CTimerActor::fp_PrepareShutdown);
		fWaitForAllDone();

		mp_bFinishedDestroying = true;

		mp_bDestroyingAlwaysAliveActors = true;
		auto Cleanup = g_OnScopeExit / [&]
			{
				mp_bDestroyingAlwaysAliveActors = false;
			}
		;

		// Delete the concurrent actors
		{
			TCFutureVector<void> Destroys;
			{
				DMibLock(mp_ConcurrentActorLock);
				for (umint Prio = EPriority_Low; Prio < EPriority_Max; ++Prio)
				{
					for (auto &Actor : mp_ConcurrentActors[Prio])
					{
						DMibFastCheck(Actor->mp_iFixedQueue != gc_InvalidQueue);
						DMibLock(mp_ThreadCreateLock);
						if (!mp_Queues[Prio][Actor->mp_iFixedQueue].m_bThreadCreated.f_Load())
							fg_Move(Actor).fp_DestroyUnused() > Destroys;
						else
							fg_Move(Actor).f_Destroy() > Destroys;
					}
				}

				for (umint Prio = EPriority_Low; Prio < EPriority_Max; ++Prio)
					mp_ConcurrentActors[Prio].f_Clear();
			}
			fg_AllDoneWrapped(Destroys).f_CallSync();

			NThread::CThreadSpinWaiter SpinWaiter(c_nShutdownYields);
			while (fp_NumActors() > c_nDirectDeleteActors + nTimerActors)
				SpinWaiter.f_Wait();
		}

		// Concurrent-actor destruction can still use timers; their queues have now drained.
		{
			TCFutureVector<void> Results;
			for (auto &Queues : mp_Queues)
			{
				for (auto &Queue : Queues)
				{
					DMibLock(mp_ThreadCreateLock);
					if (Queue.m_bThreadCreated.f_Load())
						fg_Move(Queue.m_TimerActor).f_Destroy() > Results;
					else
					{
						Queue.m_bTimerWorkEnabled = false;
						fg_Move(Queue.m_TimerActor).fp_DestroyUnused() > Results;
					}
				}
			}
			fg_AllDoneWrapped(Results).f_CallSync();
			for (auto &Queues : mp_Queues)
			{
				for (auto &Queue : Queues)
				{
					Queue.m_TimerActor.f_Clear();
					Queue.m_TimerActorRef.f_Clear();
				}
			}
		}

		mp_nThreads = 0;
		{
			NThread::CThreadSpinWaiter SpinWaiter(c_nShutdownYields);
			while (fp_NumActors() > c_nDirectDeleteActors)
				SpinWaiter.f_Wait();
		}

		// Finally delete the direct call actor

		{
			mp_ThisConcurrentActor->fp_Terminate();
			mp_ThisConcurrentActor.f_Clear();
			mp_ThisConcurrentActorLowPrio->fp_Terminate();
			mp_ThisConcurrentActorLowPrio.f_Clear();
			mp_ThisConcurrentActorHighCPU->fp_Terminate();
			mp_ThisConcurrentActorHighCPU.f_Clear();
			mp_OtherConcurrentActor->fp_Terminate();
			mp_OtherConcurrentActor.f_Clear();
			mp_OtherConcurrentActorLowPrio->fp_Terminate();
			mp_OtherConcurrentActorLowPrio.f_Clear();
			mp_OtherConcurrentActorHighCPU->fp_Terminate();
			mp_OtherConcurrentActorHighCPU.f_Clear();
			mp_DynamicConcurrentActor->fp_Terminate();
			mp_DynamicConcurrentActor.f_Clear();
			mp_DynamicConcurrentActorLowPrio->fp_Terminate();
			mp_DynamicConcurrentActorLowPrio.f_Clear();
			mp_DynamicConcurrentActorHighCPU->fp_Terminate();
			mp_DynamicConcurrentActorHighCPU.f_Clear();
			mp_DirectCallActor->fp_Terminate();
			mp_DirectCallActor.f_Clear();
		}

		if (mp_bShutdownLogging)
			DMibLog(Info, "Shutting down concurrency manager: Waiting for low level actors to disappear");

		NThread::CThreadSpinWaiter SpinWaiter(c_nShutdownYields);
		while (fp_NumActors() > 0)
			SpinWaiter.f_Wait();

		if (mp_bShutdownLogging)
			DMibLog(Info, "Shutting down concurrency manager: Done");
	}

	bool CConcurrencyManager::f_DestroyingAlwaysAliveActors() const
	{
		return mp_bDestroyingAlwaysAliveActors.f_Load();
	}

	umint CConcurrencyManager::f_GetConcurrency() const
	{
		return mp_nThreads;
	}

	umint CConcurrencyManager::f_GetQueue() const
	{
		auto &ThreadLocal = fg_ConcurrencyThreadLocal();
		if (ThreadLocal.m_pThisQueue)
			return ThreadLocal.m_pThisQueue->m_iQueue;

		return TCLimitsInt<umint>::mc_Max;
	}

	// Returns EPriority_Max outside this manager's pool; f_GetQueue gives the index within the priority.
	EPriority CConcurrencyManager::f_GetQueuePriority() const
	{
		auto &ThreadLocal = fg_ConcurrencyThreadLocal();
		if (ThreadLocal.m_pThisQueue)
			return ThreadLocal.m_pThisQueue->m_Priority;

		return EPriority_Max;
	}

	umint CConcurrencyManager::f_GetNumQueues(EPriority _Priority) const
	{
		return mp_Queues[_Priority].f_GetLen();
	}

	void CConcurrencyManager::f_DispatchToQueue(EPriority _Priority, umint _iQueue, FActorQueueDispatchNoAlloc &&_fToQueue)
	{
		DMibSafeCheck(_iQueue < mp_Queues[_Priority].f_GetLen(), "Dispatching to a pool queue that does not exist");

		auto &ThreadLocal = fg_ConcurrencyThreadLocal();
		auto &Queue = mp_Queues[_Priority].f_GetArray()[_iQueue];

		if (fp_AddToQueue(Queue, fg_Move(_fToQueue), ThreadLocal))
			Queue.f_Signal(this);
	}

	// Only the queue's owner may claim its loop and change its park state; enable requests are dispatched to that queue.
	void CConcurrencyManager::f_EnableQueueIoLoop(EPriority _Priority, umint _iQueue)
	{
		_Priority = f_ClampPriority(_Priority);
		DMibSafeCheck(mp_Queues[_Priority][_iQueue].m_pIoLoop, "Enabling a queue that has no io loop");

		f_DispatchToQueue
			(
				_Priority
				, _iQueue
				, [pTargetQueue = &mp_Queues[_Priority].f_GetArray()[_iQueue]](CConcurrencyThreadLocal &_ThreadLocal)
				{
					// Stop may drain this message on another thread; only the target queue's owner may claim the loop.
					if (_ThreadLocal.m_pThisQueue != pTargetQueue)
						return;

					auto &Queue = *pTargetQueue;
					if (Queue.m_bIoLoopParkActive)
						return;

					Queue.m_pIoLoop->f_SetOwnerThreadToCurrent();
					Queue.m_bIoLoopParkActive = true;
				}
			)
		;
	}

	NSys::ICIoLoop *CConcurrencyManager::f_GetQueueIoLoop(EPriority _Priority, umint _iQueue) const
	{
		return mp_Queues[_Priority][_iQueue].m_pIoLoop;
	}

	// Distributes bindings across this priority's loop-owning queues. Empty if loops are unavailable or disabled.
	auto CConcurrencyManager::f_PickIoLoopBinding(EPriority _Priority) -> CIoLoopBinding
	{
		_Priority = f_ClampPriority(_Priority);
		umint nLoopQueues = mp_NumIoLoopQueues[_Priority];
		if (!nLoopQueues)
			return CIoLoopBinding();

		// Bindings can precede their enable messages because loop-bound sockets deregister asynchronously.
		if (!mp_IoLoopsEnabled[_Priority].f_Load(NAtomic::gc_MemoryOrder_Relaxed) && !mp_IoLoopsEnabled[_Priority].f_Exchange(true, NAtomic::gc_MemoryOrder_AcquireRelease))
		{
			for (umint iQueue = 0; iQueue < nLoopQueues; ++iQueue)
				f_EnableQueueIoLoop(_Priority, iQueue);
		}

		umint iQueue = mp_NextIoLoopBinding[_Priority].f_FetchAdd(1, NAtomic::gc_MemoryOrder_Relaxed) % nLoopQueues;

		return CIoLoopBinding{.m_pLoop = mp_Queues[_Priority][iQueue].m_pIoLoop, .m_iQueue = iQueue, .m_Priority = _Priority};
	}

	CIoLoopBinding::operator bool () const
	{
		return m_pLoop != nullptr;
	}

	CIoLoopCreateScope::CIoLoopCreateScope(CIoLoopBinding const &_Binding)
	{
		if (!_Binding.m_pLoop)
			return;

		mp_pPreviousLoop = NSys::fg_GetThreadIoLoop();
		NSys::fg_SetThreadIoLoop(_Binding.m_pLoop);
		mp_bSet = true;
	}

	CIoLoopCreateScope::~CIoLoopCreateScope()
	{
		if (mp_bSet)
			NSys::fg_SetThreadIoLoop(mp_pPreviousLoop);
	}

	NSys::ICIoLoop *CConcurrencyManager::f_GetThreadIoLoop()
	{
		auto &ThreadLocal = fg_ConcurrencyThreadLocal();
		if (!ThreadLocal.m_pThisQueue || !ThreadLocal.m_pThisQueue->m_bIoLoopParkActive)
			return nullptr;

		return ThreadLocal.m_pThisQueue->m_pIoLoop;
	}

#if DMibConfig_Concurrency_SchedulerStats
	auto CConcurrencyManager::f_GetSchedulerStats(EPriority _Priority) -> CSchedulerStats
	{
		CSchedulerStats Stats;
		for (auto &Queue : mp_Queues[_Priority])
		{
			auto &QueueStats = Queue.m_SchedulerStats;
			Stats.m_nSignals += QueueStats.m_nSignals.f_Load(NAtomic::gc_MemoryOrder_Relaxed);
			Stats.m_nSleeps += QueueStats.m_nSleeps.f_Load(NAtomic::gc_MemoryOrder_Relaxed);
			Stats.m_nLocalEnqueues += QueueStats.m_nLocalEnqueues.f_Load(NAtomic::gc_MemoryOrder_Relaxed);
			Stats.m_nAtomicEnqueues += QueueStats.m_nAtomicEnqueues.f_Load(NAtomic::gc_MemoryOrder_Relaxed);
			Stats.m_nCurrentThreadSelections += QueueStats.m_nCurrentThreadSelections.f_Load(NAtomic::gc_MemoryOrder_Relaxed);
			Stats.m_nFixedSelections += QueueStats.m_nFixedSelections.f_Load(NAtomic::gc_MemoryOrder_Relaxed);
			Stats.m_nForcedNonLocalSelections += QueueStats.m_nForcedNonLocalSelections.f_Load(NAtomic::gc_MemoryOrder_Relaxed);
			Stats.m_nLastQueueSelections += QueueStats.m_nLastQueueSelections.f_Load(NAtomic::gc_MemoryOrder_Relaxed);
			Stats.m_nRoundRobinSelections += QueueStats.m_nRoundRobinSelections.f_Load(NAtomic::gc_MemoryOrder_Relaxed);
			Stats.m_nHandoffs += QueueStats.m_nHandoffs.f_Load(NAtomic::gc_MemoryOrder_Relaxed);
			Stats.m_nIdleClaims += QueueStats.m_nIdleClaims.f_Load(NAtomic::gc_MemoryOrder_Relaxed);
			Stats.m_nRunProcess += QueueStats.m_nRunProcess.f_Load(NAtomic::gc_MemoryOrder_Relaxed);
			Stats.m_nEntriesDrained += QueueStats.m_nEntriesDrained.f_Load(NAtomic::gc_MemoryOrder_Relaxed);
			Stats.m_nLongDrains += QueueStats.m_nLongDrains.f_Load(NAtomic::gc_MemoryOrder_Relaxed);
			Stats.m_nGarbageCollectCalls += QueueStats.m_nGarbageCollectCalls.f_Load(NAtomic::gc_MemoryOrder_Relaxed);
			Stats.m_nGarbageCollects += QueueStats.m_nGarbageCollects.f_Load(NAtomic::gc_MemoryOrder_Relaxed);
		}

		return Stats;
	}

	auto CConcurrencyManager::f_GetSchedulerStats() -> CSchedulerStats
	{
		CSchedulerStats Stats;
		for (umint Priority = EPriority_Low; Priority < EPriority_Max; ++Priority)
		{
			CSchedulerStats PriorityStats = f_GetSchedulerStats(static_cast<EPriority>(Priority));
			Stats.m_nSignals += PriorityStats.m_nSignals;
			Stats.m_nSleeps += PriorityStats.m_nSleeps;
			Stats.m_nLocalEnqueues += PriorityStats.m_nLocalEnqueues;
			Stats.m_nAtomicEnqueues += PriorityStats.m_nAtomicEnqueues;
			Stats.m_nCurrentThreadSelections += PriorityStats.m_nCurrentThreadSelections;
			Stats.m_nFixedSelections += PriorityStats.m_nFixedSelections;
			Stats.m_nForcedNonLocalSelections += PriorityStats.m_nForcedNonLocalSelections;
			Stats.m_nLastQueueSelections += PriorityStats.m_nLastQueueSelections;
			Stats.m_nRoundRobinSelections += PriorityStats.m_nRoundRobinSelections;
			Stats.m_nHandoffs += PriorityStats.m_nHandoffs;
			Stats.m_nIdleClaims += PriorityStats.m_nIdleClaims;
			Stats.m_nRunProcess += PriorityStats.m_nRunProcess;
			Stats.m_nEntriesDrained += PriorityStats.m_nEntriesDrained;
			Stats.m_nLongDrains += PriorityStats.m_nLongDrains;
			Stats.m_nGarbageCollectCalls += PriorityStats.m_nGarbageCollectCalls;
			Stats.m_nGarbageCollects += PriorityStats.m_nGarbageCollects;
		}

		return Stats;
	}

	void CConcurrencyManager::f_ResetSchedulerStats()
	{
		for (umint Priority = EPriority_Low; Priority < EPriority_Max; ++Priority)
		{
			for (auto &Queue : mp_Queues[Priority])
			{
				auto &QueueStats = Queue.m_SchedulerStats;
				QueueStats.m_nSignals.f_Store(0, NAtomic::gc_MemoryOrder_Relaxed);
				QueueStats.m_nSleeps.f_Store(0, NAtomic::gc_MemoryOrder_Relaxed);
				QueueStats.m_nLocalEnqueues.f_Store(0, NAtomic::gc_MemoryOrder_Relaxed);
				QueueStats.m_nAtomicEnqueues.f_Store(0, NAtomic::gc_MemoryOrder_Relaxed);
				QueueStats.m_nCurrentThreadSelections.f_Store(0, NAtomic::gc_MemoryOrder_Relaxed);
				QueueStats.m_nFixedSelections.f_Store(0, NAtomic::gc_MemoryOrder_Relaxed);
				QueueStats.m_nForcedNonLocalSelections.f_Store(0, NAtomic::gc_MemoryOrder_Relaxed);
				QueueStats.m_nLastQueueSelections.f_Store(0, NAtomic::gc_MemoryOrder_Relaxed);
				QueueStats.m_nRoundRobinSelections.f_Store(0, NAtomic::gc_MemoryOrder_Relaxed);
				QueueStats.m_nHandoffs.f_Store(0, NAtomic::gc_MemoryOrder_Relaxed);
				QueueStats.m_nIdleClaims.f_Store(0, NAtomic::gc_MemoryOrder_Relaxed);
				QueueStats.m_nRunProcess.f_Store(0, NAtomic::gc_MemoryOrder_Relaxed);
				QueueStats.m_nEntriesDrained.f_Store(0, NAtomic::gc_MemoryOrder_Relaxed);
				QueueStats.m_nLongDrains.f_Store(0, NAtomic::gc_MemoryOrder_Relaxed);
				QueueStats.m_nGarbageCollectCalls.f_Store(0, NAtomic::gc_MemoryOrder_Relaxed);
				QueueStats.m_nGarbageCollects.f_Store(0, NAtomic::gc_MemoryOrder_Relaxed);
			}
		}
	}

	// Diagnostics must work in release builds and leave stdout available for structured output.
#	define DSchedulerStatsTrace(...) NSys::fg_ConsoleErrorOutput(NStr::fg_Format<NStr::CStrNonTracked>(__VA_ARGS__))

	inline_never void CConcurrencyManager::fp_DumpSchedulerStats()
	{
		static constexpr ch8 const *c_PriorityNames[EPriority_Max] = {"Low", "NormalHighCPU", "Normal"};

		for (umint Priority = EPriority_Low; Priority < EPriority_Max; ++Priority)
		{
			CSchedulerStats Stats = f_GetSchedulerStats(static_cast<EPriority>(Priority));
			DSchedulerStatsTrace
				(
					"Scheduler stats {}: Signals {} Sleeps {} LocalEnqueues {} AtomicEnqueues {} CurrentThread {} Fixed {} ForcedNonLocal {} LastQueue {} RoundRobin {} Handoffs {}"
					" IdleClaims {} RunProcess {} Drained {} LongDrains {} GCCalls {} GCCollects {}\n"
					, c_PriorityNames[Priority]
					, Stats.m_nSignals
					, Stats.m_nSleeps
					, Stats.m_nLocalEnqueues
					, Stats.m_nAtomicEnqueues
					, Stats.m_nCurrentThreadSelections
					, Stats.m_nFixedSelections
					, Stats.m_nForcedNonLocalSelections
					, Stats.m_nLastQueueSelections
					, Stats.m_nRoundRobinSelections
					, Stats.m_nHandoffs
					, Stats.m_nIdleClaims
					, Stats.m_nRunProcess
					, Stats.m_nEntriesDrained
					, Stats.m_nLongDrains
					, Stats.m_nGarbageCollectCalls
					, Stats.m_nGarbageCollects
				)
			;

			for (auto &Queue : mp_Queues[Priority])
			{
				auto &QueueStats = Queue.m_SchedulerStats;
				umint nRunProcess = QueueStats.m_nRunProcess.f_Load(NAtomic::gc_MemoryOrder_Relaxed);
				umint nSleeps = QueueStats.m_nSleeps.f_Load(NAtomic::gc_MemoryOrder_Relaxed);
				if (!nRunProcess && !nSleeps)
					continue;

				DSchedulerStatsTrace
					(
						"Scheduler stats {} queue {}: Sleeps {} RunProcess {} Drained {} LongDrains {} GCCalls {} GCCollects {}\n"
						, c_PriorityNames[Priority]
						, Queue.m_iQueue
						, nSleeps
						, nRunProcess
						, QueueStats.m_nEntriesDrained.f_Load(NAtomic::gc_MemoryOrder_Relaxed)
						, QueueStats.m_nLongDrains.f_Load(NAtomic::gc_MemoryOrder_Relaxed)
						, QueueStats.m_nGarbageCollectCalls.f_Load(NAtomic::gc_MemoryOrder_Relaxed)
						, QueueStats.m_nGarbageCollects.f_Load(NAtomic::gc_MemoryOrder_Relaxed)
					)
				;
			}
		}
	}
#endif

	inline_never umint CConcurrencyManager::fp_InitConcurrentActors()
	{
		DMibLock(mp_ConcurrentActorLock);
		umint nActors = mp_nConcurrentActors.f_Load();
		if (nActors)
			return nActors;

		nActors = mp_nThreads;

		for (umint Prio = EPriority_Low; Prio < EPriority_Max; ++Prio)
		{
			mp_ConcurrentActors[Prio].f_SetLen(nActors);
			mp_ConcurrentActorsRef[Prio].f_SetLen(nActors);
		}

		for (umint Prio = EPriority_Low; Prio < EPriority_Max; ++Prio)
		{
			umint iActor = 0;
			for (auto &Actor : mp_ConcurrentActors[Prio])
			{
				if (Prio == EPriority_Normal)
					Actor = f_ConstructActor(fg_Construct<CConcurrentActorImpl>());
				else if (Prio == EPriority_NormalHighCPU)
					Actor = f_ConstructActor(fg_Construct<CConcurrentActorHighCPUImpl>());
				else if (Prio == EPriority_Low)
					Actor = f_ConstructActor(fg_Construct<CConcurrentActorLowPrioImpl>());
				Actor->f_SetFixedQueue(iActor);
				mp_ConcurrentActorsRef[Prio][iActor] = Actor;
				++iActor;
			}
		}

		mp_nConcurrentActors.f_Store(nActors, NAtomic::gc_MemoryOrder_Release);
		return nActors;
	}

	TCActor<CConcurrentActor> const &CConcurrencyManager::f_GetConcurrentActorForThisThread(EPriority _Priority)
	{
		_Priority = f_ClampPriority(_Priority);
		umint nActors = mp_nConcurrentActors.f_Load(NAtomic::gc_MemoryOrder_Acquire);
		if (!nActors)
			nActors = fp_InitConcurrentActors();

		auto &ThreadLocal = fg_ConcurrencyThreadLocal();
		if (ThreadLocal.m_pThisQueue && ThreadLocal.m_pThisQueue->m_Priority == _Priority)
		{
			auto &ToReturn = mp_ConcurrentActorsRef[_Priority].f_GetArray()[ThreadLocal.m_pThisQueue->m_iQueue];
			return ToReturn;
		}
		auto &iConcurrentActor = ThreadLocal.m_ConcurrentActorIndex[_Priority];
		if (iConcurrentActor >= nActors)
			iConcurrentActor = 0;
		auto &ToReturn = mp_ConcurrentActorsRef[_Priority].f_GetArray()[iConcurrentActor];
		++iConcurrentActor;
		return ToReturn;
	}

	TCActor<CConcurrentActor> const &CConcurrencyManager::f_GetConcurrentActorForOtherThread(EPriority _Priority)
	{
		_Priority = f_ClampPriority(_Priority);
		umint nActors = mp_nConcurrentActors.f_Load(NAtomic::gc_MemoryOrder_Acquire);
		if (!nActors)
			nActors = fp_InitConcurrentActors();

		auto &ThreadLocal = fg_ConcurrencyThreadLocal();
		umint NonAllowedQueue = TCLimitsInt<umint>::mc_Max;
		if (ThreadLocal.m_pThisQueue && ThreadLocal.m_pThisQueue->m_Priority == _Priority)
			NonAllowedQueue = ThreadLocal.m_pThisQueue->m_iQueue;

		auto &iConcurrentActor = ThreadLocal.m_ConcurrentActorIndex[_Priority];
		if (iConcurrentActor >= nActors)
			iConcurrentActor = 0;

		if (nActors > 1)
		{
			while (iConcurrentActor == NonAllowedQueue)
			{
				++iConcurrentActor;
				if (iConcurrentActor >= nActors)
					iConcurrentActor = 0;
			}
		}
		auto &ToReturn = mp_ConcurrentActorsRef[_Priority].f_GetArray()[iConcurrentActor];
		++iConcurrentActor;
		return ToReturn;
	}

	TCActor<CConcurrentActor> const &CConcurrencyManager::f_GetConcurrentActor(TCWeakActor<CActor> const &_Actor)
	{
		// Returns a actor that is consistent based on weak pointer

		umint nActors = mp_nConcurrentActors.f_Load(NAtomic::gc_MemoryOrder_Acquire);
		if (!nActors)
			nActors = fp_InitConcurrentActors();

		DMibFastCheck(nActors > 0);

		umint HashData = reinterpret_cast<umint>(static_cast<void const *>(_Actor.fp_Get()));

		umint iActor = fg_JenkinsHash((ch8 const *)&HashData, sizeof(HashData), 0) % nActors;

		auto &ToReturn = mp_ConcurrentActorsRef[EPriority_Normal].f_GetArray()[iActor];
		return ToReturn;
	}

	TCActor<CConcurrentActor> const &CConcurrencyManager::f_GetConcurrentActor()
	{
		umint nActors = mp_nConcurrentActors.f_Load(NAtomic::gc_MemoryOrder_Acquire);
		if (!nActors)
			nActors = fp_InitConcurrentActors();

		auto &ThreadLocal = fg_ConcurrencyThreadLocal();
		if (ThreadLocal.m_ConcurrentActorIndex[EPriority_Normal] >= nActors)
			ThreadLocal.m_ConcurrentActorIndex[EPriority_Normal] = 0;
		auto &ToReturn = mp_ConcurrentActorsRef[EPriority_Normal].f_GetArray()[ThreadLocal.m_ConcurrentActorIndex[EPriority_Normal]];
		++ThreadLocal.m_ConcurrentActorIndex[EPriority_Normal];
		return ToReturn;
	}

	TCActor<CConcurrentActor> const &CConcurrencyManager::f_GetConcurrentActorLowPrio()
	{
		umint nActors = mp_nConcurrentActors.f_Load(NAtomic::gc_MemoryOrder_Acquire);
		if (!nActors)
			nActors = fp_InitConcurrentActors();

		auto &ThreadLocal = fg_ConcurrencyThreadLocal();
		if (ThreadLocal.m_ConcurrentActorIndex[EPriority_Low] >= nActors)
			ThreadLocal.m_ConcurrentActorIndex[EPriority_Low] = 0;
		auto &ToReturn = mp_ConcurrentActorsRef[EPriority_Low].f_GetArray()[ThreadLocal.m_ConcurrentActorIndex[EPriority_Low]];
		++ThreadLocal.m_ConcurrentActorIndex[EPriority_Low];
		return ToReturn;
	}

	TCActor<CConcurrentActor> const &CConcurrencyManager::f_GetConcurrentActorHighCPU()
	{
		umint nActors = mp_nConcurrentActors.f_Load(NAtomic::gc_MemoryOrder_Acquire);
		if (!nActors)
			nActors = fp_InitConcurrentActors();

		auto &ThreadLocal = fg_ConcurrencyThreadLocal();
		if (ThreadLocal.m_ConcurrentActorIndex[EPriority_NormalHighCPU] >= nActors)
			ThreadLocal.m_ConcurrentActorIndex[EPriority_NormalHighCPU] = 0;
		auto &ToReturn = mp_ConcurrentActorsRef[EPriority_NormalHighCPU].f_GetArray()[ThreadLocal.m_ConcurrentActorIndex[EPriority_NormalHighCPU]];
		++ThreadLocal.m_ConcurrentActorIndex[EPriority_NormalHighCPU];
		return ToReturn;
	}

	CBlockingActorCheckout::CBlockingActorCheckout(CConcurrencyManager *_pConcurrencyManager, CBlockingActorStorage *_pBlockingActorStorage)
		: mp_pConcurrencyManager(_pConcurrencyManager)
		, mp_pBlockingActorStorage(_pBlockingActorStorage)
	{
#if DMibConfig_Concurrency_DebugBlockDestroy
		if (mp_pBlockingActorStorage)
		{
			DMibLock(mp_pBlockingActorStorage->m_CheckoutCallstackLock);
			mp_pBlockingActorStorage->m_CheckoutCallstack.f_Capture();
		}
#endif
	}

	CBlockingActorCheckout::CBlockingActorCheckout(CBlockingActorCheckout &&_Other)
		: mp_pConcurrencyManager(fg_Exchange(_Other.mp_pConcurrencyManager, nullptr))
		, mp_pBlockingActorStorage(fg_Exchange(_Other.mp_pBlockingActorStorage, nullptr))
	{
#if DMibConfig_Concurrency_DebugBlockDestroy
		if (mp_pBlockingActorStorage)
		{
			DMibLock(mp_pBlockingActorStorage->m_CheckoutCallstackLock);
			mp_pBlockingActorStorage->m_CheckoutCallstack.f_Capture();
		}
#endif
	}

	CBlockingActorCheckout &CBlockingActorCheckout::operator = (CBlockingActorCheckout &&_Other)
	{
		f_Clear();

		mp_pConcurrencyManager = fg_Exchange(_Other.mp_pConcurrencyManager, nullptr);
		mp_pBlockingActorStorage = fg_Exchange(_Other.mp_pBlockingActorStorage, nullptr);

#if DMibConfig_Concurrency_DebugBlockDestroy
		if (mp_pBlockingActorStorage)
		{
			DMibLock(mp_pBlockingActorStorage->m_CheckoutCallstackLock);
			mp_pBlockingActorStorage->m_CheckoutCallstack.f_Capture();
		}
#endif

		return *this;
	}

	void CBlockingActorCheckout::fsp_LogError(NStr::CStr const &_Category, NStr::CStr const &_Error, CAsyncResult const &_Result)
	{
		_Result > fg_LogError(_Category, _Error ? _Error : NStr::gc_Str<"Error in blocking actor operation">.m_Str);
	}

	TCActor<CBlockingActor> const &CBlockingActorCheckout::f_Actor() const
	{
		DMibFastCheck(mp_pBlockingActorStorage);
		return mp_pBlockingActorStorage->m_Actor;
	}

	CBlockingActorCheckout::~CBlockingActorCheckout()
	{
		if (!mp_pConcurrencyManager || !mp_pBlockingActorStorage)
			return;

		DMibLock(mp_pConcurrencyManager->mp_BlockingActorsLock);
		mp_pConcurrencyManager->mp_FreeBlockingActors.f_Insert(*mp_pBlockingActorStorage);
	}

	void CBlockingActorCheckout::f_Clear()
	{
		if (!mp_pConcurrencyManager || !mp_pBlockingActorStorage)
			return;

		DMibLock(mp_pConcurrencyManager->mp_BlockingActorsLock);
		mp_pConcurrencyManager->mp_FreeBlockingActors.f_Insert(*mp_pBlockingActorStorage);
		mp_pConcurrencyManager = nullptr;
		mp_pBlockingActorStorage = nullptr;
	}

	bool CBlockingActorCheckout::f_IsValid() const
	{
		return !!mp_pBlockingActorStorage;
	}

	// The result handler retains the checkout until the blocking actor finishes earlier calls and destroys their captures.
	// The checkout stays held if the caller goes away during the wait.
	TCFuture<void> CBlockingActorCheckout::f_SynchronizeAndRelease() &&
	{
		if (!f_IsValid())
			return g_Void;

		TCPromiseFuturePair<void> Promise;
		auto Synchronize = NPrivate::fg_SynchronizeWithActor(f_Actor());
		fg_Move(Synchronize) > g_DirectResult / [Checkout = fg_Move(*this), Promise = fg_Move(Promise.m_Promise)](TCAsyncResult<void> &&_Result) mutable
			{
				Checkout.f_Clear();
				Promise.f_SetResult(fg_Move(_Result));
			}
		;

		return fg_Move(Promise.m_Future);
	}

	CRoundRobinBlockingActors::CRoundRobinBlockingActors(umint _Capacity)
		: m_Capacity(_Capacity)
	{
		m_Checkouts.f_Reserve(_Capacity);
	}

	CBlockingActorCheckout &CRoundRobinBlockingActors::operator * ()
	{
		umint iCheckout = m_iCheckout;
		++m_iCheckout;
		if (m_iCheckout >= m_Capacity)
			m_iCheckout = 0;

		if (m_Checkouts.f_GetLen() <= iCheckout)
			m_Checkouts.f_Insert(fg_BlockingActor());

		return m_Checkouts[iCheckout];
	}

	CSharedRoundRobinBlockingActors::CSharedRoundRobinBlockingActors(umint _Capacity)
		: mp_Capacity(fg_Max(_Capacity, umint(1)))
	{
		mp_Checkouts.f_Reserve(mp_Capacity);
		for (umint iCheckout = 0; iCheckout < mp_Capacity; ++iCheckout)
			mp_Checkouts.f_Insert(CBlockingActorCheckout(nullptr, nullptr));
	}

	// The reference outlives the lock: the vector holds a slot per turn from the start, and a
	// slot is filled once. Checking out can create the actor's thread, which on Linux may wait
	// for a run loop that is itself asking for a turn, so it happens outside the lock, and a
	// caller never waits for another's checkout, which could be that wait. Of callers filling
	// the same slot the first wins and the others' checkouts go back to the manager's free
	// list, where later checkouts anywhere reuse them: only the first turns can overshoot the
	// capacity, by the callers that race for them, and the set never holds more.
	CBlockingActorCheckout &CSharedRoundRobinBlockingActors::f_Next()
	{
		umint iCheckout = 0;
		{
			DMibLock(mp_Lock);

			iCheckout = mp_iCheckout;
			++mp_iCheckout;
			if (mp_iCheckout >= mp_Capacity)
				mp_iCheckout = 0;

			if (mp_Checkouts[iCheckout].f_IsValid())
				return mp_Checkouts[iCheckout];
		}

		auto Checkout = fg_BlockingActor();

		DMibLock(mp_Lock);

		auto &Slot = mp_Checkouts[iCheckout];
		if (!Slot.f_IsValid())
		{
			Slot = fg_Move(Checkout);
			++mp_nCheckouts;
		}

		return Slot;
	}

	CBlockingActorCheckout &CSharedRoundRobinBlockingActors::operator * ()
	{
		return f_Next();
	}

	umint CSharedRoundRobinBlockingActors::f_GetNumCheckouts() const
	{
		DMibLock(mp_Lock);

		return mp_nCheckouts;
	}

	CBlockingActorCheckout CConcurrencyManager::f_GetBlockingActor()
	{
		using namespace NStr;

		DMibLock(mp_BlockingActorsLock);

		auto *pBlockingActor = mp_FreeBlockingActors.f_Pop();
		if (pBlockingActor)
			return CBlockingActorCheckout(this, pBlockingActor);

		auto &pNewActor = mp_BlockingActors.f_Insert();
		pNewActor = fg_Construct();
		auto pNewActorRawPtr = pNewActor.f_Get();
		auto iBlockingActor = mp_nBlockingActors++;
		{
			DMibUnlock(mp_BlockingActorsLock);
			pNewActorRawPtr->m_Actor = f_ConstructActor(fg_Construct<CBlockingActor>(), "Blocking {}"_f << iBlockingActor);
		}

		return CBlockingActorCheckout(this, pNewActorRawPtr);
	}

	TCActor<CDirectCallActor> const &CConcurrencyManager::f_GetDirectCallActor()
	{
		return mp_DirectCallActorRef;
	}

	TCActor<CThisConcurrentActor> const &CConcurrencyManager::f_GetThisConcurrentActor()
	{
		return mp_ThisConcurrentActorRef;
	}

	TCActor<CThisConcurrentActorLowPrio> const &CConcurrencyManager::f_GetThisConcurrentActorLowPrio()
	{
		return mp_ThisConcurrentActorLowPrioRef;
	}

	TCActor<CThisConcurrentActorHighCPU> const &CConcurrencyManager::f_GetThisConcurrentActorHighCPU()
	{
		return mp_ThisConcurrentActorHighCPURef;
	}

	TCActor<COtherConcurrentActor> const &CConcurrencyManager::f_GetOtherConcurrentActor()
	{
		return mp_OtherConcurrentActorRef;
	}

	TCActor<COtherConcurrentActorLowPrio> const &CConcurrencyManager::f_GetOtherConcurrentActorLowPrio()
	{
		return mp_OtherConcurrentActorLowPrioRef;
	}

	TCActor<COtherConcurrentActorHighCPU> const &CConcurrencyManager::f_GetOtherConcurrentActorHighCPU()
	{
		return mp_OtherConcurrentActorHighCPURef;
	}

	TCActor<CDynamicConcurrentActor> const &CConcurrencyManager::f_GetDynamicConcurrentActor()
	{
		return mp_DynamicConcurrentActorRef;
	}

	TCActor<CDynamicConcurrentActorLowPrio> const &CConcurrencyManager::f_GetDynamicConcurrentActorLowPrio()
	{
		return mp_DynamicConcurrentActorLowPrioRef;
	}

	TCActor<CDynamicConcurrentActorHighCPU> const &CConcurrencyManager::f_GetDynamicConcurrentActorHighCPU()
	{
		return mp_DynamicConcurrentActorHighCPURef;
	}

	TCActor<CTimerActor> const &CConcurrencyManager::f_GetTimerActor()
	{
		return f_GetTimerActor(nullptr);
	}

	TCActor<CTimerActor> const &CConcurrencyManager::f_GetTimerActor(TCActor<CActor> const &_Actor)
	{
		auto &ThreadLocal = fg_ConcurrencyThreadLocal();
		CActorHolder *pHolder = _Actor ? static_cast<CActorHolder *>(_Actor.f_Get()) : ThreadLocal.m_pCurrentlyProcessingActorHolder;
		EPriority Priority = f_ClampPriority(pHolder ? pHolder->f_GetPriority() : ThreadLocal.m_pThisQueue ? ThreadLocal.m_pThisQueue->m_Priority : EPriority_Normal);
		if (pHolder && (&pHolder->f_ConcurrencyManager() != this || pHolder == mp_DirectCallActor.f_Get()))
			pHolder = nullptr;

		uint32 iQueue = pHolder ? pHolder->mp_iTimerQueue.f_Load(NAtomic::gc_MemoryOrder_Relaxed) : gc_InvalidQueue;
		if (iQueue == gc_InvalidQueue)
		{
			if (pHolder && pHolder->mp_iFixedQueue != gc_InvalidQueue)
				iQueue = pHolder->mp_iFixedQueue;
			else if
			(
				ThreadLocal.m_pThisQueue
				&& ThreadLocal.m_pThisQueue->m_Priority == Priority
				&& ThreadLocal.m_pThisQueue->m_iQueue < mp_nThreads
				&& &mp_Queues[Priority][ThreadLocal.m_pThisQueue->m_iQueue] == ThreadLocal.m_pThisQueue
				&& (!pHolder || pHolder == ThreadLocal.m_pCurrentlyProcessingActorHolder)
			)
			{
				iQueue = uint32(ThreadLocal.m_pThisQueue->m_iQueue);
			}
			else
				iQueue = uint32(mp_NextTimerQueue[Priority].f_FetchAdd(1, NAtomic::gc_MemoryOrder_Relaxed) % mp_nThreads);

			if (pHolder)
			{
				uint32 Expected = gc_InvalidQueue;
				if (!pHolder->mp_iTimerQueue.f_CompareExchangeStrong(Expected, iQueue))
					iQueue = Expected;
			}
		}

		DMibFastCheck(iQueue < mp_Queues[Priority].f_GetLen());
		return mp_Queues[Priority][iQueue].m_TimerActorRef;
	}

	CFutureCoroutineContextOnResumeScopeAwaiter fg_CurrentActorCheckDestroyedOnResume()
	{
		return fg_CurrentActorCheckDestroyedOnResume(fg_ConcurrencyThreadLocal());
	}

	CFutureCoroutineContextOnResumeScopeAwaiter fg_CurrentActorCheckDestroyedOnResume(CConcurrencyThreadLocal &_ThreadLocal)
	{
		DMibFastCheck(_ThreadLocal.m_pCurrentlyProcessingActorHolder);

		return _ThreadLocal.m_pCurrentlyProcessingActorHolder->fp_GetActorRelaxed()->f_CheckDestroyedOnResume();
	}

	mark_nodebug TCActor<CActor> fg_CurrentActor(CConcurrencyThreadLocal &_ThreadLocal)
	{
		if (!_ThreadLocal.m_pCurrentlyProcessingActorHolder)
			return {};

		TCActor<> Actor(fg_Explicit(static_cast<TCActorInternal<CActor> *>(_ThreadLocal.m_pCurrentlyProcessingActorHolder)));

		DMibFastCheck(Actor != _ThreadLocal.m_pCurrentlyProcessingActorHolder->f_ConcurrencyManager().f_GetDirectCallActor()); // It's not safe to use the direct call actor

		return Actor;
	}

	mark_nodebug inline_always_lto TCActor<CActor> fg_CurrentActor()
	{
		return fg_CurrentActor(fg_ConcurrencyThreadLocal());
	}

	mark_nodebug TCWeakActor<CActor> fg_CurrentActorWeak(CConcurrencyThreadLocal &_ThreadLocal)
	{
		if (!_ThreadLocal.m_pCurrentlyProcessingActorHolder)
			return {};

		TCWeakActor<> Actor(TCActorHolderWeakPointer<TCActorInternal<CActor>>(static_cast<TCActorInternal<CActor> *>(_ThreadLocal.m_pCurrentlyProcessingActorHolder)));

		DMibFastCheck(Actor != _ThreadLocal.m_pCurrentlyProcessingActorHolder->f_ConcurrencyManager().f_GetDirectCallActor()); // It's not safe to use the direct call actor

		return Actor;
	}

	mark_nodebug inline_always_lto TCWeakActor<CActor> fg_CurrentActorWeak()
	{
		return fg_CurrentActorWeak(fg_ConcurrencyThreadLocal());
	}

	TCFuture<void> fg_DestroySubscription(CActorSubscription &_Subscription)
	{
		if (!_Subscription)
			return g_Void;

		TCFuture<void> Future = _Subscription->f_Destroy();
		_Subscription.f_Clear();

		return Future;
	}

	CConcurrencyManager &fg_CurrentConcurrencyManager()
	{
		auto &ThreadLocal = fg_ConcurrencyThreadLocal();
		if (ThreadLocal.m_pCurrentlyProcessingActorHolder)
			return ThreadLocal.m_pCurrentlyProcessingActorHolder->f_ConcurrencyManager();
		return fg_ConcurrencyManager();
	}

#if DMibConfig_Concurrency_DebugActorCallstacks
	namespace NPrivate
	{
		CAsyncCallstacks *fg_SetConcurrentCallstacks(CAsyncCallstacks *_pCallstacks, CAsyncCallstacks *_pPredicate)
		{
			auto &ThreadLocal = fg_ConcurrencyThreadLocal();
			auto pOld = ThreadLocal.m_pCallstacks;
			if (!_pPredicate || pOld == _pPredicate)
				ThreadLocal.m_pCallstacks = _pCallstacks;
			return pOld;
		}
	}
#endif

	constexpr COnScopeExitActorHelper gc_OnScopeExitActorInit{};
	COnScopeExitActorHelper const &g_OnScopeExitActor = gc_OnScopeExitActorInit;

	CActorSubscriptionReference::~CActorSubscriptionReference() = default;

	TCFuture<void> CActorSubscriptionReference::f_Destroy()
	{
		co_return {};
	}
}

namespace NMib
{
	template struct TCOnScopeExit<NFunction::TCFunctionMovable<void ()>>;
}
