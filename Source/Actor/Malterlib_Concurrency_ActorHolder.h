// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

#include <Mib/Core/Core>
#include <Mib/Memory/Allocators/Placement>
#include <Mib/Concurrency/RunQueue>

namespace NMib::NConcurrency::NPrivate
{
	struct CDelegatedActorDestroyState;

	template <typename t_CReturn>
	struct TCGetReturnType;

	template <typename t_CReturn, typename t_CPromiseParam>
	struct TCCallActorGetReturnType;

	template <bool tf_bDirectCall, EVirtualCall tf_VirtualCall, typename tf_CActor, typename tf_FFunctor, typename tf_CPromiseParam, typename ...tfp_CParams>
	auto fg_CallActorFuture(tf_CActor &&_Actor, tf_FFunctor const &_fFunctionPointer, tf_CPromiseParam &&_PromiseParam, tfp_CParams && ...p_Params)
		-> typename TCCallActorGetReturnType<typename TCGetMemberOrNonMemberFunctionPointerTraits<tf_FFunctor>::CType::CReturn, NTraits::TCDecay<tf_CPromiseParam>>::CType
	;
}

template <>
struct NMib::NStorage::TCHasIntrusiveRefCountOverride<NMib::NConcurrency::NPrivate::CDelegatedActorDestroyState>
{
	static constexpr bool mc_bValue = true;
};

template <>
struct NMib::NTraits::TCHasVirtualDestructorOverride<NMib::NConcurrency::NPrivate::CDelegatedActorDestroyState>
{
	static constexpr bool mc_Value = false;
};

namespace NMib::NConcurrency
{
	struct CDistributedActorHostInfo
	{
		NStr::CStr m_UniqueHostID;
		NStr::CStr m_RealHostID;
		bool m_bAnonymous = false;
	};

	struct CConcurrencyThreadLocal;

	DMibReturnsThreadLocal mark_nodebug CConcurrencyThreadLocal &fg_ConcurrencyThreadLocal();

	struct CFutureCoroutineContext;

	struct ICDistributedActorData
	{
		virtual ~ICDistributedActorData();
		inline_always bool f_IsValidForCall() const;

		virtual CDistributedActorHostInfo f_GetHostInfo() const = 0;

		NStorage::CIntrusiveRefCountWithWeak m_RefCount;
		NStr::CStr m_ActorID;
		uint32 m_ProtocolVersion = TCLimitsInt<uint32>::mc_Max;
		bool m_bWasDestroyed = false;
		bool m_bRemote = false;
	};

	/// \brief Manages actor execution and lifetime
	struct CActorHolder DWorkaroundVirtualLayout
	{
		CActorHolder(CConcurrencyManager *_pConcurrencyManager, bool _bImmediateDelete, EPriority _Priority, NStorage::TCSharedPointer<ICDistributedActorData> &&_pDistributedActorData);
		virtual ~CActorHolder();

		void f_Yield();
		void f_SetFixedQueue(umint _iFixedCore);
		void f_SetInitialQueue(umint _iQueue);
		void f_QueueProcessDestroy(FActorQueueDispatch &&_fFunctor);
		void f_QueueProcess(FActorQueueDispatch &&_fFunctor);
		void f_QueueProcessEntry(CConcurrentRunQueueEntryHolder &&_Entry);

		inline_always void f_QueueProcessDestroy(FActorQueueDispatch &&_fFunctor, CConcurrencyThreadLocal &_ThreadLocal);
		inline_always void f_QueueProcess(FActorQueueDispatch &&_fFunctor, CConcurrencyThreadLocal &_ThreadLocal);
		inline_always void f_QueueProcessEntry(CConcurrentRunQueueEntryHolder &&_Entry, CConcurrencyThreadLocal &_ThreadLocal);
		bool f_ImmediateDelete() const;
		bool f_IsAlwaysAlive() const;
		bool f_RunsCallsOneAtATime() const;
		bool f_IsHolderDestroyed() const;
#if DMibEnableSafeCheck > 0
		bool f_CurrentlyProcessing() const;
#endif
		bool f_IsCurrentActorAndProcessing() const;

