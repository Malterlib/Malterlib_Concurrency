// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

namespace NMib::NConcurrency
{
	template <typename t_CActor = CActor>
	struct TCWeakActor
	{
		using CActorInternal = TCActorInternal<t_CActor>;
		using CContainedActor = t_CActor;
		using CNonWeak = TCActor<t_CActor>;
		using CWeak = TCWeakActor;

		TCWeakActor();
		~TCWeakActor();
		TCWeakActor(TCActorHolderSharedPointer<CActorInternal> const &_pActor);
		TCWeakActor(TCActorHolderSharedPointer<CActorInternal> &&_pActor);
		TCWeakActor(TCActorHolderWeakPointer<CActorInternal> const &_pActor);
		TCWeakActor(TCActorHolderWeakPointer<CActorInternal> &&_pActor);
		TCWeakActor(TCWeakActor const &_Other);
		TCWeakActor(TCWeakActor &&_Other);

		template <typename tf_CActor>
		DMibSuppressUndefinedSanitizer TCWeakActor(TCWeakActor<tf_CActor> const &_Other);
		template <typename tf_CActor>
		DMibSuppressUndefinedSanitizer TCWeakActor(TCWeakActor<tf_CActor> &&_Other);
		template <typename tf_CActor>
		DMibSuppressUndefinedSanitizer explicit TCWeakActor(TCActor<tf_CActor> const &_Other);
		template <typename tf_CActor>
		DMibSuppressUndefinedSanitizer explicit TCWeakActor(TCActor<tf_CActor> &&_Other);

		TCWeakActor(TCActor<t_CActor> const &_Other);
		TCWeakActor(TCActor<t_CActor> &&_Other);

		TCWeakActor &operator = (TCActorHolderSharedPointer<CActorInternal> const &_pActor);
		TCWeakActor &operator = (TCActorHolderSharedPointer<CActorInternal> &&_pActor);
		TCWeakActor &operator = (TCActorHolderWeakPointer<CActorInternal> const &_pActor);
		TCWeakActor &operator = (TCActorHolderWeakPointer<CActorInternal> &&_pActor);
		TCWeakActor &operator = (TCWeakActor const &_Other);
		TCWeakActor &operator = (TCWeakActor &&_Other);

		template <typename tf_CActor>
		DMibSuppressUndefinedSanitizer TCWeakActor &operator = (TCWeakActor<tf_CActor> const &_Other);
		template <typename tf_CActor>
		DMibSuppressUndefinedSanitizer TCWeakActor &operator = (TCWeakActor<tf_CActor> &&_Other);
		template <typename tf_CActor>
		DMibSuppressUndefinedSanitizer TCWeakActor &operator = (TCActor<tf_CActor> const &_Other);
		template <typename tf_CActor>
		DMibSuppressUndefinedSanitizer TCWeakActor &operator = (TCActor<tf_CActor> &&_Other);

		void f_Clear();
		bool f_IsEmpty() const;

		TCActor<t_CActor> f_Lock() const;

		TCActorHolderWeakPointer<CActorInternal> &f_Unsafe_AccessInternal();

		template <typename tf_CActor>
		COrdering_Strong operator <=> (TCWeakActor<tf_CActor> const &_Right) const noexcept;
		template <typename tf_CActor>
		COrdering_Strong operator <=> (TCActor<tf_CActor> const &_Right) const noexcept;

		template <typename tf_CActor>
		bool operator == (TCWeakActor<tf_CActor> const &_Right) const noexcept;
		template <typename tf_CActor>
		bool operator == (TCActor<tf_CActor> const &_Right) const noexcept;

		inline_small explicit operator bool () const;

		template <typename tf_FMemberFunction, typename ...tfp_CCallParams>
		auto operator () (tf_FMemberFunction &&_fMemberFunction, tfp_CCallParams && ...p_CallParams) const &
			-> TCBoundActorCall<NPrivate::TCFutureReturn<tf_FMemberFunction>, TCWeakActor<t_CActor> const &, tf_FMemberFunction, CBindActorOptions::fs_Default(), false, tfp_CCallParams...>
			requires cActorCallableWith<tf_FMemberFunction, t_CActor, tfp_CCallParams...>
		;

		template <typename tf_FMemberFunction, typename ...tfp_CCallParams>
		auto operator () (tf_FMemberFunction &&_fMemberFunction, tfp_CCallParams && ...p_CallParams) &&
			-> TCBoundActorCall<NPrivate::TCFutureReturn<tf_FMemberFunction>, TCWeakActor<t_CActor> &&, tf_FMemberFunction, CBindActorOptions::fs_Default(), false, tfp_CCallParams...>
			requires cActorCallableWith<tf_FMemberFunction, t_CActor, tfp_CCallParams...>
		;

