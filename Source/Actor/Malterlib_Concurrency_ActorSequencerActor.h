// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

#include <Mib/Core/Core>
#include <Mib/Storage/Optional>
#include <Mib/Concurrency/ActorFunctorWeak>

namespace NMib::NConcurrency
{
	// t_Priority is the queue it runs on. An actor of the same priority that awaits it can then usually run it on its own thread
	template <typename t_CReturnType, EPriority t_Priority = EPriority_Normal>
	struct TCActorSequencerActor : public CActor
	{
		TCActorSequencerActor(NStr::CStr const &_Name, umint _MaxConcurrency = 1);
		~TCActorSequencerActor();

		TCActorSequencerActor(TCActorSequencerActor &&_Other) = default;
		TCActorSequencerActor(TCActorSequencerActor const &_Other) = delete;

		TCActorSequencerActor &operator = (TCActorSequencerActor &&_Other) = default;
		TCActorSequencerActor &operator = (TCActorSequencerActor const &_Other) = delete;

		TCFuture<t_CReturnType> f_RunSequenced(TCActorFunctorWeak<TCFuture<t_CReturnType> (CActorSubscription _DoneSubscription)> _fToSequence);
		TCFuture<CActorSubscription> f_Sequence();
		TCFuture<CActorSubscription> f_TrySequence(bool _bCanSkip);
		umint f_NumWaiting() const;

		static constexpr EPriority mc_Priority = t_Priority;
		static_assert(t_Priority < EPriority_Max, "EPriority_Max counts the priorities and has no queue");

	private:
		struct CToSequenceEntry
		{
			TCPromise<t_CReturnType> m_Promise;
			NFunction::TCFunctionMovable<TCFuture<t_CReturnType> (CActorSubscription &&_DoneSubscription)> m_fToSequence;
		};

		void fp_ProcessSequence();
		TCFuture<void> fp_Destroy() override;

		NContainer::TCLinkedList<CToSequenceEntry> mp_ToSequence;
		NStorage::TCOptional<TCPromise<void>> mp_AbortPromise;
		NStr::CStr mp_Name;
		umint mp_MaxConcurrency = 1;
		umint mp_nRunning = 0;
	};

	template <typename t_CReturnType, EPriority t_Priority = EPriority_Normal>
	struct TCSequencer
	{
		TCSequencer(NStr::CStr const &_Name, umint _MaxConcurrency = 1);

		TCFuture<void> f_Destroy() &&;
		TCFuture<t_CReturnType> f_RunSequenced(TCActorFunctorWeak<TCFuture<t_CReturnType> (CActorSubscription _DoneSubscription)> _fToSequence);
		TCFuture<CActorSubscription> f_Sequence();
		TCFuture<CActorSubscription> f_TrySequence(bool _bCanSkip = true);
		TCFuture<umint> f_NumWaiting() const;

	private:
		TCActor<TCActorSequencerActor<t_CReturnType, t_Priority>> mp_Actor;
		NStr::CStr mp_Name;
	};

	using CSequencer = TCSequencer<void>;
}

#ifndef DMibPNoShortCuts
using namespace NMib::NConcurrency;
#endif

#include "Malterlib_Concurrency_ActorSequencerActor.hpp"
#include "Malterlib_Concurrency_ActorSequencerActor_Instantiated.hpp"