		void f_BlockDestroy(CActorDestroyEventLoop const &_EventLoop = CActorDestroyEventLoop());

		inline_always CConcurrencyManager &f_ConcurrencyManager() const;
		inline_always EPriority f_GetPriority() const;

		NStorage::TCSharedPointer<ICDistributedActorData> &f_GetDistributedActorData();
		DMibReturnsPart() NStorage::TCSharedPointer<ICDistributedActorData> const &f_GetDistributedActorData() const;
		CDistributedActorHostInfo f_GetHostInfo();

		static bool fs_ScheduleActorHolderDestroy(CActorHolder *_pActorHolder, bool &o_bImmediateDelete);

#if DMibConfig_Tests_Enable
		void f_TestDetach();
#endif

		NStorage::CIntrusiveRefCountWithWeak m_RefCount;

	protected:
		struct COnDestroy
		{
			COnDestroy() = default;
			COnDestroy(COnDestroy const &_Other) = delete;
			COnDestroy(COnDestroy &&_Other) = default;

			COrdering_Strong operator <=> (COnDestroy const &_Other) const noexcept;

			NFunction::TCFunctionMutable<TCFuture<void> ()> m_fOnDestroy;
		};

		bool fp_AddToQueue(FActorQueueDispatch &&_fFunctor, CConcurrencyThreadLocal &_ThreadLocal);
		bool fp_AddToQueue(CConcurrentRunQueueEntryHolder &&_Entry, CConcurrencyThreadLocal &_ThreadLocal);
		virtual void fp_StartQueueProcessing();

		template <typename tf_CActor>
		DMibSuppressUndefinedSanitizer TCActor<tf_CActor> fp_GetAsActor();

		virtual void fp_DestroyThreaded();
		virtual void fp_QueueProcessDestroy(FActorQueueDispatch &&_fFunctor, CConcurrencyThreadLocal &_ThreadLocal) = 0;
		virtual void fp_QueueRunProcess(CConcurrencyThreadLocal &_ThreadLocal) = 0;
		virtual void fp_QueueProcess(FActorQueueDispatch &&_fFunctor, CConcurrencyThreadLocal &_ThreadLocal) = 0;
		virtual void fp_QueueProcessEntry(CConcurrentRunQueueEntryHolder &&_Entry, CConcurrencyThreadLocal &_ThreadLocal) = 0;
		virtual void fp_Yield();

		void fp_RunProcess(CConcurrencyThreadLocal &_ThreadLocal);
		virtual DMibSuppressUndefinedSanitizer TCActorInternal<CActor> *fp_GetRealActor(NConcurrency::CActorHolder *_pActorInternal) const = 0;
		static auto fsp_DestroyHandler(TCActorHolderSharedPointer<CActorHolder> &&_pActorHolder, TCPromise<void> &&_Promise);

		void fp_DeleteActor();
		virtual void fp_ActorDestroyed();
		virtual void fp_SetDestroyResult(TCAsyncResult<void> const &_Result);
		TCFuture<void> fp_DestroyDelegates();
		void fp_DetachActor();
		DMibReturnsReachable() CActor *fp_GetActorRelaxed() const;

		static bool fsp_ScheduleActorDestroy(CActorHolder *_pActorHolder, CConcurrencyThreadLocal &_ThreadLocal);

		static constexpr umint mcp_AlignmentZone1Size = sizeof(void *) + sizeof(void *) * 4 + sizeof(uint32) * 2 + sizeof(uint8);

		// Alignment zone 1 (Mostly immutable, shared by producers and the actor) = 8 + 8 * 4 + 4 * 2 + 1 = 49 => 64 bytes on x64
		NStorage::TCSharedPointer<ICDistributedActorData> mp_pDistributedActorData;
		NContainer::TCSet<COnDestroy> mp_OnDestroy;
		CConcurrencyManager *mp_pConcurrencyManager;
		NAtomic::TCAtomic<CActor *> mp_pActorUnsafe{nullptr};      // Changed at destruction only once
		uint32 mp_iFixedQueue{gc_InvalidQueue};
		NAtomic::TCAtomic<uint32> mp_iTimerQueue{gc_InvalidQueue}; // Selected once; registrations may originate on other threads.

