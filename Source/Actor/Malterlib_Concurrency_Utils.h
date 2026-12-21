// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

namespace NMib::NConcurrency
{
	struct CCanDestroyTracker
	{
		struct CCanDestroyResultFunctor
		{
			CCanDestroyResultFunctor(CCanDestroyResultFunctor &&_fOther);
			CCanDestroyResultFunctor(CCanDestroyResultFunctor const &_fOther);
			CCanDestroyResultFunctor(NStorage::TCSharedPointer<CCanDestroyTracker> &&_pThis);

			void operator () (TCAsyncResult<void> &&_Result);

			NStorage::TCSharedPointer<CCanDestroyTracker> m_pThis;
		};

		CCanDestroyTracker();
		~CCanDestroyTracker();

		TCFuture<void> f_Future() const;
		CCanDestroyResultFunctor f_Track();

		NStorage::CIntrusiveRefCount m_RefCount;
		TCPromise<void> m_Promise;
	};

	template <typename tf_CType>
	TCFuture<NContainer::TCVector<TCAsyncResult<tf_CType>>> fg_AllDoneWrapped(NContainer::TCVector<TCFuture<tf_CType>> &_Futures);

	template <typename tf_CType>
	TCFuture<NContainer::TCVector<tf_CType>> fg_AllDone(NContainer::TCVector<TCFuture<tf_CType>> &_Futures);

	template <typename tf_CType, typename tf_FOnResult = NFunction::TCFunction<void (tf_CType const &_Value)>>
	void fg_CombineResults
		(
			NContainer::TCVector<TCAsyncResult<tf_CType>> &&_Results
			, DMibRunsGivenFunctionInPlace tf_FOnResult &&_fOnResult = [](tf_CType const &_Value)
			{
			}
		)
	;

	template <typename tf_FOnResult = NFunction::TCFunction<void ()>>
	void fg_CombineResults
		(
			NContainer::TCVector<TCAsyncResult<void>> &&_Results
			, DMibRunsGivenFunctionInPlace tf_FOnResult &&_fOnResult = []()
			{
			}
		)
	;

	template <typename tf_CReturn, typename tf_CType, typename tf_FOnResult = NFunction::TCFunction<void (tf_CType const &_Value)>>
	auto fg_CombineResults
		(
			TCPromise<tf_CReturn> const &_Promise
			, TCAsyncResult<NContainer::TCVector<TCAsyncResult<tf_CType>>> &&_Results
			, DMibRunsGivenFunctionInPlace tf_FOnResult &&_fOnResult = [](tf_CType const &_Value)
			{
			}
		)
		-> bool
	;

	template <typename tf_CReturn, typename tf_FOnResult = NFunction::TCFunction<void ()>>
	auto fg_CombineResults
		(
			TCPromise<tf_CReturn> const &_Promise
			, TCAsyncResult<NContainer::TCVector<TCAsyncResult<void>>> &&_Results
			, DMibRunsGivenFunctionInPlace tf_FOnResult &&_fOnResult = []
			{
			}
		)
		-> bool
	;

	template <typename tf_CType, typename tf_FOnResult = NFunction::TCFunction<void (tf_CType const &_Value)>>
	auto fg_CombineResults
		(
			TCPromise<void> const &_Promise
			, TCAsyncResult<NContainer::TCVector<TCAsyncResult<tf_CType>>> &&_Results
			, DMibRunsGivenFunctionInPlace tf_FOnResult &&_fOnResult = [](tf_CType const &_Value)
			{
			}
		)
		-> bool
	;

	template <typename tf_FOnResult = NFunction::TCFunction<void ()>>
	auto fg_CombineResults
		(
			TCPromise<void> const &_Promise
			, TCAsyncResult<NContainer::TCVector<TCAsyncResult<void>>> &&_Results
			, DMibRunsGivenFunctionInPlace tf_FOnResult &&_fOnResult = []
			{
			}
		)
		-> bool
	;

	template <typename tf_CReturn, typename tf_CType, typename tf_FOnResult = NFunction::TCFunction<void (tf_CType const &_Value)>>
	auto fg_CombineResults
		(
			TCPromise<tf_CReturn> const &_Promise
			, NContainer::TCVector<TCAsyncResult<tf_CType>> &&_Results
			, DMibRunsGivenFunctionInPlace tf_FOnResult &&_fOnResult = [](tf_CType const &_Value)
			{
			}
		)
		-> bool
	;

	template <typename tf_CReturn, typename tf_FOnResult = NFunction::TCFunction<void ()>>
	auto fg_CombineResults
		(
			TCPromise<tf_CReturn> const &_Promise
			, NContainer::TCVector<TCAsyncResult<void>> &&_Results
			, DMibRunsGivenFunctionInPlace tf_FOnResult &&_fOnResult = []
			{
			}
		)
		-> bool
	;

	template <typename tf_CType, typename tf_FOnResult = NFunction::TCFunction<void (tf_CType const &_Value)>>
	auto fg_CombineResults
		(
			TCPromise<void> const &_Promise
			, NContainer::TCVector<TCAsyncResult<tf_CType>> &&_Results
			, DMibRunsGivenFunctionInPlace tf_FOnResult &&_fOnResult = [](tf_CType const &_Value)
			{
			}
		)
		-> bool
	;

	template <typename tf_FOnResult = NFunction::TCFunction<void ()>>
	auto fg_CombineResults
		(
			TCPromise<void> const &_Promise
			, NContainer::TCVector<TCAsyncResult<void>> &&_Results
			, DMibRunsGivenFunctionInPlace tf_FOnResult &&_fOnResult = []
			{
			}
		)
		-> bool
	;

