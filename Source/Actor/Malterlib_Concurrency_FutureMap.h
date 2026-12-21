// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

namespace NMib::NConcurrency
{
	template <typename t_CKey, typename t_CValue>
	struct TCFutureMap;

	template <typename tf_CKey, typename tf_CValue>
	TCFuture<NContainer::TCMap<tf_CKey, TCAsyncResult<tf_CValue>>> fg_AllDoneWrapped(TCFutureMap<tf_CKey, tf_CValue> &_Futures);

	template <typename tf_CKey, typename tf_CValue>
	TCFuture<NContainer::TCMap<tf_CKey, TCAsyncResult<tf_CValue>>> fg_AllDoneWrapped(TCFutureMap<tf_CKey, tf_CValue> &&_Futures);

	template <typename tf_CKey, typename tf_CValue>
	TCFuture<NContainer::TCMap<tf_CKey, tf_CValue>> fg_AllDone(TCFutureMap<tf_CKey, tf_CValue> &_Futures);

	template <typename tf_CKey, typename tf_CValue>
	TCFuture<NContainer::TCMap<tf_CKey, tf_CValue>> fg_AllDone(TCFutureMap<tf_CKey, tf_CValue> &&_Futures);

	template <typename tf_CKey>
	TCFuture<NContainer::TCSet<tf_CKey>> fg_AllDone(TCFutureMap<tf_CKey, void> &_Futures);

	template <typename tf_CKey>
	TCFuture<NContainer::TCSet<tf_CKey>> fg_AllDone(TCFutureMap<tf_CKey, void> &&_Futures);

	template <typename t_CKey, typename t_CValue, typename t_CForwardKey>
	struct TCFutureMapBoundKey
	{
		TCFutureMap<t_CKey, t_CValue> &m_This;
		t_CForwardKey m_Key;
	};

	template <typename t_CKey, typename t_CValue>
	struct TCFutureMap final
	{
		TCFutureMap();
		~TCFutureMap();
		bool f_IsEmpty() const;

		template <typename tf_CKey>
		auto operator [] (DMibKeepsArgument tf_CKey &&_Key) -> TCFutureMapBoundKey<t_CKey, t_CValue, tf_CKey &&>;

	private:
		template <typename tf_CKey, typename tf_CValue>
		friend TCFuture<NContainer::TCMap<tf_CKey, TCAsyncResult<tf_CValue>>> fg_AllDoneWrapped(TCFutureMap<tf_CKey, tf_CValue> &_Futures);
		template <typename tf_CKey, typename tf_CValue>
		friend TCFuture<NContainer::TCMap<tf_CKey, TCAsyncResult<tf_CValue>>> fg_AllDoneWrapped(TCFutureMap<tf_CKey, tf_CValue> &&_Futures);

		template <typename tf_CKey, typename tf_CValue>
		friend TCFuture<NContainer::TCMap<tf_CKey, tf_CValue>> fg_AllDone(TCFutureMap<tf_CKey, tf_CValue> &_Futures);
		template <typename tf_CKey, typename tf_CValue>
		friend TCFuture<NContainer::TCMap<tf_CKey, tf_CValue>> fg_AllDone(TCFutureMap<tf_CKey, tf_CValue> &&_Futures);

		template <typename tf_CKey>
		friend TCFuture<NContainer::TCSet<tf_CKey>> fg_AllDone(TCFutureMap<tf_CKey, void> &_Futures);

		template <typename tf_CKey>
		friend TCFuture<NContainer::TCSet<tf_CKey>> fg_AllDone(TCFutureMap<tf_CKey, void> &&_Futures);

		template <typename t_CReturnValue2>
		friend struct TCFuture;

		template <typename t_CReturn2, typename t_CActor2, typename t_FFunctionPointer2, CBindActorOptions t_BindOptions2, bool t_bByValue2, typename ...tp_CParams2>
		friend struct TCBoundActorCall;

		struct CInternal final
		{
			CInternal();
			~CInternal();

			TCFuture<NContainer::TCMap<t_CKey, TCAsyncResult<t_CValue>>> f_GetResults();

		private: // NOLINT(malterlib-member-order): m_RefCount keeps its cache line after the private data members
			friend struct TCFutureMap;

			void fp_TransferResults();

			NContainer::TCMap<t_CKey, TCAsyncResult<t_CValue>> mp_Results;
			TCPromise<NContainer::TCMap<t_CKey, TCAsyncResult<t_CValue>>> mp_GetResultsPromise;

		public: // NOLINT(malterlib-member-order): m_RefCount keeps its cache line after the private data members
			align_cacheline NStorage::CIntrusiveRefCount m_RefCount;
		};

		struct CResultReceived final
		{
			CResultReceived(TCAsyncResult<t_CValue> &_Result, NStorage::TCSharedPointer<CInternal> const &_pInternal);
			void operator () (TCAsyncResult<t_CValue> &&_Result) const;

		private:
			TCAsyncResult<t_CValue> &mp_Result;
			NStorage::TCSharedPointer<CInternal> mp_pInternal;
		};

		template <typename tf_CKey>
		CResultReceived fp_AddResult(tf_CKey &&_Key);

		auto fp_GetResults();

		TCFuture<NContainer::TCMap<t_CKey, t_CValue>> fp_GetUnwrappedResults()
			requires (!NTraits::cIsVoid<t_CValue>)
		;

		TCFuture<NContainer::TCSet<t_CKey>> fp_GetUnwrappedResults()
			requires (NTraits::cIsVoid<t_CValue>)
		;

		NStorage::TCSharedPointer<CInternal> mp_pInternal;
	};
}

#include "Malterlib_Concurrency_FutureMap.hpp"