		template <auto tf_fFunctionPointer, CBindActorOptions tf_BindOptions = CBindActorOptions{}, typename ...tfp_CCallParams>
		auto f_Bind(tfp_CCallParams && ...p_CallParams) const &
			-> TCBoundActorCall
			<
				NPrivate::TCFutureReturn<decltype(tf_fFunctionPointer)>
				, TCWeakActor<t_CActor> const &
				, decltype(tf_fFunctionPointer)
				, CBindActorOptions(tf_BindOptions.m_CallType, NPrivate::gc_VirtualCallDetection<tf_fFunctionPointer, tf_BindOptions.m_VirtualCall>)
				, false
				, tfp_CCallParams...
			>
			requires cActorCallableWithFunctor<tf_fFunctionPointer, t_CActor, tfp_CCallParams...>
		;

		template <auto tf_fFunctionPointer, CBindActorOptions tf_BindOptions = CBindActorOptions{}, typename ...tfp_CCallParams>
		auto f_Bind(tfp_CCallParams && ...p_CallParams) &&
			-> TCBoundActorCall
			<
				NPrivate::TCFutureReturn<decltype(tf_fFunctionPointer)>
				, TCWeakActor<t_CActor> &&
				, decltype(tf_fFunctionPointer)
				, CBindActorOptions(tf_BindOptions.m_CallType, NPrivate::gc_VirtualCallDetection<tf_fFunctionPointer, tf_BindOptions.m_VirtualCall>)
				, false
				, tfp_CCallParams...
			>
			requires cActorCallableWithFunctor<tf_fFunctionPointer, t_CActor, tfp_CCallParams...>
		;

		template <auto tf_fFunctionPointer, CBindActorOptions tf_BindOptions = CBindActorOptions{}, typename ...tfp_CCallParams>
		auto f_BindByValue(tfp_CCallParams && ...p_CallParams) const &
			-> TCBoundActorCall
			<
				NPrivate::TCFutureReturn<decltype(tf_fFunctionPointer)>
				, TCWeakActor<t_CActor>
				, decltype(tf_fFunctionPointer)
				, CBindActorOptions(tf_BindOptions.m_CallType, NPrivate::gc_VirtualCallDetection<tf_fFunctionPointer, tf_BindOptions.m_VirtualCall>)
				, true
				, NTraits::TCDecay<tfp_CCallParams>...
			>
			requires cActorCallableWithFunctor<tf_fFunctionPointer, t_CActor, tfp_CCallParams...>
		;

		template <auto tf_fFunctionPointer, CBindActorOptions tf_BindOptions = CBindActorOptions{}, typename ...tfp_CCallParams>
		auto f_BindByValue(tfp_CCallParams && ...p_CallParams) &&
			-> TCBoundActorCall
			<
				NPrivate::TCFutureReturn<decltype(tf_fFunctionPointer)>
				, TCWeakActor<t_CActor>
				, decltype(tf_fFunctionPointer)
				, CBindActorOptions(tf_BindOptions.m_CallType, NPrivate::gc_VirtualCallDetection<tf_fFunctionPointer, tf_BindOptions.m_VirtualCall>)
				, true
				, NTraits::TCDecay<tfp_CCallParams>...
			>
			requires cActorCallableWithFunctor<tf_fFunctionPointer, t_CActor, tfp_CCallParams...>
		;

		template <typename tf_CStr>
		void f_Format(tf_CStr &o_Str) const;

		static constexpr bool mc_bIsWeak = true;
		static constexpr bool mc_bIsAlwaysAlive = TCIsActorAlwaysAlive<CContainedActor>::mc_bImpl;

	private:
		friend struct CConcurrencyManager;
		template <typename t_CActor2>
		friend struct TCActor;
		template <typename t_CActor2>
		friend struct TCWeakActor;
		friend struct CConcurrencyManager;

		using CPointerType = TCConditional<mc_bIsAlwaysAlive, CActorInternal *, TCActorHolderWeakPointer<CActorInternal>>;

		DMibReturnsReachable() CActorInternal *fp_Get() const;

		union
		{
			CPointerType mp_pInternalActor = nullptr;
			uint8 mp_Dummy[sizeof(TCActorHolderWeakPointer<CActorInternal>)];
		};
	};
}
