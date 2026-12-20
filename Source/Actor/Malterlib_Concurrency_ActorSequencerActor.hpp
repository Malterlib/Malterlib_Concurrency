// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

#include <Mib/Concurrency/ActorSubscription>

namespace NMib::NConcurrency
{
	template <typename t_CReturnType, EPriority t_Priority>
	TCActorSequencerActor<t_CReturnType, t_Priority>::TCActorSequencerActor(NStr::CStr const &_Name, umint _MaxConcurrency)
		: mp_MaxConcurrency(_MaxConcurrency)
		, mp_Name(_Name)
	{
	}

	template <typename t_CReturnType, EPriority t_Priority>
	umint TCActorSequencerActor<t_CReturnType, t_Priority>::f_NumWaiting() const
	{
		return mp_ToSequence.f_GetLen();
	}

	template <typename t_CReturnType, EPriority t_Priority>
	TCFuture<CActorSubscription> TCActorSequencerActor<t_CReturnType, t_Priority>::f_Sequence()
	{
		using namespace NStr;

		if (f_IsDestroyed())
			co_return DMibErrorInstance("Sequencer '{}' has been aborted"_f << mp_Name);

		TCPromiseFuturePair<CActorSubscription> Promise;

		auto &ToSequence = mp_ToSequence.f_Insert(CToSequenceEntry{});
		ToSequence.m_fToSequence = [Promise = Promise.m_Promise](CActorSubscription _DoneSubscription) -> TCFuture<t_CReturnType>
			{
				if (!Promise.f_IsSet())
					Promise.f_SetResult(fg_Move(_DoneSubscription));

				if constexpr (NTraits::cIsSame<t_CReturnType, void>)
					co_return {};
				else if constexpr (NTraits::cIsTrivialllyDefaultConstructible<t_CReturnType>)
					co_return t_CReturnType{};
				else
					co_return DMibErrorInstance("Value");
			}
		;

		ToSequence.m_Promise.f_Future() > [Promise = fg_Move(Promise.m_Promise)](TCAsyncResult<t_CReturnType> &&_Result)
			{
				if (!Promise.f_IsSet() && !_Result)
					Promise.f_SetException(fg_Move(_Result));
			}
		;

		fp_ProcessSequence();

		co_return co_await fg_Move(Promise.m_Future);
	}

	template <typename t_CReturnType, EPriority t_Priority>
	TCFuture<CActorSubscription> TCActorSequencerActor<t_CReturnType, t_Priority>::f_TrySequence(bool _bCanSkip)
	{
		if (_bCanSkip && mp_nRunning >= mp_MaxConcurrency)
			co_return {};

		co_return co_await f_Sequence();
	}

	template <typename t_CReturnType, EPriority t_Priority>
	TCFuture<t_CReturnType> TCActorSequencerActor<t_CReturnType, t_Priority>::f_RunSequenced(TCActorFunctorWeak<TCFuture<t_CReturnType> (CActorSubscription _DoneSubscription)> _fToSequence)
	{
		using namespace NStr;

		TCPromiseFuturePair<t_CReturnType> Promise;

		if (f_IsDestroyed())
			co_return DMibErrorInstance("Sequencer '{}' has been aborted"_f << mp_Name);

		auto &ToSequence = mp_ToSequence.f_Insert(CToSequenceEntry{fg_Move(Promise.m_Promise)});
		ToSequence.m_fToSequence = [fToSequence = fg_Move(_fToSequence)](CActorSubscription &&_DoneSubscription) mutable -> TCFuture<t_CReturnType>
			{
				return fg_Move(fToSequence)(fg_Move(_DoneSubscription));
			}
		;

		fp_ProcessSequence();

		co_return co_await fg_Move(Promise.m_Future);
	}

	template <typename t_CReturnType, EPriority t_Priority>
	TCActorSequencerActor<t_CReturnType, t_Priority>::~TCActorSequencerActor()
	{
		using namespace NStr;

		for (auto &ToSequence : mp_ToSequence)
			ToSequence.m_Promise.f_SetException(DMibErrorInstance("Actor sequencer '{}' went out of scope"_f << mp_Name));
		mp_ToSequence.f_Clear();
	}

