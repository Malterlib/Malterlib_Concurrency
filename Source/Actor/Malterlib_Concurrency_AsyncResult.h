// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

#include "Malterlib_Concurrency_Configuration.h"

namespace NMib::NConcurrency
{
	struct CConcurrencyThreadLocal;
	DMibReturnsThreadLocal CConcurrencyThreadLocal &fg_ConcurrencyThreadLocal();

	DMibImpErrorClassDefine(CExceptionActorResultWasNotSet, NMib::NException::CException);
#define DMibErrorActorResultWasNotSet(d_Description) DMibImpError(NMib::NConcurrency::CExceptionActorResultWasNotSet, d_Description, false)

#ifndef DMibPNoShortCuts
#	define DErrorActorResultWasNotSet DMibErrorActorResultWasNotSet
#endif

	/// Common functionality for TCAsyncResult
	struct CAsyncResult
	{
		CAsyncResult();
		CAsyncResult(CAsyncResult const &_Other);
		CAsyncResult(CAsyncResult &&_Other);
		CAsyncResult &operator = (CAsyncResult const &_Other);
		CAsyncResult &operator = (CAsyncResult &&_Other);

		DMibReturnsPart() NException::CExceptionPointer const &f_ExceptionPointer() const;

		DMibReturnsThreadLocal static NException::CExceptionPointer const &fs_ResultWasNotSetException();
		DMibReturnsThreadLocal static NException::CExceptionPointer const &fs_ActorCalledDeletedException();
		DMibReturnsThreadLocal static NException::CExceptionPointer const &fs_ActorAlreadyDestroyedException();

		void f_Access() const; ///< Try to access the contained value. Useful to throw the contained exception in case you want to catch and handle it.
		NStr::CStr f_GetExceptionStr() const noexcept; ///< Returns a string for the contained exception.
		NStr::CStr f_GetExceptionCallstackStr(umint _Indent) const; ///< Returns a string for the contained exception.
		NException::CExceptionPointer f_GetException() const & noexcept; ///< Returns the contained exception as an exception pointer
		NException::CExceptionPointer f_GetException() && noexcept; ///< Returns the contained exception as an exception pointer
		template <typename tf_CException>
		bool f_HasExceptionType() const; ///< Returns true if the contained exception is of the specified exception type

		void f_SetCurrentException(); ///< Sets the result to the current exception. Usually only used from TCPromise implementation
		template <typename tf_CException, TCEnableIf<NTraits::cIsBaseOf<NTraits::TCRemoveReferenceAndQualifiers<tf_CException>, NException::CExceptionBase>> * = nullptr>
		void f_SetException(tf_CException &&_Exception); ///< Set exception instance directly. Usually used with DMibErrorInstance("Error string") or equivialent.
														 ///< Usually only used from TCPromise implementation
		void f_SetException(CAsyncResult &&_AsyncResult); ///< Set exception from another async result. Usually only used from TCPromise implementation
		void f_SetException(CAsyncResult const &_AsyncResult); ///< Set exception from another async result. Usually only used from TCPromise implementation
		void f_SetException(NException::CExceptionPointer const &_pException); ///< Set exception from exception pointer. Usually only used from TCPromise implementation
		void f_SetException(NException::CExceptionPointer &&_pException); ///< Set exception from exception pointer. Usually only used from TCPromise implementation
		void f_SetExceptionAppendable(NException::CExceptionPointer &&_pException); ///< Set exception from exception pointer and append if one already exists

		explicit operator bool () const; ///< Check if async result is has a valid value set: `if (_Result)`
		bool f_IsSet() const; ///< Check if async result is has a valid value set: `if (_Result.f_IsSet())`

	private:
		template <typename t_CType2>
		friend struct TCAsyncResult;

		enum EDataType
		{
			EDataType_Exception    = 0
			, EDataType_HasBeenSet = 1
			, EDataType_None       = 2
		};

		union CDataUnion
		{
			CDataUnion();
			CDataUnion(CDataUnion const &_Other);
			CDataUnion(CDataUnion &&_Other);
			~CDataUnion();

			inline_always EDataType f_DataType() const;

			CDataUnion &operator = (CDataUnion const &_Other);
			CDataUnion &operator = (CDataUnion &&_Other);

			NException::CExceptionPointer m_pException;
			umint m_DataType;
		};

		[[noreturn]] void fp_AccessSlowPath() const;

		CDataUnion mp_Data;

	public: // NOLINT(malterlib-member-order): m_Callstacks follows mp_Data, as data member order decides initialization, destruction and layout
#if DMibConfig_Concurrency_DebugActorCallstacks
		CAsyncCallstacks m_Callstacks;
#endif
	};