		// Note: Changing these is not thread safe
		static_assert(EPriority_Max <= 4);
		uint8 mp_Priority:2 = 0;
		uint8 mp_bImmediateDelete:1 = false;
		uint8 mp_bIsAlwaysAlive:1 = false;
		uint8 mp_bHasOverriddenDestroy:1 = false;
		uint8 mp_bRunsCallsOneAtATime:1 = true; // Calls share one serial queue.

		uint8 mp_PaddingZone1[fg_AlignUpConstExpr(mcp_AlignmentZone1Size, DMibPMemoryCacheLineSize) - mcp_AlignmentZone1Size];

		// Alignment zone 2 (Changed from other threads) = 8 + 8 + 4 = 20 => 64 bytes
		CConcurrentRunQueue mp_ConcurrentRunQueue;
		NAtomic::TCAtomic<umint> mp_Working;

		NAtomic::TCAtomic<uint32> mp_iLastQueue{gc_InvalidQueue}; // Changed from local thread, read from other threads

	private: // NOLINT(malterlib-member-order): the data members keep their cache line zones
#if DMibConfig_Concurrency_DebugBlockDestroy
		DMibListLinkDS_Link(CActorHolder, mp_ActorLink);

	public: // NOLINT(malterlib-member-order): the data members keep their cache line zones
		NStr::CStr m_ActorTypeName;

	private:
#endif
		DIfRefCountDebugging(NStorage::CRefCountDebugReference mp_DebugSelfRef);

	protected: // NOLINT(malterlib-member-order): the data members keep their cache line zones
		static constexpr umint mcp_AlignmentZone2Size
			= sizeof(void *) * 2
			+ sizeof(uint32)
#if DMibConfig_RefCountDebugging || DMibConfig_Concurrency_DebugBlockDestroy
			+ (fg_AlignUpConstExpr(sizeof(uint32), sizeof(void *)) - sizeof(uint32))
#endif
#if DMibConfig_Concurrency_DebugBlockDestroy
			+ sizeof(void *) * 3
#endif
#if DMibConfig_RefCountDebugging
			+ sizeof(void *)
#endif
		;

		uint8 mp_PaddingZone2[fg_AlignUpConstExpr(mcp_AlignmentZone2Size, DMibPMemoryCacheLineSize) - mcp_AlignmentZone2Size];

		// Alignment zone 3 (Only changed and read from local thread) = 8 * 2 + 1 * 2 = 18 => 64 bytes
		CConcurrentRunQueue::CLocalQueueData mp_ConcurrentRunQueueLocal;

		mutable NAtomic::TCAtomic<uint8> mp_Destroyed;
		mutable NAtomic::TCAtomic<uint8> mp_DestroyInitiated{0};

		bool mp_bYield = false;

		// Alignment zone 4: Actor storage, other actor holder data

	private:
		friend struct CConcurrencyManager;
		friend struct CActor;
		friend struct CDelegatedActorHolder;
		friend struct CActorCommon;
		friend struct CFutureCoroutineContext;

		template <typename t_CImplementation>
		friend struct TCDistributedActorInstance;

		friend CFutureCoroutineContextOnResumeScopeAwaiter fg_CurrentActorCheckDestroyedOnResume(CConcurrencyThreadLocal &_ThreadLocal);

		struct CDestroyHandler;

		using FDestroyHolderOnDestroyed = NFunction::TCFunction
			<
				void (NFunction::CThisTag &_ThisTag)
				, NFunction::CFunctionNoCopyTag
				, NFunction::TCFunctionNoAllocOptions
				<
					false
#ifdef DPlatformFamily_Windows
					, sizeof(void *) * 3 // std::exception_ptr is two pointers on Windows
#else
					, sizeof(void *) * 2
#endif
					, sizeof(void *)
					, false
				>
			>
		;

		void fp_ConstructActor(NFunction::TCFunctionNoAllocMovable<void ()> &&_fConstruct, void *_pActorMemory);

