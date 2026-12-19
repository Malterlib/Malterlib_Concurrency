// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

#include <Mib/Storage/Optional>

namespace NMib::NConcurrency
{
	template <typename t_CParams>
	struct TCSafeCallParamsToFunctionPointerImpl;

	template <typename ...tp_CParams>
	struct TCSafeCallParamsToFunctionPointerImpl<NMeta::TCTypeList<tp_CParams...>>
	{
		using CType = NTraits::TCAddPointer<void (NTraits::TCRemoveQualifiers<NTraits::TCDecay<tp_CParams>> ...p_Params)>;
	};

	template <typename t_CParams>
	using TCSafeCallParamsToFunctionPointer = typename TCSafeCallParamsToFunctionPointerImpl<t_CParams>::CType;

	namespace NPrivate
	{
		template <typename t_CFunction>
		using TCCallSafeFunctionParams = typename NTraits::TCMemberFunctionPointerTraits<decltype(&t_CFunction::operator ())>::CParams;

		template <typename t_CFunction, typename ...tp_CParams>
		struct TCCallSafeIsValidFunction
		{
			static constexpr bool mc_Value = NTraits::cIsCallableWith<TCSafeCallParamsToFunctionPointer<TCCallSafeFunctionParams<t_CFunction>>, void (tp_CParams ...p_Params)>;
		};

		template <typename t_CType, typename ...tp_COptions, typename ...tp_CParams>
		struct TCCallSafeIsValidFunction<NStorage::TCSharedPointer<t_CType, tp_COptions...>, tp_CParams...>
		{
			static constexpr bool mc_Value = false;
		};
	}

	template <typename tf_CReturn, typename ...tfp_CStorageParams, typename tf_CFunction, typename ...tfp_CParams, umint ...tfp_Indices>
	DMibKeepsGivenFunction auto fg_CallSafeImpl(tf_CFunction &&_Function, NMeta::TCIndices<tfp_Indices...> const &_Indices, tfp_CParams && ...p_Params)
		requires NTraits::cIsCallableWith<TCSafeCallParamsToFunctionPointer<NMeta::TCTypeList<tfp_CStorageParams...>>, void (tfp_CParams ...p_CallParams)>
	{
		static_assert(NPrivate::TCIsFuture<tf_CReturn>::mc_Value || NPrivate::TCIsUnsafeFuture<tf_CReturn>::mc_Value || NPrivate::TCIsAsyncGenerator<tf_CReturn>::mc_Value);

		auto &ThreadLocal = fg_SystemThreadLocal();
		auto &PromiseThreadLocal = ThreadLocal.m_PromiseThreadLocal;

		struct DMibKeepsGivenFunction CState final : public CPromiseKeepAlive
		{
			CState(tf_CFunction &&_Function)
				: CPromiseKeepAlive(sizeof(*this))
				, m_Function(fg_Forward<tf_CFunction>(_Function))
			{
			}

			NTraits::TCDecay<tf_CFunction> m_Function;
		};

		auto pState = new CState(fg_Forward<tf_CFunction>(_Function));
		auto &State = *pState;

#if DMibEnableSafeCheck > 0
		bool bPreviousExpectCoroutineCall = PromiseThreadLocal.m_bExpectCoroutineCall;
		PromiseThreadLocal.m_bExpectCoroutineCall = true;
		auto Cleanup = g_OnScopeExit / [&]
			{
				PromiseThreadLocal.m_bExpectCoroutineCall = bPreviousExpectCoroutineCall;
			}
		;

		auto pPreviousExpectCoroutineCallSetConsumedBy = PromiseThreadLocal.m_pExpectCoroutineCallConsumedBy;
		PromiseThreadLocal.m_pExpectCoroutineCallConsumedBy = nullptr;

		auto bPreviousCaptureDebugException = PromiseThreadLocal.m_bCaptureDebugException;
		PromiseThreadLocal.m_bCaptureDebugException = true;

		auto bPreviousSafeCall = PromiseThreadLocal.m_bSafeCall;
		PromiseThreadLocal.m_bSafeCall = true;

		auto CleanupConsumedBy = g_OnScopeExit / [&]
			{
				PromiseThreadLocal.m_pExpectCoroutineCallConsumedBy = pPreviousExpectCoroutineCallSetConsumedBy;
				PromiseThreadLocal.m_bCaptureDebugException = bPreviousCaptureDebugException;
				PromiseThreadLocal.m_bSafeCall = bPreviousSafeCall;
			}
		;
#endif
		auto pPreviousKeepAlive = PromiseThreadLocal.m_pKeepAlive;
		PromiseThreadLocal.m_pKeepAlive = pState;

		auto CleanupConsumeKeepalive = g_OnScopeExit / [&]
			{
				if (PromiseThreadLocal.m_pKeepAlive)
				{
					DMibFastCheck(PromiseThreadLocal.m_pKeepAlive == pState);
					fg_DeleteObjectDefiniteType(NMemory::CDefaultAllocator(), pState);
				}
				PromiseThreadLocal.m_pKeepAlive = pPreviousKeepAlive;
			}
		;

#if DMibEnableSafeCheck > 0
		auto Return = State.m_Function(fg_Forward<tfp_CParams>(p_Params)...);
		DMibFastCheck
			(
				PromiseThreadLocal.m_bExpectCoroutineCall
				|| !PromiseThreadLocal.m_pExpectCoroutineCallConsumedBy
				|| Return.f_Debug_HasData(PromiseThreadLocal.m_pExpectCoroutineCallConsumedBy)
			)
		;
		return Return;
#else
		return State.m_Function(fg_Forward<tfp_CParams>(p_Params)...);
#endif
	}