	/** \brief Used to represent a result of an async operation

	 Either contains an exception or the result value. If the result is an exception the exception will be thrown if you try to access the value.
	*/
	template <typename t_CType = void>
	struct [[nodiscard]] TCAsyncResult : public CAsyncResult
	{
		template <typename t_CType2>
		friend struct TCAsyncResult;

		using CValue = t_CType;

		TCAsyncResult() = default;
		~TCAsyncResult();
		TCAsyncResult(TCAsyncResult const &_Other);
		TCAsyncResult(TCAsyncResult &&_Other);

		TCAsyncResult &operator = (TCAsyncResult const &_Other);
		TCAsyncResult &operator = (TCAsyncResult &&_Other);

		void f_Clear();

		inline_always t_CType const &f_Get() const;
		inline_always t_CType &f_Get();
		inline_always t_CType f_Move();
		mark_nodebug inline_always t_CType const &operator * () const;
		mark_nodebug inline_always t_CType &operator * ();
		mark_nodebug inline_always t_CType const *operator -> () const;
		mark_nodebug inline_always t_CType *operator -> ();

		template <typename ...tfp_CType>
		void f_SetResult(tfp_CType && ...p_Result);
		DMibReplacesHeldValue void f_SetResult(TCAsyncResult const &_Result);
		DMibReplacesHeldValue void f_SetResult(TCAsyncResult &_Result);
		DMibReplacesHeldValue void f_SetResult(TCAsyncResult &&_Result);
		t_CType &f_PrepareResult();

		template <typename tf_CStream>
		void f_FeedWithProtocol(tf_CStream &_Stream, uint32 _ActorProtocolVersion) const;
		template <typename tf_CStream>
		void f_FeedWithProtocol(tf_CStream &_Stream, uint32 _ActorProtocolVersion);
		template <typename tf_CStream>
		void f_ConsumeWithProtocol(tf_CStream &_Stream, uint32 _ActorProtocolVersion);

		template <typename tf_CStr>
		void f_Format(tf_CStr &o_Str) const;

		NStorage::TCAggregateSimple<t_CType> m_ResultAggregate;
	};

	template <>
	struct [[nodiscard]] TCAsyncResult<void> : public CAsyncResult
	{
		template <typename t_CType2>
		friend struct TCAsyncResult;

		using CValue = void;

		TCAsyncResult();
		~TCAsyncResult();
		TCAsyncResult(TCAsyncResult &&_Other);
		TCAsyncResult(TCAsyncResult const &_Other);
		TCAsyncResult &operator = (TCAsyncResult &&_Other);
		TCAsyncResult &operator = (TCAsyncResult const &_Other);

		void f_Clear();

		CVoidTag f_Get() const;
		CVoidTag f_Get();
		CVoidTag f_Move();
		mark_nodebug CVoidTag operator * () const;
		mark_nodebug CVoidTag operator * ();

		void f_SetResult();
		DMibReplacesHeldValue void f_SetResult(TCAsyncResult const &_Result);
		DMibReplacesHeldValue void f_SetResult(TCAsyncResult &_Result);
		DMibReplacesHeldValue void f_SetResult(TCAsyncResult &&_Result);

		template <typename tf_CStream>
		void f_FeedWithProtocol(tf_CStream &_Stream, uint32 _ActorProtocolVersion) const;
		template <typename tf_CStream>
		void f_ConsumeWithProtocol(tf_CStream &_Stream, uint32 _ActorProtocolVersion);

		template <typename tf_CStr>
		void f_Format(tf_CStr &o_Str) const;
	};

	namespace NPrivate
	{
		template <typename t_CType>
		struct TCIsAsyncResult
		{
			using CValue = void;

			static constexpr bool mc_Value = false;
		};

		template <typename t_CType>
		struct TCIsAsyncResult<TCAsyncResult<t_CType>>
		{
			using CValue = t_CType;

			static constexpr bool mc_Value = true;
		};

		template <typename t_CType>
		struct TCIsWrapped
		{
			using CValue = void;

			static constexpr bool mc_Value = false;
		};
	}

	template <typename t_CType = void>
	struct [[nodiscard]] TCWrapped : public TCAsyncResult<t_CType>
	{
		using CBase = TCAsyncResult<t_CType>;
		using CBase::CBase;

