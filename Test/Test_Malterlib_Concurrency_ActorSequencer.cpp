// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <Mib/Concurrency/ActorSequencerActor>
#include <Mib/Test/Exception>

namespace NMib::NConcurrency
{
	struct CSequencerLifetimeActor : TCActorSequencerActor<void>
	{
		CSequencerLifetimeActor(TCPromise<void> const &_Deleted);

		~CSequencerLifetimeActor();

		bool f_DestroyStarted() const;

		TCPromise<void> m_Deleted;
	};

	CSequencerLifetimeActor::CSequencerLifetimeActor(TCPromise<void> const &_Deleted)
		: TCActorSequencerActor<void>("Lifetime", 1)
		, m_Deleted(_Deleted)
	{
	}

	CSequencerLifetimeActor::~CSequencerLifetimeActor()
	{
		m_Deleted.f_SetResult();
	}

	bool CSequencerLifetimeActor::f_DestroyStarted() const
	{
		return f_IsDestroyed();
	}

	struct CSequencerHighCPUActor : TCActorSequencerActor<void, EPriority_NormalHighCPU>
	{
		CSequencerHighCPUActor();

		EPriority f_QueuePriority() const;
		EPriority f_ExpectedPriority() const;
	};

	CSequencerHighCPUActor::CSequencerHighCPUActor()
		: TCActorSequencerActor<void, EPriority_NormalHighCPU>("HighCPU", 1)
	{
	}

	// The queue that runs the call, not only the priority the actor records
	EPriority CSequencerHighCPUActor::f_QueuePriority() const
	{
		return f_ConcurrencyManager().f_GetQueuePriority();
	}

	EPriority CSequencerHighCPUActor::f_ExpectedPriority() const
	{
		return f_ConcurrencyManager().f_ClampPriority(EPriority_NormalHighCPU);
	}

	struct CActorSequencer_Tests : NTest::CTest
	{
		void f_DoTests();
	};

	void CActorSequencer_Tests::f_DoTests()
	{
		DMibTestSuite("Priority") -> TCFuture<void>
		{
			TCActor<CSequencerHighCPUActor> Actor = fg_Construct();
			auto Priority = co_await Actor(&CSequencerHighCPUActor::f_QueuePriority);
			auto Expected = co_await Actor(&CSequencerHighCPUActor::f_ExpectedPriority);
			DMibExpect(Priority, ==, Expected);

			auto Slot = co_await Actor(&CSequencerHighCPUActor::f_Sequence);
			auto Waiting = Actor(&CSequencerHighCPUActor::f_Sequence).f_Call();
			auto nWaiting = co_await Actor(&CSequencerHighCPUActor::f_NumWaiting);
			DMibExpect(nWaiting, ==, umint(1));

			co_await fg_DestroySubscription(Slot);
			auto NextSlot = co_await fg_Move(Waiting);
			co_await fg_DestroySubscription(NextSlot);

			co_await fg_Move(Actor).f_Destroy();
			co_return {};
		};

		DMibTestSuite("Lifetime") -> TCFuture<void>
		{
			DMibTestCategory("SlotRetainsActor") -> TCFuture<void>
			{
				TCPromise<void> Deleted;
				TCActor<CSequencerLifetimeActor> Actor = fg_Construct(Deleted);
				TCWeakActor<CSequencerLifetimeActor> Weak = Actor;
				auto Slot = co_await Actor(&CSequencerLifetimeActor::f_Sequence);
				Actor.f_Clear();

				auto Result = co_await Weak(&CSequencerLifetimeActor::f_DestroyStarted).f_Wrap();
				DMibExpectTrue(bool(Result));
				if (Result)
					DMibExpectFalse(*Result);

				co_await fg_DestroySubscription(Slot);
				co_await Deleted.f_Future();
				co_return {};
			};

			DMibTestCategory("DestroyWaitsForSlot") -> TCFuture<void>
			{
				TCPromise<void> Deleted;
				TCActor<CSequencerLifetimeActor> Actor = fg_Construct(Deleted);
				auto Slot = co_await Actor(&CSequencerLifetimeActor::f_Sequence);
				auto Waiting = Actor(&CSequencerLifetimeActor::f_Sequence).f_Call();
				auto nWaiting = co_await Actor(&CSequencerLifetimeActor::f_NumWaiting);
				DMibExpect(nWaiting, ==, umint(1));

				auto Destroy = fg_Move(Actor).f_Destroy();
				auto Result = co_await fg_Move(Waiting).f_Wrap();
				DMibExpectFalse(bool(Result));
				DMibExpectFalse(Deleted.f_IsSet());

				co_await fg_DestroySubscription(Slot);
				co_await fg_Move(Destroy);
				co_await Deleted.f_Future();
				co_return {};
			};

			co_return {};
		};
	}

	DMibTestRegister(CActorSequencer_Tests, Malterlib::Concurrency);
}