	template <typename tf_CFunction, typename tf_FFunctor, typename ...tfp_CStorageParams, typename ...tfp_CParams>
	DMibKeepsGivenFunction mark_artificial inline_always auto fg_CallSafeGenericImpl(NMeta::TCTypeList<tfp_CStorageParams...> _TypeList, tf_FFunctor &&_fFunction, tfp_CParams && ...p_Params)
		requires NTraits::cIsCallableWith<TCSafeCallParamsToFunctionPointer<NMeta::TCTypeList<tfp_CStorageParams...>>, void (tfp_CParams ...p_CallParams)>
	{
		using FFunctionType = NTraits::TCRemoveReference<tf_CFunction>;
		using CReturn = NTraits::TCCallableReturnTypeFor<FFunctionType, void (tfp_CParams ...p_CallParams)>;
		return fg_CallSafeImpl<CReturn, tfp_CStorageParams...>
			(
				fg_Forward<tf_FFunctor>(_fFunction)
				, NMeta::TCConsecutiveIndices<sizeof...(tfp_CParams)>()
				, fg_Forward<tfp_CParams>(p_Params)...
			)
		;
	}

	template <typename tf_FFunction, typename ...tfp_CParams>
	DMibRunsGivenFunction DMibKeepsGivenFunction mark_artificial inline_always auto fg_CallSafe(DMibRunsGivenFunctionBeforeCompletion tf_FFunction &&_fFunction, tfp_CParams && ...p_Params)
		requires (NPrivate::TCCallSafeIsValidFunction<NTraits::TCRemoveReferenceAndQualifiers<tf_FFunction>, tfp_CParams...>::mc_Value)
	{
		using FFunctionType = NTraits::TCRemoveReferenceAndQualifiers<tf_FFunction>;
		return fg_CallSafeGenericImpl<tf_FFunction>(typename NPrivate::TCCallSafeFunctionParams<FFunctionType>(), fg_Forward<tf_FFunction>(_fFunction), fg_Forward<tfp_CParams>(p_Params)...);
	}

	template <typename tf_CFunction, typename ...tfp_CParams>
	DMibRunsGivenFunction DMibKeepsGivenFunction mark_artificial inline_always auto fg_CallSafe
		(
			DMibRunsGivenFunctionBeforeCompletion NStorage::TCSharedPointer<tf_CFunction> const &_pFunction
			, tfp_CParams && ...p_Params
		)
		requires (NPrivate::TCCallSafeIsValidFunction<NTraits::TCRemoveReferenceAndQualifiers<tf_CFunction>, tfp_CParams...>::mc_Value)
	{
		using FFunctionType = NTraits::TCRemoveReferenceAndQualifiers<tf_CFunction>;
		return fg_CallSafeGenericImpl<tf_CFunction>(typename NPrivate::TCCallSafeFunctionParams<FFunctionType>(), _pFunction, fg_Forward<tfp_CParams>(p_Params)...);
	}

	template <typename tf_FFunction, typename ...tfp_CParams>
	DMibRunsGivenFunction auto fg_CallSafeDispatchedOn(TCActor<CActor> &&_Actor, tf_FFunction &&_fFunction, tfp_CParams && ...p_Params)
	{
		using CReturn = NTraits::TCDecay<decltype(fg_CallSafe(fg_Forward<tf_FFunction>(_fFunction), fg_Forward<tfp_CParams>(p_Params)...))>;
		using CStrippedReturn = typename NPrivate::TCIsFuture<CReturn>::CType;
		return g_Dispatch(_Actor) / [fFunction = fg_Forward<tf_FFunction>(_fFunction), ...Params = fg_Forward<tfp_CParams>(p_Params)]() mutable -> TCFuture<CStrippedReturn>
			{
				if constexpr (NPrivate::TCIsFuture<CReturn>::mc_Value)
					co_return co_await fg_CallSafe(fg_Move(fFunction), fg_Move(Params)...);
				else
					co_return fg_CallSafe(fg_Move(fFunction), fg_Move(Params)...);
			}
		;
	}

	template <typename tf_FFunction, typename ...tfp_CParams>
	DMibRunsGivenFunction auto fg_CallSafeDispatched(tf_FFunction &&_fFunction, tfp_CParams && ...p_Params)
	{
		return fg_CallSafeDispatchedOn(fg_CurrentActor(), fg_Forward<tf_FFunction>(_fFunction), fg_Forward<tfp_CParams>(p_Params)...);
	}
}