		void fp_DestroyActorHolder(FDestroyHolderOnDestroyed &&_fOnDestroyed, TCActorHolderSharedPointer<CActorHolder> &&_pSelfReference, CConcurrencyThreadLocal &_ThreadLocal);
		bool fp_Terminate();

		bool fp_DequeueProcess(CConcurrencyThreadLocal &_ThreadLocal);
	};

	struct CDefaultActorHolder : public CActorHolder
	{
		CDefaultActorHolder
			(
				CConcurrencyManager *_pConcurrencyManager
				, bool _bImmediateDelete
				, EPriority _Priority
				, NStorage::TCSharedPointer<ICDistributedActorData> &&_pDistributedActorData
			)
		;
		~CDefaultActorHolder();

	protected:
		void fp_QueueProcessDestroy(FActorQueueDispatch &&_fFunctor, CConcurrencyThreadLocal &_ThreadLocal) override;
		void fp_QueueRunProcess(CConcurrencyThreadLocal &_ThreadLocal) override;
		void fp_QueueProcess(FActorQueueDispatch &&_fFunctor, CConcurrencyThreadLocal &_ThreadLocal) override;
		void fp_QueueProcessEntry(CConcurrentRunQueueEntryHolder &&_Entry, CConcurrencyThreadLocal &_ThreadLocal) override;
	};

	struct CDispatchingActorHolder : public CDefaultActorHolder
	{
		CDispatchingActorHolder
			(
				CConcurrencyManager *_pConcurrencyManager
				, bool _bImmediateDelete
				, EPriority _Priority
				, NStorage::TCSharedPointer<ICDistributedActorData> &&_pDistributedActorData
				, NFunction::TCFunctionMovable<void (FActorQueueDispatchNoAlloc &&_fDispatch)> &&_fDispatcher
			)
		;

	protected:
		void fp_DestroyThreaded() override;
		void fp_QueueProcessDestroy(FActorQueueDispatch &&_fFunctor, CConcurrencyThreadLocal &_ThreadLocal) override;
		void fp_QueueRunProcess(CConcurrencyThreadLocal &_ThreadLocal) override;
		void fp_QueueProcess(FActorQueueDispatch &&_fFunctor, CConcurrencyThreadLocal &_ThreadLocal) override;
		void fp_QueueProcessEntry(CConcurrentRunQueueEntryHolder &&_Entry, CConcurrencyThreadLocal &_ThreadLocal) override;

		NFunction::TCFunctionMovable<void (FActorQueueDispatchNoAlloc &&_fDispatch)> mp_fDispatcher;
		NThread::CLowLevelLock mp_DestroyLock;
	};

	struct CDelegatedActorHolder : public CDefaultActorHolder
	{
		CDelegatedActorHolder
			(
				CConcurrencyManager *_pConcurrencyManager
				, bool _bImmediateDelete
				, EPriority _Priority
				, NStorage::TCSharedPointer<ICDistributedActorData> &&_pDistributedActorData
				, TCActor<> const &_DelegateToActor
			)
		;
		~CDelegatedActorHolder();

	protected:
		void fp_ActorDestroyed() override;
		void fp_SetDestroyResult(TCAsyncResult<void> const &_Result) override;

		void fp_QueueProcessDestroy(FActorQueueDispatch &&_fFunctor, CConcurrencyThreadLocal &_ThreadLocal) override;
		void fp_QueueRunProcess(CConcurrencyThreadLocal &_ThreadLocal) override;
		void fp_Yield() override;
		void fp_QueueProcess(FActorQueueDispatch &&_fFunctor, CConcurrencyThreadLocal &_ThreadLocal) override;
		void fp_QueueProcessEntry(CConcurrentRunQueueEntryHolder &&_Entry, CConcurrencyThreadLocal &_ThreadLocal) override;

		NStorage::TCSharedPointer<NPrivate::CDelegatedActorDestroyState> mp_pDestroyState;
		TCActorHolderSharedPointer<CActorHolder> mp_pDelegateTo;
		COnDestroy const *mp_pOnDestroyEntry = nullptr;
	};