	template <typename tf_CKey, typename tf_CType, typename tf_FOnResult = NFunction::TCFunction<void (tf_CKey const &_Key, tf_CType const &_Value)>>
	void fg_CombineResults
		(
			NContainer::TCMap<tf_CKey, TCAsyncResult<tf_CType>> &&_Results
			, DMibRunsGivenFunctionInPlace tf_FOnResult &&_fOnResult = [](tf_CKey const &_Key, tf_CType const &_Value)
			{
			}
		)
	;

	template <typename tf_CKey, typename tf_FOnResult = NFunction::TCFunction<void (tf_CKey const &_Key)>>
	void fg_CombineResults
		(
			NContainer::TCMap<tf_CKey, TCAsyncResult<void>> &&_Results
			, DMibRunsGivenFunctionInPlace tf_FOnResult &&_fOnResult = [](tf_CKey const &_Key)
			{
			}
		)
	;

	template <typename tf_CKey, typename tf_CReturn, typename tf_CType, typename tf_FOnResult = NFunction::TCFunction<void (tf_CKey const &_Key, tf_CType const &_Value)>>
	auto fg_CombineResults
		(
			TCPromise<tf_CReturn> const &_Promise
			, TCAsyncResult<NContainer::TCMap<tf_CKey, TCAsyncResult<tf_CType>>> &&_Results
			, DMibRunsGivenFunctionInPlace tf_FOnResult &&_fOnResult = [](tf_CKey const &_Key, tf_CType const &_Value)
			{
			}
		)
		-> bool
	;

	template <typename tf_CKey, typename tf_CReturn, typename tf_FOnResult = NFunction::TCFunction<void (tf_CKey const &_Key)>>
	auto fg_CombineResults
		(
			TCPromise<tf_CReturn> const &_Promise
			, TCAsyncResult<NContainer::TCMap<tf_CKey, TCAsyncResult<void>>> &&_Results
			, DMibRunsGivenFunctionInPlace tf_FOnResult &&_fOnResult = [](tf_CKey const &_Key)
			{
			}
		)
		-> bool
	;

	template <typename tf_CKey, typename tf_CType, typename tf_FOnResult = NFunction::TCFunction<void (tf_CKey const &_Key, tf_CType const &_Value)>>
	auto fg_CombineResults
		(
			TCPromise<void> const &_Promise
			, TCAsyncResult<NContainer::TCMap<tf_CKey, TCAsyncResult<tf_CType>>> &&_Results
			, DMibRunsGivenFunctionInPlace tf_FOnResult &&_fOnResult = [](tf_CKey const &_Key, tf_CType const &_Value)
			{
			}
		)
		-> bool
	;

	template <typename tf_CKey, typename tf_FOnResult = NFunction::TCFunction<void (tf_CKey const &_Key)>>
	auto fg_CombineResults
		(
			TCPromise<void> const &_Promise
			, TCAsyncResult<NContainer::TCMap<tf_CKey, TCAsyncResult<void>>> &&_Results
			, DMibRunsGivenFunctionInPlace tf_FOnResult &&_fOnResult = [](tf_CKey const &_Key)
			{
			}
		)
		-> bool
	;

	template <typename tf_CKey, typename tf_CReturn, typename tf_CType, typename tf_FOnResult = NFunction::TCFunction<void (tf_CKey const &_Key, tf_CType const &_Value)>>
	auto fg_CombineResults
		(
			TCPromise<tf_CReturn> const &_Promise
			, NContainer::TCMap<tf_CKey, TCAsyncResult<tf_CType>> &&_Results
			, DMibRunsGivenFunctionInPlace tf_FOnResult &&_fOnResult = [](tf_CKey const &_Key, tf_CType const &_Value)
			{
			}
		)
		-> bool
	;

	template <typename tf_CKey, typename tf_CReturn, typename tf_FOnResult = NFunction::TCFunction<void (tf_CKey const &_Key)>>
	auto fg_CombineResults
		(
			TCPromise<tf_CReturn> const &_Promise
			, NContainer::TCMap<tf_CKey, TCAsyncResult<void>> &&_Results
			, DMibRunsGivenFunctionInPlace tf_FOnResult &&_fOnResult = [](tf_CKey const &_Key)
			{
			}
		)
		-> bool
	;

	template <typename tf_CKey, typename tf_CType, typename tf_FOnResult = NFunction::TCFunction<void (tf_CKey const &_Key, tf_CType const &_Value)>>
	auto fg_CombineResults
		(
			TCPromise<void> const &_Promise
			, NContainer::TCMap<tf_CKey, TCAsyncResult<tf_CType>> &&_Results
			, DMibRunsGivenFunctionInPlace tf_FOnResult &&_fOnResult = [](tf_CKey const &_Key, tf_CType const &_Value)
			{
			}
		)
		-> bool
	;

	template <typename tf_CKey, typename tf_FOnResult = NFunction::TCFunction<void (tf_CKey const &_Key)>>
	auto fg_CombineResults
		(
			TCPromise<void> const &_Promise
			, NContainer::TCMap<tf_CKey, TCAsyncResult<void>> &&_Results
			, DMibRunsGivenFunctionInPlace tf_FOnResult &&_fOnResult = [](tf_CKey const &_Key)
			{
			}
		)
		-> bool
	;
}

#include "Malterlib_Concurrency_Unwrap.h"
#include "Malterlib_Concurrency_Utils.hpp"

#include "Malterlib_Concurrency_FutureMap.h"
#include "Malterlib_Concurrency_FutureVector.h"
#include "Malterlib_Concurrency_FutureQueue.h"