	template <typename t_CReturnType, EPriority t_Priority>
	TCFuture<void> TCActorSequencerActor<t_CReturnType, t_Priority>::fp_Destroy()
	{
		using namespace NStr;

		for (auto &ToSequence : mp_ToSequence)
			ToSequence.m_Promise.f_SetException(DMibErrorInstance("Actor sequencer '{}' aborted"_f << mp_Name));

		mp_ToSequence.f_Clear();

		if (mp_nRunning)
		{
			TCPromiseFuturePair<void> AbortPromise;
			mp_AbortPromise = fg_Move(AbortPromise.m_Promise);
			return fg_Move(AbortPromise.m_Future);
		}
		else
			return g_Void;
	}

	template <typename t_CReturnType, EPriority t_Priority>
	void TCActorSequencerActor<t_CReturnType, t_Priority>::fp_ProcessSequence()
	{
		if (mp_ToSequence.f_IsEmpty() || mp_nRunning >= mp_MaxConcurrency)
			return;

		++mp_nRunning;

		auto ToSequence = mp_ToSequence.f_Pop();
		auto Promise = ToSequence.m_Promise;
		ToSequence.m_fToSequence
			(
				// The release callback must retain the sequencer so its weak dispatch remains valid after the last external owner leaves.
				g_ActorSubscription / [this, KeepAlive = TCActor<>(self)]
				{
					--mp_nRunning;

					if (f_IsDestroyed())
					{
						if (mp_nRunning == 0)
						{
							if (mp_AbortPromise && !(*mp_AbortPromise).f_IsSet())
								(*mp_AbortPromise).f_SetResult();
						}
						return;
					}

					fp_ProcessSequence();
				}
			)
			> [Promise = fg_Move(Promise)](TCAsyncResult<t_CReturnType> &&_Result)
			{
				Promise.f_SetResult(fg_Move(_Result));
			}
		;
	}

	template <typename t_CReturnType, EPriority t_Priority>
	TCSequencer<t_CReturnType, t_Priority>::TCSequencer(NStr::CStr const &_Name, umint _MaxConcurrency)
		: mp_Actor(fg_Construct(_Name, _MaxConcurrency))
		, mp_Name(_Name)
	{
	}

	template <typename t_CReturnType, EPriority t_Priority>
	TCFuture<void> TCSequencer<t_CReturnType, t_Priority>::f_Destroy() &&
	{
		using namespace NStr;

		if (mp_Actor)
			return fg_Move(mp_Actor).f_Destroy();

		return DMibErrorInstance("Sequencer '{}' has been aborted"_f << mp_Name);
	}

	template <typename t_CReturnType, EPriority t_Priority>
	TCFuture<t_CReturnType> TCSequencer<t_CReturnType, t_Priority>::f_RunSequenced(TCActorFunctorWeak<TCFuture<t_CReturnType> (CActorSubscription _DoneSubscription)> _fToSequence)
	{
		using namespace NStr;

		if (mp_Actor)
			return mp_Actor(&TCActorSequencerActor<t_CReturnType, t_Priority>::f_RunSequenced, fg_Move(_fToSequence));

		return DMibErrorInstance("Sequencer '{}' has been aborted"_f << mp_Name);
	}

	template <typename t_CReturnType, EPriority t_Priority>
	TCFuture<CActorSubscription> TCSequencer<t_CReturnType, t_Priority>::f_Sequence()
	{
		using namespace NStr;

		if (mp_Actor)
			return mp_Actor(&TCActorSequencerActor<t_CReturnType, t_Priority>::f_Sequence);

		return DMibErrorInstance("Sequencer '{}' has been aborted"_f << mp_Name);
	}

	template <typename t_CReturnType, EPriority t_Priority>
	TCFuture<CActorSubscription> TCSequencer<t_CReturnType, t_Priority>::f_TrySequence(bool _bCanSkip)
	{
		using namespace NStr;

		if (mp_Actor)
			return mp_Actor(&TCActorSequencerActor<t_CReturnType, t_Priority>::f_TrySequence, _bCanSkip);

		return DMibErrorInstance("Sequencer '{}' has been aborted"_f << mp_Name);
	}

	template <typename t_CReturnType, EPriority t_Priority>
	TCFuture<umint> TCSequencer<t_CReturnType, t_Priority>::f_NumWaiting() const
	{
		using namespace NStr;

		if (mp_Actor)
			return mp_Actor(&TCActorSequencerActor<t_CReturnType, t_Priority>::f_NumWaiting);

		return DMibErrorInstance("Sequencer '{}' has been aborted"_f << mp_Name);
	}
}