	struct CSeparateThreadActorHolder : public CDefaultActorHolder
	{
		CSeparateThreadActorHolder
			(
				CConcurrencyManager *_pConcurrencyManager
				, bool _bImmediateDelete
				, EPriority _Priority
				, NStorage::TCSharedPointer<ICDistributedActorData> &&_pDistributedActorData
				, NStr::CStr const &_ThreadName
			)
		;
		~CSeparateThreadActorHolder();

		NStr::CStr const &f_GetThreadName();

	protected:
		void fp_StartQueueProcessing() override;
		void fp_DestroyThreaded() override;
		void fp_QueueProcessDestroy(FActorQueueDispatch &&_fFunctor, CConcurrencyThreadLocal &_ThreadLocal) override;
		void fp_QueueRunProcess(CConcurrencyThreadLocal &_ThreadLocal) override;
		void fp_QueueProcess(FActorQueueDispatch &&_fFunctor, CConcurrencyThreadLocal &_ThreadLocal) override;
		void fp_QueueProcessEntry(CConcurrentRunQueueEntryHolder &&_Entry, CConcurrencyThreadLocal &_ThreadLocal) override;
		void fp_QueueJob(FActorQueueDispatchNoAlloc &&_fToQueue, CConcurrencyThreadLocal &_ThreadLocal);
		void fp_RunQueue(CConcurrencyThreadLocal &_ThreadLocal);

		virtual void fp_RunThread(NThread::CThreadObject *_pThread, CConcurrencyThreadLocal &_ThreadLocal);

		CConcurrentRunQueueNonVirtualNoAlloc::CLocalQueueData mp_JobQueueLocal;
		NThread::CLowLevelLock mp_ThreadLock;
		NStorage::TCUniquePointer<NThread::CThreadObject> mp_pThread;
		NStr::CStr mp_ThreadName;
#if DMibConfig_Tests_Enable && !defined(DTests_PerfTests)
		fp64 mp_BusyWaitTime = 0.0;
#endif

		align_cacheline CConcurrentRunQueueNonVirtualNoAlloc mp_JobQueue;
		NAtomic::TCAtomic<umint> mp_JobQueueWorking;
	};

	struct CDirectCallActorHolder : public CDefaultActorHolder
	{
		CDirectCallActorHolder
			(
				CConcurrencyManager *_pConcurrencyManager
				, bool _bImmediateDelete
				, EPriority _Priority
				, NStorage::TCSharedPointer<ICDistributedActorData> &&_pDistributedActorData
			)
		;
		~CDirectCallActorHolder();

	protected:
		void fp_QueueProcessDestroy(FActorQueueDispatch &&_fFunctor, CConcurrencyThreadLocal &_ThreadLocal) override;
		void fp_QueueRunProcess(CConcurrencyThreadLocal &_ThreadLocal) override;
		void fp_QueueProcess(FActorQueueDispatch &&_fFunctor, CConcurrencyThreadLocal &_ThreadLocal) override;
		void fp_QueueProcessEntry(CConcurrentRunQueueEntryHolder &&_Entry, CConcurrencyThreadLocal &_ThreadLocal) override;
	};

	struct CShamActorHolder : public CDefaultActorHolder
	{
		CShamActorHolder(CConcurrencyManager *_pConcurrencyManager, bool _bImmediateDelete, EPriority _Priority, NStorage::TCSharedPointer<ICDistributedActorData> &&_pDistributedActorData);
		~CShamActorHolder();

	protected:
		void fp_QueueProcessDestroy(FActorQueueDispatch &&_fFunctor, CConcurrencyThreadLocal &_ThreadLocal) override;
		void fp_QueueRunProcess(CConcurrencyThreadLocal &_ThreadLocal) override;
		void fp_QueueProcess(FActorQueueDispatch &&_fFunctor, CConcurrencyThreadLocal &_ThreadLocal) override;
		void fp_QueueProcessEntry(CConcurrentRunQueueEntryHolder &&_Entry, CConcurrencyThreadLocal &_ThreadLocal) override;
	};
}

#ifndef DMibPNoShortCuts
using namespace NMib::NConcurrency;
#endif