		TCWrapped() = default;
		TCWrapped(CBase const &_Other);
		TCWrapped(CBase &&_Other);
		template <typename tf_CResult>
		TCWrapped(tf_CResult &&_Result)
			requires
			(
				!NTraits::cIsSame<NTraits::TCRemoveReferenceAndQualifiers<tf_CResult>, TCWrapped>
				&& !NPrivate::TCIsAsyncResult<NTraits::TCRemoveReferenceAndQualifiers<tf_CResult>>::mc_Value
				&& !NPrivate::TCIsWrapped<NTraits::TCRemoveReferenceAndQualifiers<tf_CResult>>::mc_Value
				&& !NException::cIsException<NTraits::TCRemoveReferenceAndQualifiers<tf_CResult>>
				&& !NTraits::cIsSame<NTraits::TCRemoveReferenceAndQualifiers<tf_CResult>, NException::CExceptionPointer>
				&& NTraits::cIsConstructibleWith<t_CType, tf_CResult &&>
			)
		;
		template <typename tf_CAsyncResultType>
		TCWrapped(TCAsyncResult<tf_CAsyncResultType> const &_Other)
			requires (!NTraits::cIsSame<t_CType, tf_CAsyncResultType> && NTraits::cIsConvertible<tf_CAsyncResultType const &, t_CType>)
		;
		template <typename tf_CAsyncResultType>
		TCWrapped(TCAsyncResult<tf_CAsyncResultType> &&_Other)
			requires (!NTraits::cIsSame<t_CType, tf_CAsyncResultType> && NTraits::cIsConvertible<tf_CAsyncResultType &&, t_CType>)
		;
		template <typename tf_CWrappedType>
		TCWrapped(TCWrapped<tf_CWrappedType> const &_Other)
			requires (!NTraits::cIsSame<t_CType, tf_CWrappedType> && NTraits::cIsConvertible<tf_CWrappedType const &, t_CType>)
		;
		template <typename tf_CWrappedType>
		TCWrapped(TCWrapped<tf_CWrappedType> &&_Other)
			requires (!NTraits::cIsSame<t_CType, tf_CWrappedType> && NTraits::cIsConvertible<tf_CWrappedType &&, t_CType>)
		;
		template <typename tf_CException>
		TCWrapped(tf_CException &&_Exception)
			requires (NException::cIsException<NTraits::TCRemoveReferenceAndQualifiers<tf_CException>>)
		;
		TCWrapped(NException::CExceptionPointer const &_pException);
		TCWrapped(NException::CExceptionPointer &&_pException);
	};

	template <>
	struct [[nodiscard]] TCWrapped<void> : public TCAsyncResult<void>
	{
		using CBase = TCAsyncResult<void>;
		using CBase::CBase;

		TCWrapped();
		TCWrapped(CBase const &_Other);
		TCWrapped(CBase &&_Other);
		template <typename tf_CException>
		TCWrapped(tf_CException &&_Exception)
			requires (NException::cIsException<NTraits::TCRemoveReferenceAndQualifiers<tf_CException>>)
		;
		TCWrapped(NException::CExceptionPointer const &_pException);
		TCWrapped(NException::CExceptionPointer &&_pException);
	};

	namespace NPrivate
	{
		template <typename t_CType>
		struct TCIsWrapped<TCWrapped<t_CType>>
		{
			using CValue = t_CType;

			static constexpr bool mc_Value = true;
		};
	}
#if !DMibConfig_Concurrency_DebugActorCallstacks

#	ifdef DPlatformFamily_Windows
	static_assert(sizeof(TCAsyncResult<void>) == sizeof(void *) * 2);
#	else
	static_assert(sizeof(TCAsyncResult<void>) == sizeof(void *));
#	endif

#endif

	struct COnResumeException : ICOnResumeResult
	{
		COnResumeException(NException::CExceptionPointer &&_pException);

		NException::CExceptionPointer f_TryGetException() && override;
		void f_SetException(NException::CExceptionPointer &&_pException) override;
		void f_ApplyValue(NPrivate::CPromiseDataBase *_pPromiseData) override;

		NException::CExceptionPointer m_pException;
	};

	template <typename t_CType>
	struct TCOnResumeResult : ICOnResumeResult
	{
		TCOnResumeResult(TCAsyncResult<t_CType> &&_Result);

		NException::CExceptionPointer f_TryGetException() && override;
		void f_SetException(NException::CExceptionPointer &&_pException) override;
		void f_ApplyValue(NPrivate::CPromiseDataBase *_pPromiseData) override;

		TCAsyncResult<t_CType> m_Result;
	};

	template <>
	struct TCOnResumeResult<void> : ICOnResumeResult
	{
		TCOnResumeResult(TCAsyncResult<void> &&_Result);

		NException::CExceptionPointer f_TryGetException() && override;
		void f_SetException(NException::CExceptionPointer &&_pException) override;
		void f_ApplyValue(NPrivate::CPromiseDataBase *_pPromiseData) override;

		TCAsyncResult<void> m_Result;
	};
}

namespace NMib::NFunction
{
	extern template struct TCFunctionMovable<void (NConcurrency::TCAsyncResult<void> &&_Result)>;
}

#include "Malterlib_Concurrency_AsyncResult.hpp"
#include "Malterlib_Concurrency_WrappedCoroutine.h"

#ifndef DMibPNoShortCuts
using namespace NMib::NConcurrency;
#endif
