// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <Mib/Concurrency/ConcurrencyManager>
#include <Mib/Concurrency/Coroutine>
#include <Mib/Concurrency/DistributedApp>
#include <Mib/Concurrency/Actor/Timer>
#include <Mib/Concurrency/AsyncDestroy>
#include <Mib/Concurrency/LogError>
#include <Mib/Test/Exception>
#include <Mib/Concurrency/DistributedApp>
#include <Mib/Concurrency/DistributedActorTestHelpers>
#include <Mib/Encoding/JsonShortcuts>

namespace
{
	fp64 g_Timeout = 60.0 * NMib::NTest::gc_TimeoutMultiplier;
}

namespace NMib::NConcurrency::NTest
{
	using namespace NMib;
	using namespace NMib::NStorage;
	using namespace NMib::NMeta;
	using namespace NMib::NContainer;
	using namespace NMib::NConcurrency;
	using namespace NMib::NThread;
	using namespace NMib::NFunction;
	using namespace NMib::NMemory;
	using namespace NMib::NStr;

	template <typename t_CActor>
	concept cCanSynchronizeOnExit = requires (TCActor<t_CActor> &_Actor)
		{
			fg_SynchronizeOnExit(_Actor);
		}
	;

	// The returned async destroy reads the actor when the coroutine returns, so a temporary that is gone by then is refused
	template <typename t_CActor>
	concept cCanSynchronizeOnExitTemporary = requires
		{
			fg_SynchronizeOnExit(TCActor<t_CActor>());
		}
	;

	static_assert(cCanSynchronizeOnExit<CActor>);
	static_assert(cCanSynchronizeOnExit<CBlockingActor>);
	static_assert(cCanSynchronizeOnExit<CConcurrentActor>);
	static_assert(!cCanSynchronizeOnExit<CThisConcurrentActor>);
	static_assert(!cCanSynchronizeOnExit<COtherConcurrentActor>);
	static_assert(!cCanSynchronizeOnExit<CDynamicConcurrentActor>);
	static_assert(!cCanSynchronizeOnExit<CDirectCallActor>);
	static_assert(!cCanSynchronizeOnExitTemporary<CActor>);

	// A checkout is destroyed only through fg_AsyncDestroy(CBlockingActorCheckout &) and fg_SynchronizeOnExit, which run no coroutine
	// on the actor of the coroutine; the generic async destroys would run one, which that actor's destruction cancels
	template <typename t_CToDestroy>
	concept cCanAsyncDestroy = requires (t_CToDestroy &_ToDestroy)
		{
			fg_AsyncDestroy(_ToDestroy);
		}
	;

	template <typename t_CToDestroy>
	concept cCanAsyncDestroyLogError = requires (t_CToDestroy &_ToDestroy)
		{
			fg_AsyncDestroyLogError(_ToDestroy);
		}
	;

	template <typename t_CToDestroy>
	concept cCanAsyncDestroyPointer = requires (TCSharedPointer<t_CToDestroy> &&_pToDestroy)
		{
			fg_AsyncDestroy(fg_Move(_pToDestroy));
		}
	;

	static_assert(cCanAsyncDestroy<CBlockingActorCheckout>);
	static_assert(!cCanAsyncDestroyLogError<CBlockingActorCheckout>);
	static_assert(!cCanAsyncDestroyPointer<CBlockingActorCheckout>);

	DMibImpErrorClassDefine(CCustomException, NMib::NException::CException);
	DMibImpErrorClassImplement(CCustomException);

	DMibImpErrorClassDefine(CCustomException2, NMib::NException::CException);
	DMibImpErrorClassImplement(CCustomException2);

#define DMibCustomException(d_Description) DMibImpError(CCustomException, d_Description)
#define DMibCustomExceptionInstance(d_Description) DMibImpErrorInstance(CCustomException, d_Description)

#define DMibCustomException2(d_Description) DMibImpError(CCustomException2, d_Description)
#define DMibCustomException2Instance(d_Description) DMibImpErrorInstance(CCustomException2, d_Description)

	struct CTestDistributedApp : public CDistributedAppActor
	{
		CTestDistributedApp(NStr::CStr const &_Name);

		TCFuture<void> fp_StartApp(NEncoding::CEJsonSorted const _Params) override;

		TCFuture<void> fp_StopApp() override;

		TCFuture<uint32> f_Test();

		TCFuture<uint32> f_TestException();

		TCFuture<uint32> f_TestFutureWithAuditor();

		TCFuture<uint32> f_TestFutureWithErrorWithAuditorWith();

		TCFuture<uint32> f_TestFutureWithAuditorWithError();

		TCFuture<uint32> f_TestFutureWithErrorWithAuditorWithError();
	};

	CTestDistributedApp::CTestDistributedApp(NStr::CStr const &_Name)
		: CDistributedAppActor
		(
			CDistributedAppActor_Settings(_Name)
			.f_RootDirectory(NFile::CFile::fs_GetProgramDirectory() / _Name)
			.f_SeparateDistributionManager(true)
			.f_KeySetting(NConcurrency::CDistributedActorTestKeySettings{})
			.f_MinimumCryptoStrength(NCryptography::ECryptoStrength::mc_EquivalentSymmetric128bit)
			.f_DefaultCommandLineFunctionalies(EDefaultCommandLineFunctionality_None)
		)
	{
		fg_TestAddCleanupPath(mp_Settings.m_RootDirectory);
	}

	TCFuture<void> CTestDistributedApp::fp_StartApp(NEncoding::CEJsonSorted const _Params)
	{
		co_return {};
	}

	TCFuture<void> CTestDistributedApp::fp_StopApp()
	{
		co_return {};
	}

	TCFuture<uint32> CTestDistributedApp::f_Test()
	{
		co_return 32;
	}

	TCFuture<uint32> CTestDistributedApp::f_TestException()
	{
		co_return DMibErrorInstance("Test Exception");
	}

	TCFuture<uint32> CTestDistributedApp::f_TestFutureWithAuditor()
	{
		auto Auditor = mp_State.f_Auditor();
		uint32 Value = co_await (f_TestException() % Auditor);
		co_return Value;
	}

	TCFuture<uint32> CTestDistributedApp::f_TestFutureWithErrorWithAuditorWith()
	{
		auto Auditor = mp_State.f_Auditor();
		uint32 Value = co_await (f_TestException() % "Extra error" % Auditor);
		co_return Value;
	}

	TCFuture<uint32> CTestDistributedApp::f_TestFutureWithAuditorWithError()
	{
		auto Auditor = mp_State.f_Auditor();
		uint32 Value = co_await (f_TestException() % Auditor("Auditor exception"));
		co_return Value;
	}

	TCFuture<uint32> CTestDistributedApp::f_TestFutureWithErrorWithAuditorWithError()
	{
		auto Auditor = mp_State.f_Auditor();
		uint32 Value = co_await (f_TestException() % "Extra error" % Auditor("Auditor exception"));
		co_return Value;
	}

	struct CTestClass
	{
	};

	struct CTestActor2 : public CActor
	{
		using CActorHolder = CDelegatedActorHolder;

		TCFuture<uint32> f_Test();

		TCFuture<void> f_TestVoid();

		static TCFuture<void> fs_TestParams(CTestClass *_pTest, int32 _Value);
	};

	TCFuture<uint32> CTestActor2::f_Test()
	{
		co_return 5;
	}

	TCFuture<void> CTestActor2::f_TestVoid()
	{
		co_return {};
	}

	TCFuture<void> CTestActor2::fs_TestParams(CTestClass *_pTest, int32 _Value)
	{
		co_await g_Yield;
		co_return {};
	}

	struct CTestReturn
	{
		CTestReturn();

		CTestReturn(CTestReturn const &_Other);

		CTestReturn(CTestReturn &&_Other);

		~CTestReturn();

		umint m_Test = 0;
	};

	CTestReturn::CTestReturn()
	{
	}

	CTestReturn::CTestReturn(CTestReturn const &_Other)
	{
	}

	CTestReturn::CTestReturn(CTestReturn &&_Other)
	{
	}

	CTestReturn::~CTestReturn()
	{
	}

	struct CTestDestruction
	{
		CTestDestruction() = default;
		CTestDestruction(CTestDestruction const &_Other);

		CTestDestruction(CTestDestruction &&_Other);

		~CTestDestruction();

		umint m_Test = 20;
	};

	CTestDestruction::CTestDestruction(CTestDestruction const &_Other)
		: m_Test(_Other.m_Test)
	{
		DMibFastCheck(m_Test == 20);
	}

	CTestDestruction::CTestDestruction(CTestDestruction &&_Other)
		: m_Test(fg_Exchange(_Other.m_Test, 0))
	{
	}

	CTestDestruction::~CTestDestruction()
	{
		if (m_Test)
			m_Test = 0;
	}

	struct CTestActor : public CActor
	{
		TCFuture<CTestReturn> f_TestReturnInner();

		TCFuture<void> f_TestReturn();

		TCFuture<uint32> f_Test();

		TCFuture<uint32> f_TestValue(uint32 _Value);

		TCFuture<uint32> f_TestFuture();

		TCFuture<uint32> f_TestForwardAsyncResult();

		TCFuture<void> f_TestForwardVoidAsyncResult();

		TCFuture<uint32> f_TestReturnPromise();

		TCFuture<void> f_TestReturnVoidPromise();

		TCFuture<uint32> f_TestException();

		TCFuture<uint32> f_TestExceptionAfterSuspend();

		TCFuture<void> f_TestExceptionAfterSuspendVoid();

		TCFuture<uint32> f_TestRecursiveException();

		TCFuture<uint32> f_TestRecursiveWrappedException();

		TCFuture<uint32> f_TestRecursiveWrappedExceptionAsyncResult();

		TCFuture<uint32> f_TestRecursiveWrappedExceptionAsyncResultVoid();

		TCFuture<uint32> f_TestFutureWithError();

		TCFuture<uint32> f_TestCleanup();

		TCFuture<void> f_WaitCleanupScope();

		TCFuture<uint32> f_TestFutureWithErrorWrapped();

		TCFuture<uint32> f_TestActorCallWithError();

		TCFuture<uint32> f_TestActorCallWithErrorWrapped();

		TCFuture<uint32> f_TestActorCallPackWithError();

		TCFuture<uint32> f_TestActorCallPackWithErrorWrapped();

		TCFuture<uint32> f_TestThrowException();

		TCFuture<uint32> f_TestThrowExceptionCaptureScope();

		TCFuture<uint32> f_TestThrowExceptionCaptureScopeDouble();

		TCFuture<uint32> f_TestThrowExceptionCaptureScopeOuterScope();

		TCFuture<void> f_TestThrowExceptionCaptureScopeNoException();

		TCFuture<void> f_TestThrowExceptionCaptureScopeNoExceptionCaught();

		TCFuture<void> f_TestThrowExceptionCaptureScopeNoExceptionInsideTry();

		TCFuture<uint32> f_TestThrowExceptionAfterSuspend();

		TCFuture<void> f_TestVoid();

		TCFuture<uint32> f_TestMultiCall();

		TCFuture<uint32> f_TestActorResultVector();

		TCFuture<uint32> f_TestParameter(uint32 _Value);

		TCFuture<uint32> f_TestLambdaReferenceRecursive();

		TCFuture<uint32> f_TestLambdaReferenceRecursiveCorrected();

		TCFuture<uint32> f_TestLambdaReference();

		TCFuture<uint32> f_TestLambdaReferenceCorrected();

		TCFuture<uint32> f_TestLambdaReferenceCorrectedDispatched();

		TCFuture<uint32> f_TestLambdaReferenceNoCoroDirectReturn();

		TCFuture<uint32> f_TestLambdaReferenceNoCoroDirectReturnCorrected();

		TCFuture<uint32> f_TestLambdaReferenceNoCoroDirectReturnRecursive();

		TCFuture<uint32> f_TestLambdaReferenceNoCoroDirectReturnRecursiveCorrected();

		TCFuture<uint32> f_TestLambdaReferenceNoCoroDispatched();

		TCFuture<uint32> f_TestLambdaReferenceNoCoroDispatchedCorrected();

		TCFuture<uint32> f_TestLambdaReferenceNoCoro();

		TCFuture<uint32> f_TestLambdaReferenceNoCoroCorrected();

		TCFuture<uint32> f_TestParameterReference(uint32 _Value);

		TCFuture<uint32> f_TestParameterReferenceRecursive();

		TCFuture<uint32> f_TestParameterReferenceRecursiveCorrected();

		TCFuture<uint32> f_TestParameterReferenceRecursivePack();

		TCFuture<uint32> f_TestParameterReferenceRecursivePackCorrected();

		TCFuture<uint32> f_TestParameterReferenceRecursiveNoCoro();

		TCFuture<uint32> f_TestParameterReferenceRecursiveNoCoroCorrected();

		TCFuture<uint32> f_TestParameterReferenceRecursiveNoCoroDirectReturn();

		TCFuture<uint32> f_TestParameterReferenceRecursiveNoCoroDirectReturnCorrected();

		TCFuture<uint32> f_TestParameterReferenceRecursiveNoCoroDirectReturnSameParams(uint32 _Param);

		TCFuture<uint32> f_TestParameterReferenceRecursiveNoCoroDirectReturnSameParamsCorrected(uint32 _Param);

		TCFuture<uint32> f_TestParameterReferenceRecursiveNoCoroDispatched();

		TCFuture<uint32> f_TestParameterReferenceRecursiveNoCoroDispatchedCorrected();

		TCFuture<uint32> f_TestParameterNonReferenceRecursiveNoCoro();

		TCFuture<uint32> f_TestParameterNonReferenceRecursiveNoCoroDirectReturn();

		TCFuture<uint32> f_TestConcurrentDispatch(uint32 _Value);

		TCFuture<void> f_TestCoroutineInResultCall(uint32 _Value);

		TCFuture<uint32> f_WaitCleanupResultCall();

		TCFuture<uint32> f_TestActorResultUnwrapped();

		TCFuture<uint32> f_TestActorResultVoidUnwrapped();

		TCFuture<uint32> f_TestActorResultVectorUnwrapped(uint32 _Value);

		TCFuture<uint32> f_TestActorResultVectorVoidUnwrapped(uint32 _Value);

		TCFuture<uint32> f_TestActorResultMapUnwrapped(uint32 _Value);

		TCFuture<uint32> f_TestActorResultMapVoidUnwrapped(uint32 _Value);

		TCFuture<void> f_TestCoroutineInResultCallUnobservedError(uint32 _Value);

		TCFuture<void> f_TestOnResumeException(bool _bThrowInitial);

		TCFuture<void> f_TestOnResumeExceptionNoSuspend(bool _bThrowInitial);

		// Tests for fg_OnResume returning TCAsyncResult<T>
		TCFuture<int32> f_TestOnResumeValue(bool _bSetValueInitial);

		TCFuture<int32> f_TestOnResumeValueNoSuspend(bool _bSetValueInitial);

		TCFuture<int32> f_TestOnResumeResultException(bool _bSetExceptionInitial);

		TCFuture<void> f_TestOnResumeVoidValue(bool _bSetValueInitial);

		TCFuture<void> f_TestOnResumeVoidException(bool _bSetExceptionInitial);

		// Tests for fg_OnResume with g_CaptureExceptions
		TCFuture<int32> f_TestOnResumeValueWithCaptureExceptions(bool _bSetValueInitial);

		TCFuture<int32> f_TestOnResumeExceptionWithCaptureExceptions(bool _bSetExceptionInitial);

		TCFuture<void> f_TestCaptureSpecific();

		TCFuture<void> f_TestCaptureSpecificUserMessage();

		TCFuture<void> f_TestCaptureSpecific2();

		TCFuture<void> f_TestCaptureSpecificInner();

		TCFuture<void> f_TestCaptureSpecificInnerNormal();

		TCFuture<void> f_TestCaptureSpecificOuter();

		TCFuture<void> f_TestCaptureLogError();

		TCFuture<void> f_TestCaptureLogErrorUserMessage();

		TCFuture<void> f_TestCaptureLogErrorUserMessageNested();

		TCFuture<void> f_TestCaptureLogErrorUserMessageLeaked();

		TCFuture<void> f_TestCaptureSpecificAfterSupend();

		TCFuture<void> f_TestCaptureLogErrorAfterSupend();

		TCFuture<void> f_TestCaptureLogErrorUserMessageAfterSupend();

		TCFuture<void> f_TestCaptureLogErrorUserMessageNestedAfterSupend();

		TCFuture<void> f_TestCaptureLogErrorUserMessageLeakedAfterSupend();

		TCFuture<void> f_TestCaptureLogErrorUserMessageLeakedAfterSupendOuter();

		TCFuture<int32> f_TestOnResumeValueWithCaptureInsideTryCatch(bool _bReturnValueInitially);

		TCFuture<int32> f_TestOnResumeValueWithCaptureInsideTryCatchOuter(bool _bReturnValueInitially);

		TCFuture<void> fp_Destroy() override;

		TCActor<CTestActor2> m_TestActor{fg_Construct(), fg_ThisActor(this)};
		TCPromise<void> m_WaitForCleanupScopeExit;
		TCPromise<uint32> m_WaitForResultCallToFinish;
	};

	TCFuture<CTestReturn> CTestActor::f_TestReturnInner()
	{
		CTestReturn Value;
		Value.m_Test = 5;

		co_return fg_Move(Value);
	}

	TCFuture<void> CTestActor::f_TestReturn()
	{
		CTestReturn Value = co_await f_TestReturnInner();

		co_return {};
	}

	TCFuture<uint32> CTestActor::f_Test()
	{
		auto ValueResult = co_await m_TestActor(&CTestActor2::f_Test).f_Wrap();
		uint32 Value = *ValueResult;
		Value += co_await m_TestActor(&CTestActor2::f_Test);
		Value += co_await m_TestActor(&CTestActor2::f_Test);
		Value += co_await m_TestActor(&CTestActor2::f_Test);
		Value += co_await m_TestActor(&CTestActor2::f_Test);
		Value += co_await m_TestActor(&CTestActor2::f_Test);
		Value += co_await m_TestActor(&CTestActor2::f_Test);
		co_return Value + 5;
	}

	TCFuture<uint32> CTestActor::f_TestValue(uint32 _Value)
	{
		co_return _Value;
	}

	TCFuture<uint32> CTestActor::f_TestFuture()
	{
		auto Future = f_Test();
		auto Value = co_await fg_Move(Future);
		co_return 5 + Value;
	}

	TCFuture<uint32> CTestActor::f_TestForwardAsyncResult()
	{
		auto WrappedValue = co_await f_Test().f_Wrap();
		co_return WrappedValue;
	}

	TCFuture<void> CTestActor::f_TestForwardVoidAsyncResult()
	{
		auto WrappedValue = co_await f_TestVoid().f_Wrap();
		co_return WrappedValue;
	}

	TCFuture<uint32> CTestActor::f_TestReturnPromise()
	{
		uint32 Value = co_await m_TestActor(&CTestActor2::f_Test);

		TCPromise<uint32> Promise;
		Promise.f_SetResult(Value);
		co_return fg_Move(Promise);
	}

	TCFuture<void> CTestActor::f_TestReturnVoidPromise()
	{
		co_await m_TestActor(&CTestActor2::f_Test);

		TCPromise<void> Promise;
		Promise.f_SetResult();
		co_return fg_Move(Promise);
	}

	TCFuture<uint32> CTestActor::f_TestException()
	{
		co_return DMibErrorInstance("Test Exception");
	}

	TCFuture<uint32> CTestActor::f_TestExceptionAfterSuspend()
	{
		uint32 Value = co_await m_TestActor(&CTestActor2::f_Test);
		(void)Value;
		co_return DMibErrorInstance("Test Exception");
	}

	TCFuture<void> CTestActor::f_TestExceptionAfterSuspendVoid()
	{
		uint32 Value = co_await m_TestActor(&CTestActor2::f_Test);
		(void)Value;
		co_return DMibErrorInstance("Test Exception");
	}

	TCFuture<uint32> CTestActor::f_TestRecursiveException()
	{
		uint32 Value = co_await f_TestExceptionAfterSuspend();
		co_return Value;
	}

	TCFuture<uint32> CTestActor::f_TestRecursiveWrappedException()
	{
		auto Value = co_await f_TestExceptionAfterSuspend().f_Wrap();
		if (!Value)
			co_return Value.f_GetException();
		co_return *Value;
	}

	TCFuture<uint32> CTestActor::f_TestRecursiveWrappedExceptionAsyncResult()
	{
		auto Value = co_await f_TestExceptionAfterSuspend().f_Wrap();
		co_return fg_Move(Value);
	}

	TCFuture<uint32> CTestActor::f_TestRecursiveWrappedExceptionAsyncResultVoid()
	{
		auto Value = co_await f_TestExceptionAfterSuspendVoid().f_Wrap();
		co_return Value.f_GetException();
	}

	TCFuture<uint32> CTestActor::f_TestFutureWithError()
	{
		uint32 Value = co_await (f_TestExceptionAfterSuspend() % "Extra error");
		co_return Value;
	}

	TCFuture<uint32> CTestActor::f_TestCleanup()
	{
		auto Cleanup = g_OnScopeExitActor / [this]
			{
				m_WaitForCleanupScopeExit.f_SetResult();
			}
		;

		uint32 Value = co_await m_TestActor(&CTestActor2::f_Test);
		co_return 5 + Value;
	}

	TCFuture<void> CTestActor::f_WaitCleanupScope()
	{
		co_return co_await m_WaitForCleanupScopeExit.f_Future();
	}

	TCFuture<uint32> CTestActor::f_TestFutureWithErrorWrapped()
	{
		co_await ECoroutineFlag_CaptureMalterlibExceptions;

		uint32 Value = *(co_await (f_TestExceptionAfterSuspend() % "Extra error").f_Wrap());
		co_return Value;
	}

	TCFuture<uint32> CTestActor::f_TestActorCallWithError()
	{
		uint32 Value = co_await (fg_ThisActor(this)(&CTestActor::f_TestExceptionAfterSuspend) % "Extra error");
		co_return Value;
	}

	TCFuture<uint32> CTestActor::f_TestActorCallWithErrorWrapped()
	{
		co_await ECoroutineFlag_CaptureMalterlibExceptions;

		auto Value = co_await (fg_ThisActor(this)(&CTestActor::f_TestExceptionAfterSuspend) % "Extra error").f_Wrap();
		co_return *Value;
	}

	TCFuture<uint32> CTestActor::f_TestActorCallPackWithError()
	{
		auto Results = co_await (f_TestExceptionAfterSuspend() + f_TestExceptionAfterSuspend() ^ "Extra error");

		auto &[Result0, Result1] = Results;
		co_return Result0 + Result1;
	}

	TCFuture<uint32> CTestActor::f_TestActorCallPackWithErrorWrapped()
	{
		co_await ECoroutineFlag_CaptureMalterlibExceptions;

		auto Results = co_await (f_TestExceptionAfterSuspend() + f_TestExceptionAfterSuspend() ^ "Extra error").f_Wrap();

		auto &[Result0, Result1] = Results;
		co_return *Result0 + *Result1;
	}

	TCFuture<uint32> CTestActor::f_TestThrowException()
	{
		co_await ECoroutineFlag_CaptureMalterlibExceptions;

		DMibError("Test Exception");

		co_return 5;
	}

	TCFuture<uint32> CTestActor::f_TestThrowExceptionCaptureScope()
	{
		{
			auto CaptureScope = co_await g_CaptureExceptions;
			DMibError("Test Exception");
		}

		co_return 5;
	}

	TCFuture<uint32> CTestActor::f_TestThrowExceptionCaptureScopeDouble()
	{
		auto CaptureScope = co_await g_CaptureExceptions;
		{
			auto CaptureScope = co_await g_CaptureExceptions;
			DMibError("Test Exception");
		}

		co_return 5;
	}

	TCFuture<uint32> CTestActor::f_TestThrowExceptionCaptureScopeOuterScope()
	{
		auto CaptureScope = co_await g_CaptureExceptions;
		DMibError("Test Exception");

		co_return 5;
	}

	TCFuture<void> CTestActor::f_TestThrowExceptionCaptureScopeNoException()
	{
		auto CaptureScope = co_await g_CaptureExceptions;

		co_return {};
	}

	TCFuture<void> CTestActor::f_TestThrowExceptionCaptureScopeNoExceptionCaught()
	{
		auto CaptureScope = co_await g_CaptureExceptions;
		try
		{
			DMibError("Test Exception");
		}
		catch (...)
		{
		}

		co_return {};
	}

	TCFuture<void> CTestActor::f_TestThrowExceptionCaptureScopeNoExceptionInsideTry()
	{
		try
		{
			auto CaptureScope = co_await g_CaptureExceptions;
			DMibError("Test Exception");
		}
		catch (...)
		{
		}

		co_return {};
	}

	TCFuture<uint32> CTestActor::f_TestThrowExceptionAfterSuspend()
	{
		co_await ECoroutineFlag_CaptureMalterlibExceptions;

		NException::CDisableExceptionTraceScope DisableExceptionTrace;

		[[maybe_unused]] uint32 Value = co_await m_TestActor(&CTestActor2::f_Test);

		DMibError("Test Exception");

		co_return Value;
	}

	TCFuture<void> CTestActor::f_TestVoid()
	{
		co_return {};
	}

	TCFuture<uint32> CTestActor::f_TestMultiCall()
	{
		auto Results = co_await (m_TestActor(&CTestActor2::f_Test) + m_TestActor(&CTestActor2::f_Test));
		auto &[Result0, Result1] = Results;

		auto Results1 = co_await (m_TestActor(&CTestActor2::f_Test) + m_TestActor(&CTestActor2::f_Test)).f_Wrap();
		auto &[Result10, Result11] = Results1;
		co_return Result0 + Result1 + *Result10 + *Result11;
	}

	TCFuture<uint32> CTestActor::f_TestActorResultVector()
	{
		TCFutureVector<uint32> AsyncResults;

		m_TestActor(&CTestActor2::f_Test) > AsyncResults;
		m_TestActor(&CTestActor2::f_Test) > AsyncResults;

		uint32 Value = 0;

		for (auto &Result : co_await fg_AllDoneWrapped(AsyncResults))
			Value += *Result;

		co_return Value;
	}

	TCFuture<uint32> CTestActor::f_TestParameter(uint32 _Value)
	{
		uint32 Value = co_await m_TestActor(&CTestActor2::f_Test);

		co_return Value + _Value;
	}

	// The unsafe direct calls of lambda coroutines below are fixtures for the runtime check of them, which the tests expect
	// to fire.
	// NOLINTBEGIN(malterlib-coroutine-lambda-call)
	TCFuture<uint32> CTestActor::f_TestLambdaReferenceRecursive()
	{
		uint32 Value = co_await
			(
				self / [=, this, Value2 = 20, TestDestruction = CTestDestruction{}]() -> TCFuture<uint32>
				{
					auto Cleanup = g_OnScopeExit / [&]
						{
							DMibFastCheck(TestDestruction.m_Test == 20);
						}
					;
					co_return co_await [=, this]() -> TCFuture<uint32>
						{
							uint32 Value = co_await m_TestActor(&CTestActor2::f_Test);
							co_return Value + Value2;
						}
						()
					;
				}
			)
		;

		co_return Value;
	}

	TCFuture<uint32> CTestActor::f_TestLambdaReferenceRecursiveCorrected()
	{
		uint32 Value = co_await
			(
				self / [=, this, Value2 = 20, TestDestruction = CTestDestruction{}]() -> TCFuture<uint32>
				{
					auto Cleanup = g_OnScopeExit / [&]
						{
							DMibFastCheck(TestDestruction.m_Test == 20);
						}
					;
					co_return co_await
						(
							self / [=, this]() -> TCFuture<uint32>
							{
								auto Cleanup = g_OnScopeExit / [&]
									{
										DMibFastCheck(TestDestruction.m_Test == 20);
									}
								;
								uint32 Value = co_await m_TestActor(&CTestActor2::f_Test);
								co_return Value + Value2;
							}
						)
					;
				}
			)
		;

		co_return Value;
	}

	TCFuture<uint32> CTestActor::f_TestLambdaReference()
	{
		uint32 Value = co_await [=, this, Value2 = 20]() -> TCFuture<uint32>
			{
				uint32 Value = co_await m_TestActor(&CTestActor2::f_Test);
				co_return Value + Value2;
			}
			()
		;

		co_return Value;
	}

	TCFuture<uint32> CTestActor::f_TestLambdaReferenceCorrected()
	{
		uint32 Value = co_await
			(
				self / [=, this, Value2 = 20, TestDestruction = CTestDestruction{}]() -> TCFuture<uint32>
				{
					auto Cleanup = g_OnScopeExit / [&]
						{
							DMibFastCheck(TestDestruction.m_Test == 20);
						}
					;
					uint32 Value = co_await m_TestActor(&CTestActor2::f_Test);
					co_return Value + Value2;
				}
			)
		;

		co_return Value;
	}

	TCFuture<uint32> CTestActor::f_TestLambdaReferenceCorrectedDispatched()
	{
		uint32 Value = co_await
			(
				g_Dispatch / [=, this, Value2 = 20, TestDestruction = CTestDestruction{}]() -> TCFuture<uint32>
				{
					auto Cleanup = g_OnScopeExit / [&]
						{
							DMibFastCheck(TestDestruction.m_Test == 20);
						}
					;
					uint32 Value = co_await m_TestActor(&CTestActor2::f_Test);
					co_return Value + Value2;
				}
			)
		;

		co_return Value;
	}

	TCFuture<uint32> CTestActor::f_TestLambdaReferenceNoCoroDirectReturn()
	{
		co_return co_await [=, this, Value2 = 20]() -> TCFuture<uint32>
			{
				uint32 Value = co_await m_TestActor(&CTestActor2::f_Test);
				co_return Value + Value2;
			}
			()
		;
	}

	TCFuture<uint32> CTestActor::f_TestLambdaReferenceNoCoroDirectReturnCorrected()
	{
		co_return co_await
			(
				self / [=, this, Value2 = 20, TestDestruction = CTestDestruction{}]() -> TCFuture<uint32>
				{
					auto Cleanup = g_OnScopeExit / [&]
						{
							DMibFastCheck(TestDestruction.m_Test == 20);
						}
					;
					uint32 Value = co_await m_TestActor(&CTestActor2::f_Test);
					co_return Value + Value2;
				}
			)
		;
	}

	TCFuture<uint32> CTestActor::f_TestLambdaReferenceNoCoroDirectReturnRecursive()
	{
		co_return co_await
			(
				self / [=, this, Value2 = 20]() -> TCFuture<uint32>
				{
					co_return co_await
						(
							[=, this]() -> TCFuture<uint32>
							{
								uint32 Value = co_await m_TestActor(&CTestActor2::f_Test);
								co_return Value + Value2;
							}
							()
						)
					;
				}
			)
		;
	}

	TCFuture<uint32> CTestActor::f_TestLambdaReferenceNoCoroDirectReturnRecursiveCorrected()
	{
		co_return co_await
			(
				self / [=, this, Value2 = 20, TestDestruction = CTestDestruction{}]() -> TCFuture<uint32>
				{
					auto Cleanup = g_OnScopeExit / [&]
						{
							DMibFastCheck(TestDestruction.m_Test == 20);
						}
					;
					co_return co_await
						(
							self / [=, this]() -> TCFuture<uint32>
							{
								auto Cleanup = g_OnScopeExit / [&]
									{
										DMibFastCheck(TestDestruction.m_Test == 20);
									}
								;
								uint32 Value = co_await m_TestActor(&CTestActor2::f_Test);
								co_return Value + Value2;
							}
						)
					;
				}
			)
		;
	}

	TCFuture<uint32> CTestActor::f_TestLambdaReferenceNoCoroDispatched()
	{
		TCPromise<uint32> Promise;

		[=, this, Value2 = 20]() -> TCFuture<uint32>
		{
			uint32 Value = co_await m_TestActor(&CTestActor2::f_Test);
			co_return Value + Value2;
		}
		() > fg_TempCopy(Promise);

		co_return co_await Promise.f_MoveFuture();
	}

	TCFuture<uint32> CTestActor::f_TestLambdaReferenceNoCoroDispatchedCorrected()
	{
		TCPromise<uint32> Promise;

		self / [=, this, Value2 = 20, TestDestruction = CTestDestruction{}]() -> TCFuture<uint32>
			{
				auto Cleanup = g_OnScopeExit / [&]
					{
						DMibFastCheck(TestDestruction.m_Test == 20);
					}
				;
				uint32 Value = co_await m_TestActor(&CTestActor2::f_Test);
				co_return Value + Value2;
			}
			> fg_TempCopy(Promise)
		;

		co_return co_await Promise.f_MoveFuture();
	}

	TCFuture<uint32> CTestActor::f_TestLambdaReferenceNoCoro()
	{
		TCPromise<uint32> Promise;

		[=, this, Value2 = 20]() -> TCFuture<uint32>
		{
			uint32 Value = co_await m_TestActor(&CTestActor2::f_Test);
			co_return Value + Value2;
		}
		() > fg_TempCopy(Promise);

		co_return co_await Promise.f_MoveFuture();
	}

	// NOLINTEND(malterlib-coroutine-lambda-call)

	TCFuture<uint32> CTestActor::f_TestLambdaReferenceNoCoroCorrected()
	{
		TCPromise<uint32> Promise;

		self / [=, this, Value2 = 20, TestDestruction = CTestDestruction{}]() -> TCFuture<uint32>
			{
				auto Cleanup = g_OnScopeExit / [&]
					{
						DMibFastCheck(TestDestruction.m_Test == 20);
					}
				;
				uint32 Value = co_await m_TestActor(&CTestActor2::f_Test);
				co_return Value + Value2;
			}
			> fg_TempCopy(Promise)
		;

		co_return co_await Promise.f_MoveFuture();
	}

	TCFuture<uint32> CTestActor::f_TestParameterReference(uint32 _Value)
	{
		uint32 Value = co_await m_TestActor(&CTestActor2::f_Test);

		co_return Value + _Value;
	}

	TCFuture<uint32> CTestActor::f_TestParameterReferenceRecursive()
	{
		uint32 RefValue = 20;
		uint32 Value = co_await f_TestParameterReference(RefValue);

		co_return Value;
	}

	TCFuture<uint32> CTestActor::f_TestParameterReferenceRecursiveCorrected()
	{
		uint32 RefValue = 20;
		uint32 Value = co_await f_TestParameterReference(RefValue);

		co_return Value;
	}

	TCFuture<uint32> CTestActor::f_TestParameterReferenceRecursivePack()
	{
		uint32 RefValue = 20;
		auto [Value0, Value1] = co_await (f_TestParameterReference(RefValue) + f_TestParameterReference(RefValue));

		co_return Value0 + Value1;
	}

	TCFuture<uint32> CTestActor::f_TestParameterReferenceRecursivePackCorrected()
	{
		uint32 RefValue = 20;
		auto [Value0, Value1] = co_await (f_TestParameterReference(RefValue) + f_TestParameterReference(RefValue));

		co_return Value0 + Value1;
	}

	TCFuture<uint32> CTestActor::f_TestParameterReferenceRecursiveNoCoro()
	{
		TCPromise<uint32> Promise;
		uint32 RefValue = 20;
		f_TestParameterReference(RefValue) > fg_TempCopy(Promise);
		co_return co_await Promise.f_MoveFuture();
	}

	TCFuture<uint32> CTestActor::f_TestParameterReferenceRecursiveNoCoroCorrected()
	{
		TCPromise<uint32> Promise;
		{
			uint32 RefValue = 20;
			f_TestParameterReference(RefValue) > fg_TempCopy(Promise);
		}
		co_return co_await Promise.f_MoveFuture();
	}

	TCFuture<uint32> CTestActor::f_TestParameterReferenceRecursiveNoCoroDirectReturn()
	{
		TCFuture<uint32> Future;
		{
			uint32 RefValue = 20;
			Future = f_TestParameterReference(RefValue);
		}
		co_return co_await fg_Move(Future);
	}

	TCFuture<uint32> CTestActor::f_TestParameterReferenceRecursiveNoCoroDirectReturnCorrected()
	{
		TCFuture<uint32> Future;
		{
			uint32 RefValue = 20;
			Future = f_TestParameterReference(RefValue);
		}
		co_return co_await fg_Move(Future);
	}

	TCFuture<uint32> CTestActor::f_TestParameterReferenceRecursiveNoCoroDirectReturnSameParams(uint32 _Param)
	{
		TCFuture<uint32> Future;
		{
			uint32 RefValue = 20;
			Future = f_TestParameterReference(RefValue);
		}
		co_return co_await fg_Move(Future);
	}

	TCFuture<uint32> CTestActor::f_TestParameterReferenceRecursiveNoCoroDirectReturnSameParamsCorrected(uint32 _Param)
	{
		TCFuture<uint32> Future;
		{
			uint32 RefValue = 20;
			Future = f_TestParameterReference(RefValue);
		}
		co_return co_await fg_Move(Future);
	}

	TCFuture<uint32> CTestActor::f_TestParameterReferenceRecursiveNoCoroDispatched()
	{
		TCPromise<uint32> Promise;
		{
			uint32 RefValue = 20;
			f_TestParameterReference(RefValue) > fg_TempCopy(Promise);
		}
		co_return co_await Promise.f_MoveFuture();
	}

	TCFuture<uint32> CTestActor::f_TestParameterReferenceRecursiveNoCoroDispatchedCorrected()
	{
		TCPromise<uint32> Promise;
		{
			uint32 RefValue = 20;
			f_TestParameterReference(RefValue) > fg_TempCopy(Promise);
		}
		co_return co_await Promise.f_MoveFuture();
	}

	TCFuture<uint32> CTestActor::f_TestParameterNonReferenceRecursiveNoCoro()
	{
		TCPromise<uint32> Promise;
		{
			uint32 RefValue = 20;
			f_TestParameter(RefValue) > fg_TempCopy(Promise);
		}
		co_return co_await Promise.f_MoveFuture();
	}

	TCFuture<uint32> CTestActor::f_TestParameterNonReferenceRecursiveNoCoroDirectReturn()
	{
		uint32 RefValue = 20;
		co_return co_await f_TestParameter(RefValue);
	}

	TCFuture<uint32> CTestActor::f_TestConcurrentDispatch(uint32 _Value)
	{
		auto [Value0, Value1] = co_await
			(
				g_ConcurrentDispatch / [_Value]
				{
					return _Value * 2;
				}
				+ g_ConcurrentDispatch / [_Value]
				{
					return _Value * 2;
				}
				^ "Error in dispatches"
			)
		;

		co_return Value0 + Value1;
	}

	TCFuture<void> CTestActor::f_TestCoroutineInResultCall(uint32 _Value)
	{
		g_ConcurrentDispatch / [_Value]
			{
				return _Value * 2;
			}
			> [this](TCAsyncResult<uint32> &&_Value) mutable
			{
				self / [=, this, Value = fg_Move(_Value), TestDestruction = CTestDestruction{}]() mutable -> TCFuture<void>
					{
						auto Cleanup = g_OnScopeExit / [&]
							{
								DMibFastCheck(TestDestruction.m_Test == 20);
							}
						;
						if (!Value)
						{
							m_WaitForResultCallToFinish.f_SetException(Value.f_GetException());
							co_return {};
						}

						co_await m_TestActor(&CTestActor2::f_Test);
						m_WaitForResultCallToFinish.f_SetResult(fg_Move(Value));

						co_return {};
					}
					> g_DiscardResult
				;
			}
		;

		co_return {};
	}

	TCFuture<uint32> CTestActor::f_WaitCleanupResultCall()
	{
		co_return co_await m_WaitForResultCallToFinish.f_Future();
	}

	TCFuture<uint32> CTestActor::f_TestActorResultUnwrapped()
	{
		auto Result = co_await (co_await m_TestActor(&CTestActor2::f_Test).f_Wrap() | g_Unwrap);
		auto Result2 = co_await (co_await m_TestActor(&CTestActor2::f_Test).f_Wrap() | (g_Unwrap % "Test error"));

		co_return Result + Result2;
	}

	TCFuture<uint32> CTestActor::f_TestActorResultVoidUnwrapped()
	{
		co_await (co_await m_TestActor(&CTestActor2::f_TestVoid).f_Wrap() | g_Unwrap);
		co_await (co_await m_TestActor(&CTestActor2::f_TestVoid).f_Wrap() | (g_Unwrap % "Test error"));

		co_return 0;
	}

	TCFuture<uint32> CTestActor::f_TestActorResultVectorUnwrapped(uint32 _Value)
	{
		auto fResultContainer = [&]
			{
				TCFutureVector<uint32> Results;
				for (umint iCall = 0; iCall < 10; ++iCall)
					m_TestActor(&CTestActor2::f_Test) > Results;
				return Results;
			}
		;

		uint32 Value = 0;

		for (auto &Result : co_await (co_await fg_AllDoneWrapped(fResultContainer()) | g_Unwrap))
			Value += Result;

		for (auto &Result : co_await (co_await fg_AllDoneWrapped(fResultContainer()) | (g_Unwrap % "Test error")))
			Value += Result;

		co_return Value + _Value;
	}

	TCFuture<uint32> CTestActor::f_TestActorResultVectorVoidUnwrapped(uint32 _Value)
	{
		auto fResultContainer = [&]
			{
				TCFutureVector<void> Results;
				for (umint iCall = 0; iCall < 10; ++iCall)
					m_TestActor(&CTestActor2::f_TestVoid) > Results;
				return Results;
			}
		;

		co_await (co_await fg_AllDoneWrapped(fResultContainer()) | g_Unwrap);
		co_await (co_await fg_AllDoneWrapped(fResultContainer()) | (g_Unwrap % "Test error"));

		co_return _Value;
	}

	TCFuture<uint32> CTestActor::f_TestActorResultMapUnwrapped(uint32 _Value)
	{
		auto fResultContainer = [&]
			{
				TCFutureMap<int, uint32> Results;
				for (int iResult = 0; iResult < 10; ++iResult)
					m_TestActor(&CTestActor2::f_Test) > Results[iResult];
				return Results;
			}
		;

		uint32 Value = 0;

		for (auto &Result : co_await (co_await fg_AllDoneWrapped(fResultContainer()) | g_Unwrap))
			Value += Result;

		for (auto &Result : co_await (co_await fg_AllDoneWrapped(fResultContainer()) | (g_Unwrap % "Test error")))
			Value += Result;

		co_return Value + _Value;
	}

	TCFuture<uint32> CTestActor::f_TestActorResultMapVoidUnwrapped(uint32 _Value)
	{
		auto fResultContainer = [&]
			{
				TCFutureMap<int, void> Results;
				for (int iResult = 0; iResult < 10; ++iResult)
					m_TestActor(&CTestActor2::f_TestVoid) > Results[iResult];
				return Results;
			}
		;

		for (auto &Result : co_await (co_await fg_AllDoneWrapped(fResultContainer()) | g_Unwrap))
			;

		for (auto &Result : co_await (co_await fg_AllDoneWrapped(fResultContainer()) | (g_Unwrap % "Test error")))
			;

		co_return _Value;
	}

	TCFuture<void> CTestActor::f_TestCoroutineInResultCallUnobservedError(uint32 _Value)
	{
		g_ConcurrentDispatch / [_Value]() -> TCFuture<uint32>
			{
				co_return _Value * 2;
			}
			> [this](TCAsyncResult<uint32> &&_Value) mutable
			{
				self / [TestDestruction = CTestDestruction{}]() -> TCFuture<void>
					{
						auto Cleanup = g_OnScopeExit / [&]
							{
								DMibFastCheck(TestDestruction.m_Test == 20);
							}
						;
						co_return DMibErrorInstance("Observed");
					}
					> [](TCAsyncResult<void> &&_Result)
					{
					}
				;
			}
		;

		co_return {};
	}

	TCFuture<void> CTestActor::f_TestOnResumeException(bool _bThrowInitial)
	{
		bool bThrow = _bThrowInitial;
		auto OnResume = co_await fg_OnResume
			(
				[&]() -> NException::CExceptionPointer
				{
					if (bThrow)
						return DMibErrorInstance("Aborted");
					return {};
				}
			)
		;
		bThrow = !_bThrowInitial;
		co_await g_Yield;

		co_return {};
	}

	TCFuture<void> CTestActor::f_TestOnResumeExceptionNoSuspend(bool _bThrowInitial)
	{
		bool bThrow = _bThrowInitial;
		auto OnResume = co_await fg_OnResume
			(
				[&]() -> NException::CExceptionPointer
				{
					if (bThrow)
						return DMibErrorInstance("Aborted");
					return {};
				}
			)
		;
		bThrow = !_bThrowInitial;
		TCPromise<void> Promise;
		Promise.f_SetResult();
		co_await Promise.f_Future();

		co_return {};
	}

	TCFuture<int32> CTestActor::f_TestOnResumeValue(bool _bSetValueInitial)
	{
		bool bSetValue = _bSetValueInitial;
		auto OnResume = co_await fg_OnResume
			(
				[&]() -> TCAsyncResult<int32>
				{
					TCAsyncResult<int32> Result;
					if (bSetValue)
						Result.f_SetResult(42);
					return Result;
				}
			)
		;
		bSetValue = !_bSetValueInitial;
		co_await g_Yield;

		co_return 99;
	}

	TCFuture<int32> CTestActor::f_TestOnResumeValueNoSuspend(bool _bSetValueInitial)
	{
		bool bSetValue = _bSetValueInitial;
		auto OnResume = co_await fg_OnResume
			(
				[&]() -> TCAsyncResult<int32>
				{
					TCAsyncResult<int32> Result;
					if (bSetValue)
						Result.f_SetResult(42);
					return Result;
				}
			)
		;
		bSetValue = !_bSetValueInitial;
		TCPromise<void> Promise;
		Promise.f_SetResult();
		co_await Promise.f_Future();

		co_return 99;
	}

	TCFuture<int32> CTestActor::f_TestOnResumeResultException(bool _bSetExceptionInitial)
	{
		bool bSetException = _bSetExceptionInitial;
		auto OnResume = co_await fg_OnResume
			(
				[&]() -> TCAsyncResult<int32>
				{
					TCAsyncResult<int32> Result;
					if (bSetException)
						Result.f_SetException(DMibErrorInstance("OnResumeException"));
					return Result;
				}
			)
		;
		bSetException = !_bSetExceptionInitial;
		co_await g_Yield;

		co_return 99;
	}

	TCFuture<void> CTestActor::f_TestOnResumeVoidValue(bool _bSetValueInitial)
	{
		bool bSetValue = _bSetValueInitial;
		auto OnResume = co_await fg_OnResume
			(
				[&]() -> TCAsyncResult<void>
				{
					TCAsyncResult<void> Result;
					if (bSetValue)
						Result.f_SetResult();
					return Result;
				}
			)
		;
		bSetValue = !_bSetValueInitial;
		co_await g_Yield;

		co_return {};
	}

	TCFuture<void> CTestActor::f_TestOnResumeVoidException(bool _bSetExceptionInitial)
	{
		bool bSetException = _bSetExceptionInitial;
		auto OnResume = co_await fg_OnResume
			(
				[&]() -> TCAsyncResult<void>
				{
					TCAsyncResult<void> Result;
					if (bSetException)
						Result.f_SetException(DMibErrorInstance("OnResumeVoidException"));
					return Result;
				}
			)
		;
		bSetException = !_bSetExceptionInitial;
		co_await g_Yield;

		co_return {};
	}

	TCFuture<int32> CTestActor::f_TestOnResumeValueWithCaptureExceptions(bool _bSetValueInitial)
	{
		auto CaptureScope = co_await g_CaptureExceptions;

		bool bSetValue = _bSetValueInitial;
		auto OnResume = co_await fg_OnResume
			(
				[&]() -> TCAsyncResult<int32>
				{
					TCAsyncResult<int32> Result;
					if (bSetValue)
						Result.f_SetResult(42);
					return Result;
				}
			)
		;
		bSetValue = !_bSetValueInitial;
		co_await g_Yield;

		co_return 99;
	}

	TCFuture<int32> CTestActor::f_TestOnResumeExceptionWithCaptureExceptions(bool _bSetExceptionInitial)
	{
		auto CaptureScope = co_await g_CaptureExceptions;

		bool bSetException = _bSetExceptionInitial;
		auto OnResume = co_await fg_OnResume
			(
				[&]() -> TCAsyncResult<int32>
				{
					TCAsyncResult<int32> Result;
					if (bSetException)
						Result.f_SetException(DMibErrorInstance("OnResumeWithCapture"));
					return Result;
				}
			)
		;
		bSetException = !_bSetExceptionInitial;
		co_await g_Yield;

		co_return 99;
	}

	TCFuture<void> CTestActor::f_TestCaptureSpecific()
	{
		auto CaptureExceptions = co_await g_CaptureExceptions.f_Specific<CCustomException>();

		DMibCustomException("Test Custom");

		co_return {};
	}

	TCFuture<void> CTestActor::f_TestCaptureSpecificUserMessage()
	{
		auto CaptureExceptions = co_await (g_CaptureExceptions.f_Specific<CCustomException>() % (fg_LogError("Test", "Test") % "User Message Custom"));

		DMibCustomException("Test Custom");

		co_return {};
	}

	TCFuture<void> CTestActor::f_TestCaptureSpecific2()
	{
		auto CaptureExceptions = co_await g_CaptureExceptions.f_Specific<CCustomException, CCustomException2>();

		DMibCustomException2("Test Custom");

		co_return {};
	}

	TCFuture<void> CTestActor::f_TestCaptureSpecificInner()
	{
		auto CaptureExceptions = co_await g_CaptureExceptions;
		{
			auto CaptureExceptions = co_await g_CaptureExceptions.f_Specific<CCustomException, CCustomException2>();
			DMibCustomException2("Test Custom");
		}

		co_return {};
	}

	TCFuture<void> CTestActor::f_TestCaptureSpecificInnerNormal()
	{
		auto CaptureExceptions = co_await g_CaptureExceptions;
		{
			auto CaptureExceptions = co_await g_CaptureExceptions.f_Specific<CCustomException, CCustomException2>();
			DMibError("Test Normal");
		}

		co_return {};
	}

	TCFuture<void> CTestActor::f_TestCaptureSpecificOuter()
	{
		auto CaptureExceptions = co_await g_CaptureExceptions.f_Specific<CCustomException, CCustomException2>();
		{
			auto CaptureExceptions = co_await g_CaptureExceptions;
			DMibError("Test Normal");
		}

		co_return {};
	}

	TCFuture<void> CTestActor::f_TestCaptureLogError()
	{
		auto CaptureExceptions = co_await (g_CaptureExceptions % fg_LogError("Test", "Test"));
		DMibError("Test Log");

		co_return {};
	}

	TCFuture<void> CTestActor::f_TestCaptureLogErrorUserMessage()
	{
		auto CaptureExceptions = co_await (g_CaptureExceptions % (fg_LogError("Test", "Test") % "User Message"));
		DMibError("Test Log");

		co_return {};
	}

	TCFuture<void> CTestActor::f_TestCaptureLogErrorUserMessageNested()
	{
		auto CaptureExceptions = co_await (g_CaptureExceptions % (fg_LogError("Test", "Test") % "User Message"));
		{
			auto CaptureExceptionsNested = co_await (g_CaptureExceptions % (fg_LogError("Test", "Test") % "User Message Nested"));
			DMibError("Test Log");
		}

		co_return {};
	}

	TCFuture<void> CTestActor::f_TestCaptureLogErrorUserMessageLeaked()
	{
		auto CaptureExceptions = co_await (g_CaptureExceptions % (fg_LogError("Test", "Test") % "User Message"));
		try
		{
			auto CaptureExceptionsNested = co_await (g_CaptureExceptions % (fg_LogError("Test", "Test") % "User Message Nested"));
			DMibError("Test Log");
		}
		catch (...)
		{
		}
		DMibError("Test Log2");

		co_return {};
	}

	TCFuture<void> CTestActor::f_TestCaptureSpecificAfterSupend()
	{
		auto CaptureExceptions = co_await (g_CaptureExceptions.f_Specific<CCustomException>() % (fg_LogError("Test", "Test") % "User Message Custom"));

		co_await g_Yield;
		DMibCustomException("Test Custom");

		co_return {};
	}

	TCFuture<void> CTestActor::f_TestCaptureLogErrorAfterSupend()
	{
		auto CaptureExceptions = co_await (g_CaptureExceptions % fg_LogError("Test", "Test"));

		co_await g_Yield;
		DMibError("Test Log");

		co_return {};
	}

	TCFuture<void> CTestActor::f_TestCaptureLogErrorUserMessageAfterSupend()
	{
		auto CaptureExceptions = co_await (g_CaptureExceptions % (fg_LogError("Test", "Test") % "User Message"));

		co_await g_Yield;
		DMibError("Test Log");

		co_return {};
	}

	TCFuture<void> CTestActor::f_TestCaptureLogErrorUserMessageNestedAfterSupend()
	{
		auto CaptureExceptions = co_await (g_CaptureExceptions % (fg_LogError("Test", "Test") % "User Message"));
		{
			auto CaptureExceptionsNested = co_await (g_CaptureExceptions % (fg_LogError("Test", "Test") % "User Message Nested"));
			co_await g_Yield;
			DMibError("Test Log");
		}

		co_return {};
	}

	TCFuture<void> CTestActor::f_TestCaptureLogErrorUserMessageLeakedAfterSupend()
	{
		auto CaptureExceptions = co_await (g_CaptureExceptions % (fg_LogError("Test", "Test") % "User Message"));
		try
		{
			auto CaptureExceptionsNested = co_await (g_CaptureExceptions % (fg_LogError("Test", "Test") % "User Message Nested"));
			co_await g_Yield;
			DMibError("Test Log");
		}
		catch (...)
		{
		}
		DMibError("Test Log2");

		co_return {};
	}

	TCFuture<void> CTestActor::f_TestCaptureLogErrorUserMessageLeakedAfterSupendOuter()
	{
		auto CaptureExceptions = co_await (g_CaptureExceptions % (fg_LogError("Test", "Test") % "User Message"));
		try
		{
			auto CaptureExceptionsNested = co_await (g_CaptureExceptions % (fg_LogError("Test", "Test") % "User Message Nested"));
			DMibError("Test Log");
		}
		catch (...)
		{
		}

		co_await g_Yield;
		DMibError("Test Log2");

		co_return {};
	}

	// Tests fg_OnResume returning a value with g_CaptureExceptions inside try/catch and no outer capture scope.
	TCFuture<int32> CTestActor::f_TestOnResumeValueWithCaptureInsideTryCatch(bool _bReturnValueInitially)
	{
		bool bReturnValue = _bReturnValueInitially;
		try
		{
			auto CaptureExceptionsNested = co_await (g_CaptureExceptions % (fg_LogError("Test", "Test") % "User Message Nested"));
			DMibError("Test Log");
		}
		catch (...)
		{
		}

		auto OnResume = co_await fg_OnResume
			(
				[&]() -> TCAsyncResult<int32>
				{
					TCAsyncResult<int32> Result;
					if (bReturnValue)
						Result.f_SetResult(42);
					return Result;
				}
			)
		;
		bReturnValue = !_bReturnValueInitially;
		co_await g_Yield;

		co_return 99;
	}

	// Tests fg_OnResume returning a value with g_CaptureExceptions inside try/catch and an outer capture scope.
	TCFuture<int32> CTestActor::f_TestOnResumeValueWithCaptureInsideTryCatchOuter(bool _bReturnValueInitially)
	{
		auto CaptureExceptions = co_await (g_CaptureExceptions % (fg_LogError("Test", "Test") % "User Message"));
		bool bReturnValue = _bReturnValueInitially;
		try
		{
			auto CaptureExceptionsNested = co_await (g_CaptureExceptions % (fg_LogError("Test", "Test") % "User Message Nested"));
			DMibError("Test Log");
		}
		catch (...)
		{
		}

		auto OnResume = co_await fg_OnResume
			(
				[&]() -> TCAsyncResult<int32>
				{
					TCAsyncResult<int32> Result;
					if (bReturnValue)
						Result.f_SetResult(42);
					return Result;
				}
			)
		;
		bReturnValue = !_bReturnValueInitially;
		co_await g_Yield;

		co_return 99;
	}

	TCFuture<void> CTestActor::fp_Destroy()
	{
		co_await fg_Move(m_TestActor).f_Destroy();

		co_return {};
	}

	struct CTestDestroyActor : public CActor
	{
		TCFuture<void> f_TestDestroy(TCFuture<void> _ToWaitFor);
	};

	TCFuture<void> CTestDestroyActor::f_TestDestroy(TCFuture<void> _ToWaitFor)
	{
		co_await fg_Move(_ToWaitFor);

		co_return {};
	}

	struct CTestDestroyDelegatedActor : public CActor
	{
		using CActorHolder = CDelegatedActorHolder;

		TCFuture<void> f_TestDestroy(TCFuture<void> _ToWaitFor);
	};

	TCFuture<void> CTestDestroyDelegatedActor::f_TestDestroy(TCFuture<void> _ToWaitFor)
	{
		co_await fg_Move(_ToWaitFor);

		co_return {};
	}

	struct CBaseActor : public CActor
	{
		virtual uint32 f_GetValue();

		virtual uint32 f_GetSpecificValue(uint32 _Value);

		virtual TCFuture<uint32> f_SharedPointer(TCSharedPointer<CStr> _pValue) = 0;
		virtual TCFuture<uint32> f_UniquePointer(TCUniquePointer<CStr> _pValue) = 0;
	};

	uint32 CBaseActor::f_GetValue()
	{
		return 1;
	}

	uint32 CBaseActor::f_GetSpecificValue(uint32 _Value)
	{
		return 0;
	}

	struct CDerivedActor : public CBaseActor
	{
		virtual uint32 f_GetValue() override;

		virtual uint32 f_GetSpecificValue(uint32 _Value) override;

		TCFuture<uint32> f_GetSpecificValueFuture(uint32 _Value);

		TCFuture<uint32> f_GetSpecificValueCoro(uint32 _Value);

		virtual TCFuture<void> fp_Destroy() override;

		TCFuture<uint32> f_SharedPointer(TCSharedPointer<CStr> _pValue) override;

		TCFuture<uint32> f_UniquePointer(TCUniquePointer<CStr> _pValue) override;

		umint m_DummyMember0 = 0;
		umint m_DummyMember1 = 1;
	};

	uint32 CDerivedActor::f_GetValue()
	{
		return 2;
	}

	uint32 CDerivedActor::f_GetSpecificValue(uint32 _Value)
	{
		return _Value;
	}

	TCFuture<uint32> CDerivedActor::f_GetSpecificValueFuture(uint32 _Value)
	{
		co_return _Value;
	}

	TCFuture<uint32> CDerivedActor::f_GetSpecificValueCoro(uint32 _Value)
	{
		co_return _Value;
	}

	TCFuture<void> CDerivedActor::fp_Destroy()
	{
		co_return {};
	}

	TCFuture<uint32> CDerivedActor::f_SharedPointer(TCSharedPointer<CStr> _pValue)
	{
		co_return _pValue->f_ToInt();
	}

	TCFuture<uint32> CDerivedActor::f_UniquePointer(TCUniquePointer<CStr> _pValue)
	{
		co_return _pValue->f_ToInt();
	}

	struct CCoroutines_Tests : public NMib::NTest::CTest
	{
	private:
		struct CAsyncDestroyTestState
		{
			NAtomic::TCAtomic<int32> m_Sequence = 0;
			int32 m_ExitSequence = -1;
			int32 m_DestroyCalledSequence = -1;

			NAtomic::TCAtomic<int32> m_nDestructed = 0;
			NAtomic::TCAtomic<int32> m_nDestroyed = 0;
			NAtomic::TCAtomic<int32> m_nStartDestroy = 0;
		};

		struct CToAsyncDestroy : public CAllowUnsafeThis
		{
			CToAsyncDestroy(TCSharedPointer<CAsyncDestroyTestState> const &_pTestState);

			CToAsyncDestroy(CToAsyncDestroy &&_Other) = default;

			~CToAsyncDestroy();

			TCFuture<void> f_Destroy();

			TCSharedPointer<CAsyncDestroyTestState> m_pTestState;
		};

		struct CGateTestState
		{
			void f_WaitForRelease();

			TCPromiseFuturePair<void> m_Returned;
			NThread::CEventAutoReset m_Release;
			NAtomic::TCAtomic<bool> m_bReleaseTimedOut = false;
			NAtomic::TCAtomic<bool> m_bReleased = false;
			NAtomic::TCAtomic<bool> m_bReleasedAtResult = false;
		};

		struct CAsyncDestroyActor : public CActor
		{
			CAsyncDestroyActor(TCSharedPointer<CAsyncDestroyTestState> const &_pTestState);

			~CAsyncDestroyActor();

			TCFuture<void> fp_Destroy() override;

			TCFuture<void> f_TestDestroy(TCFuture<void> _ToWaitFor);

			TCFuture<void> f_TestDestroyOrder(TCFuture<void> _ToWaitFor0, TCFuture<void> _ToWaitFor1, TCPromise<void> _DestroyStartedPromise);

			TCFuture<void> f_TestDestroyAtOnce(TCFuture<void> _ToWaitFor0, TCPromise<void> _DestroyStartedPromise);

			TCFuture<void> f_TestDestroyAtOnceError(TCPromise<void> _DestroyStartedPromise);

			TCFuture<void> f_TestDestroyAtOnceNoDestory(TCPromise<void> _DestroyStartedPromise);

			TCSharedPointer<CAsyncDestroyTestState> m_pTestState;
		};

		struct CImmediateAsyncDestroyActor : public CAsyncDestroyActor
		{
			CImmediateAsyncDestroyActor(TCSharedPointer<CAsyncDestroyTestState> const &_pTestState);

			TCFuture<void> fp_Destroy() override;
		};

		static TCFuture<void> fsp_TestFinalSuspensionAfterDestroy(TCActor<> _Owner, TCActor<> _ToDestroy);

		static auto fsp_GatedCapture(TCSharedPointer<CGateTestState> const &_pTestState);
		static TCFuture<void> fsp_ExpectResultAfterRelease(TCSharedPointer<CGateTestState> _pTestState, TCFuture<void> _Work, TCActor<> _ToDestroy = {});

		TCFuture<void> fp_BlockOnAllThreads();

		void fp_TestGeneral();

		void fp_TestAuditor();

		void fp_TestDestroy();

		void fp_TestAsyncDestroy();

		void fp_TestOnResume();

		void fp_TestCapture();

		void fp_TestParamDetection();

		void f_DoTests();
	};

	CCoroutines_Tests::CToAsyncDestroy::CToAsyncDestroy(TCSharedPointer<CAsyncDestroyTestState> const &_pTestState)
		: m_pTestState(_pTestState)
	{
	}

	CCoroutines_Tests::CToAsyncDestroy::~CToAsyncDestroy()
	{
		if (m_pTestState)
			++m_pTestState->m_nDestructed;
	}

	TCFuture<void> CCoroutines_Tests::CToAsyncDestroy::f_Destroy()
	{
		++m_pTestState->m_nStartDestroy;
		co_await g_Yield;
		++m_pTestState->m_nDestroyed;
		co_return {};
	}

	void CCoroutines_Tests::CGateTestState::f_WaitForRelease()
	{
		if (m_Release.f_WaitTimeout(g_Timeout))
			m_bReleaseTimedOut.f_Store(true);

		m_bReleased.f_Store(true);
	}

	// A capture of a dispatched function whose destruction waits until the test releases it
	auto CCoroutines_Tests::fsp_GatedCapture(TCSharedPointer<CGateTestState> const &_pTestState)
	{
		return g_OnScopeExit / [pTestState = _pTestState]
			{
				pTestState->f_WaitForRelease();
			}
		;
	}

	// _Work returns and then waits for a gate: its result must come after the test releases the gate, also when _ToDestroy is
	// destroyed before the release. _Work stays held until the end, as by a caller that awaits it: the promise data then outlives a
	// call on a destroyed actor, so its destructor doesn't destroy the frame instead
	TCFuture<void> CCoroutines_Tests::fsp_ExpectResultAfterRelease(TCSharedPointer<CGateTestState> _pTestState, TCFuture<void> _Work, TCActor<> _ToDestroy)
	{
		TCPromiseFuturePair<void> Observed;
		_Work.f_OnResultSet
			(
				[pTestState = _pTestState, Promise = fg_Move(Observed.m_Promise)](TCAsyncResult<void> &&_Result)
				{
					pTestState->m_bReleasedAtResult.f_Store(pTestState->m_bReleased.f_Load());
					Promise.f_SetResult(fg_Move(_Result));
				}
			)
		;

		co_await fg_Move(_pTestState->m_Returned.m_Future).f_Timeout(g_Timeout, "The coroutine didn't return");
		if (!_ToDestroy.f_IsEmpty())
			co_await fg_Move(_ToDestroy).f_Destroy().f_Timeout(g_Timeout, "The actor wasn't destroyed");
		DMibExpect(_Work.f_IsSet(), ==, false);

		_pTestState->m_Release.f_Signal();
		auto Result = co_await fg_Move(Observed.m_Future).f_Timeout(g_Timeout, "No result after the release").f_Wrap();

		DMibExpect(_pTestState->m_bReleaseTimedOut.f_Load(), ==, false);
		DMibExpect(_pTestState->m_bReleasedAtResult.f_Load(), ==, true);
		DMibExpect(!!Result, ==, true);

		co_return {};
	}

	// A coroutine on _Owner waits in final suspension for an async destroy, which finishes on another actor after _ToDestroy is
	// destroyed: the future the caller holds still gets its result
	TCFuture<void> CCoroutines_Tests::fsp_TestFinalSuspensionAfterDestroy(TCActor<> _Owner, TCActor<> _ToDestroy)
	{
		TCSharedPointer<CGateTestState> pTestState = fg_Construct();
		auto TargetCheckout = fg_BlockingActor();
		TCActor<CBlockingActor> Target = TargetCheckout.f_Actor();

		TCFuture<void> Work = g_Dispatch(_Owner) / [pTestState, Target]() -> TCFuture<void>
			{
				auto AsyncDestroy = co_await fg_AsyncDestroyByValue
					(
						[pTestState, Target]() -> TCFuture<void>
						{
							return g_Dispatch(Target) / [pTestState]
								{
									pTestState->f_WaitForRelease();
								}
							;
						}
					)
				;

				pTestState->m_Returned.m_Promise.f_SetResult();

				co_return {};
			}
		;

		co_await fsp_ExpectResultAfterRelease(pTestState, fg_Move(Work), fg_Move(_ToDestroy));

		co_return {};
	}

	CCoroutines_Tests::CAsyncDestroyActor::CAsyncDestroyActor(TCSharedPointer<CAsyncDestroyTestState> const &_pTestState)
		: m_pTestState(_pTestState)
	{
	}

	CCoroutines_Tests::CAsyncDestroyActor::~CAsyncDestroyActor()
	{
		++m_pTestState->m_nDestructed;
	}

	TCFuture<void> CCoroutines_Tests::CAsyncDestroyActor::fp_Destroy()
	{
		++m_pTestState->m_nStartDestroy;
		co_await g_Yield;
		++m_pTestState->m_nDestroyed;
		co_return {};
	}

	TCFuture<void> CCoroutines_Tests::CAsyncDestroyActor::f_TestDestroy(TCFuture<void> _ToWaitFor)
	{
		TCActor<CAsyncDestroyActor> Variable = fg_Construct(m_pTestState);

		auto AsyncDestroy = co_await fg_AsyncDestroy(Variable);

		co_await fg_Move(_ToWaitFor);

		co_return {};
	}

	TCFuture<void> CCoroutines_Tests::CAsyncDestroyActor::f_TestDestroyOrder(TCFuture<void> _ToWaitFor0, TCFuture<void> _ToWaitFor1, TCPromise<void> _DestroyStartedPromise)
	{
		auto AsyncDestroy = co_await fg_AsyncDestroy
			(
				[ToWaitFor1 = fg_Move(_ToWaitFor1), DestroyStartedPromise = fg_Move(_DestroyStartedPromise)]() mutable -> TCFuture<void>
				{
					DestroyStartedPromise.f_SetResult();
					co_await fg_Move(ToWaitFor1);
					co_return {};
				}
			)
		;

		co_await fg_Move(_ToWaitFor0);

		co_return {};
	}

	TCFuture<void> CCoroutines_Tests::CAsyncDestroyActor::f_TestDestroyAtOnce(TCFuture<void> _ToWaitFor0, TCPromise<void> _DestroyStartedPromise)
	{
		auto AsyncDestroy = co_await fg_AsyncDestroy
			(
				[ToWaitFor0 = fg_Move(_ToWaitFor0), DestroyStartedPromise = fg_Move(_DestroyStartedPromise)]() mutable -> TCFuture<void>
				{
					DestroyStartedPromise.f_SetResult();
					co_await fg_Move(ToWaitFor0);
					co_return {};
				}
			)
		;

		co_return {};
	}

	TCFuture<void> CCoroutines_Tests::CAsyncDestroyActor::f_TestDestroyAtOnceError(TCPromise<void> _DestroyStartedPromise)
	{
		auto AsyncDestroy = co_await fg_AsyncDestroy
			(
				[DestroyStartedPromise = fg_Move(_DestroyStartedPromise)]() mutable -> TCFuture<void>
				{
					DestroyStartedPromise.f_SetResult();

					co_return DMibErrorInstance("Testing");
				}
			)
		;

		co_return {};
	}

	TCFuture<void> CCoroutines_Tests::CAsyncDestroyActor::f_TestDestroyAtOnceNoDestory(TCPromise<void> _DestroyStartedPromise)
	{
		_DestroyStartedPromise.f_SetResult();
		co_return {};
	}

	CCoroutines_Tests::CImmediateAsyncDestroyActor::CImmediateAsyncDestroyActor(TCSharedPointer<CAsyncDestroyTestState> const &_pTestState)
		: CAsyncDestroyActor(_pTestState)
	{
	}

	TCFuture<void> CCoroutines_Tests::CImmediateAsyncDestroyActor::fp_Destroy()
	{
		++m_pTestState->m_nStartDestroy;
		++m_pTestState->m_nDestroyed;
		co_return {};
	}

	TCFuture<void> CCoroutines_Tests::fp_BlockOnAllThreads()
	{
		umint nThreads = NSys::fg_Thread_GetVirtualCores();

		TCFutureVector<void> Results;

		for (umint iThread = 0; iThread < nThreads; ++iThread)
		{
			fg_ConcurrentDispatch
				(
					[]
					{
					}
				)
				> Results
			;
		}

		co_await fg_AllDone(Results);

		co_return {};
	}

	void CCoroutines_Tests::fp_TestGeneral()
	{
		DMibTestSuite("General")
		{
			TCActor<CTestActor> TestActor(fg_Construct());
			auto Destroy = g_OnScopeExit / [&]
				{
					fg_Move(TestActor).f_Destroy().f_CallSync();
				}
			;

#if DMibEnableSafeCheck > 0
			NStr::CStr ReferenceThisError = "false 'Unsafe call to coroutine with reference this pointer'";
			DMibExpectViolatesSafeCheck(TestActor(&CTestActor::f_TestLambdaReference).f_CallSync(), ReferenceThisError);
			DMibExpectViolatesSafeCheck(TestActor(&CTestActor::f_TestLambdaReferenceRecursive).f_CallSync(), ReferenceThisError);
			DMibExpectViolatesSafeCheck(TestActor(&CTestActor::f_TestLambdaReferenceNoCoro).f_CallSync(), ReferenceThisError);
#	if DMibConcurrencySupportCoroutineFreeFunctionDebug
			DMibExpectViolatesSafeCheck(TestActor(&CTestActor::f_TestLambdaReferenceNoCoroDirectReturn).f_CallSync(), ReferenceThisError);
			DMibExpectViolatesSafeCheck(TestActor(&CTestActor::f_TestLambdaReferenceNoCoroDirectReturnRecursive).f_CallSync(), ReferenceThisError);
#	endif
			DMibExpectViolatesSafeCheck(TestActor(&CTestActor::f_TestLambdaReferenceNoCoroDispatched).f_CallSync(), ReferenceThisError);
#endif
			TestActor(&CTestActor::f_TestReturn).f_CallSync();

			DMibExpect(TestActor(&CTestActor::f_Test).f_CallSync(), ==, 40);
			DMibExpect(TestActor(&CTestActor::f_TestValue, 55).f_CallSync(), ==, 55);

			DMibExpect(TestActor(&CTestActor::f_TestForwardAsyncResult).f_CallSync(), ==, 40);
			TestActor(&CTestActor::f_TestForwardVoidAsyncResult).f_CallSync();

			DMibExpect(TestActor(&CTestActor::f_TestCleanup).f_CallSync(), ==, 10);
			TestActor(&CTestActor::f_WaitCleanupScope).f_CallSync();

			TestActor(&CTestActor::f_TestVoid).f_CallSync();

			DMibExpect(TestActor(&CTestActor::f_TestReturnPromise).f_CallSync(), ==, 5);
			TestActor(&CTestActor::f_TestReturnVoidPromise).f_CallSync();
			DMibExpect(TestActor(&CTestActor::f_TestFuture).f_CallSync(), ==, 45);

			DMibExpectException(TestActor(&CTestActor::f_TestException).f_CallSync(), DMibErrorInstance("Test Exception"));
			DMibExpectException(TestActor(&CTestActor::f_TestExceptionAfterSuspend).f_CallSync(), DMibErrorInstance("Test Exception"));
			DMibExpectException(TestActor(&CTestActor::f_TestThrowException).f_CallSync(), DMibErrorInstance("Test Exception"));
			DMibExpectException(TestActor(&CTestActor::f_TestThrowExceptionAfterSuspend).f_CallSync(), DMibErrorInstance("Test Exception"));
			DMibExpectException(TestActor(&CTestActor::f_TestRecursiveException).f_CallSync(), DMibErrorInstance("Test Exception"));
			DMibExpectException(TestActor(&CTestActor::f_TestRecursiveWrappedException).f_CallSync(), DMibErrorInstance("Test Exception"));
			DMibExpectException(TestActor(&CTestActor::f_TestRecursiveWrappedExceptionAsyncResult).f_CallSync(), DMibErrorInstance("Test Exception"));
			DMibExpectException(TestActor(&CTestActor::f_TestRecursiveWrappedExceptionAsyncResultVoid).f_CallSync(), DMibErrorInstance("Test Exception"));

			NException::CExceptionPointer pDummy;

			DMibExpectException(TestActor(&CTestActor::f_TestFutureWithError).f_CallSync(), DMibErrorInstanceWrapped("Extra error: Test Exception", pDummy));
			DMibExpectException(TestActor(&CTestActor::f_TestFutureWithErrorWrapped).f_CallSync(), DMibErrorInstanceWrapped("Extra error: Test Exception", pDummy));
			DMibExpectException(TestActor(&CTestActor::f_TestActorCallWithError).f_CallSync(), DMibErrorInstanceWrapped("Extra error: Test Exception", pDummy));
			DMibExpectException(TestActor(&CTestActor::f_TestActorCallWithErrorWrapped).f_CallSync(), DMibErrorInstanceWrapped("Extra error: Test Exception", pDummy));
			DMibExpectException(TestActor(&CTestActor::f_TestActorCallPackWithError).f_CallSync(), DMibErrorInstanceWrapped("Extra error: Test Exception - x2", pDummy));
			DMibExpectException(TestActor(&CTestActor::f_TestActorCallPackWithErrorWrapped).f_CallSync(), DMibErrorInstanceWrapped("Extra error: Test Exception", pDummy));

			DMibExpect(TestActor(&CTestActor::f_TestParameterReference, 25).f_CallSync(), ==, 30);
			DMibExpect(TestActor(&CTestActor::f_TestLambdaReferenceCorrected).f_CallSync(), ==, 25);
			DMibExpect(TestActor(&CTestActor::f_TestLambdaReferenceCorrectedDispatched).f_CallSync(), ==, 25);
			DMibExpect(TestActor(&CTestActor::f_TestLambdaReferenceRecursiveCorrected).f_CallSync(), ==, 25);
			DMibExpect(TestActor(&CTestActor::f_TestLambdaReferenceNoCoroCorrected).f_CallSync(), ==, 25);
			DMibExpect(TestActor(&CTestActor::f_TestLambdaReferenceNoCoroDirectReturnCorrected).f_CallSync(), ==, 25);
			DMibExpect(TestActor(&CTestActor::f_TestLambdaReferenceNoCoroDirectReturnRecursiveCorrected).f_CallSync(), ==, 25);
			DMibExpect(TestActor(&CTestActor::f_TestLambdaReferenceNoCoroDispatchedCorrected).f_CallSync(), ==, 25);
			DMibExpect(TestActor(&CTestActor::f_TestParameterReferenceRecursiveCorrected).f_CallSync(), ==, 25);
			DMibExpect(TestActor(&CTestActor::f_TestParameterReferenceRecursiveNoCoroCorrected).f_CallSync(), ==, 25);
			DMibExpect(TestActor(&CTestActor::f_TestParameterReferenceRecursiveNoCoroDirectReturnCorrected).f_CallSync(), ==, 25);
			DMibExpect(TestActor(&CTestActor::f_TestParameterReferenceRecursiveNoCoroDirectReturnSameParamsCorrected, 20).f_CallSync(), ==, 25);
			DMibExpect(TestActor(&CTestActor::f_TestParameterReferenceRecursiveNoCoroDispatchedCorrected).f_CallSync(), ==, 25);
			DMibExpect(TestActor(&CTestActor::f_TestParameterReferenceRecursivePackCorrected).f_CallSync(), ==, 50);

			DMibExpect(TestActor(&CTestActor::f_TestParameterNonReferenceRecursiveNoCoro).f_CallSync(), ==, 25);
			DMibExpect(TestActor(&CTestActor::f_TestParameterNonReferenceRecursiveNoCoroDirectReturn).f_CallSync(), ==, 25);

			DMibExpect(TestActor(&CTestActor::f_TestMultiCall).f_CallSync(), ==, 20);
			DMibExpect(TestActor(&CTestActor::f_TestActorResultVector).f_CallSync(), ==, 10);

			DMibExpect(TestActor(&CTestActor::f_TestConcurrentDispatch, 2).f_CallSync(), ==, 8);

			TestActor(&CTestActor::f_TestCoroutineInResultCall, 2).f_CallSync();
			DMibExpect(TestActor(&CTestActor::f_WaitCleanupResultCall).f_CallSync(), ==, 4);

			DMibExpect(TestActor(&CTestActor::f_TestActorResultVectorUnwrapped, 2).f_CallSync(), ==, 5 * 10 * 2 + 2);
			DMibExpect(TestActor(&CTestActor::f_TestActorResultMapUnwrapped, 2).f_CallSync(), ==, 5 * 10 * 2 + 2);
			DMibExpect(TestActor(&CTestActor::f_TestActorResultUnwrapped).f_CallSync(), ==, 5 * 2);

			DMibExpect(TestActor(&CTestActor::f_TestActorResultVectorVoidUnwrapped, 2).f_CallSync(), ==, 2);
			DMibExpect(TestActor(&CTestActor::f_TestActorResultMapVoidUnwrapped, 2).f_CallSync(), ==, 2);
			DMibExpect(TestActor(&CTestActor::f_TestActorResultVoidUnwrapped).f_CallSync(), ==, 0);

			TestActor(&CTestActor::f_TestCoroutineInResultCallUnobservedError, 2).f_CallSync();
		};
	}

	void CCoroutines_Tests::fp_TestAuditor()
	{
		DMibTestSuite("Auditor")
		{
			auto AppActor = fg_ConstructActor<CTestDistributedApp>("TestDistAppAuditor");
			AppActor(&CDistributedAppActor::f_StartApp, NEncoding::CEJsonSorted{}, TCActor<CDistiributedAppLogActor>{}, EDistributedAppType_InProcess).f_CallSync();

			DMibExpect(AppActor(&CTestDistributedApp::f_Test).f_CallSync(), ==, 32);
			DMibExpectException(AppActor(&CTestDistributedApp::f_TestFutureWithAuditor).f_CallSync(), DMibErrorInstance("Test Exception"));
			DMibExpectException
				(
					AppActor(&CTestDistributedApp::f_TestFutureWithErrorWithAuditorWith).f_CallSync()
					, DMibErrorInstanceWrapped("Extra error: Test Exception", DMibErrorInstance("Test Exception").f_ExceptionPointer())
				)
			;
			DMibExpectException(AppActor(&CTestDistributedApp::f_TestFutureWithAuditorWithError).f_CallSync(), DMibErrorInstance("Auditor exception"));
			DMibExpectException(AppActor(&CTestDistributedApp::f_TestFutureWithErrorWithAuditorWithError).f_CallSync(), DMibErrorInstance("Auditor exception"));

			AppActor->f_BlockDestroy();
		};
	}

	void CCoroutines_Tests::fp_TestDestroy()
	{
		DMibTestSuite("Destroy")
		{
			TCFuture<void> DestroyFuture;
			{
				TCPromise<void> DestroyPromise;
				{
					TCActor<CTestDestroyActor> TestDestroyActor = fg_Construct();

					DestroyFuture = TestDestroyActor(&CTestDestroyActor::f_TestDestroy, DestroyPromise.f_Future());
					fg_Move(TestDestroyActor).f_Destroy().f_CallSync();
				}
				DestroyPromise.f_SetResult();
			}

			DMibExpectException(fg_Move(DestroyFuture).f_CallSync(), DMibImpErrorInstance(CExceptionActorDeleted, "Actor called has been deleted"));
		};
		DMibTestSuite("Destroy Delegated")
		{
			TCFuture<void> DestroyFuture;
			{
				TCPromise<void> DestroyPromise;
				{
					TCActor<CActor> MainActor = fg_Construct();
					{
						TCActor<CTestDestroyDelegatedActor> TestDestroyActor{fg_Construct(), MainActor};

						DestroyFuture = TestDestroyActor(&CTestDestroyDelegatedActor::f_TestDestroy, DestroyPromise.f_Future());
						fg_Move(TestDestroyActor).f_Destroy().f_CallSync();
					}
				}
				DestroyPromise.f_SetResult();
			}

			DMibExpectException(fg_Move(DestroyFuture).f_CallSync(), DMibImpErrorInstance(CExceptionActorDeleted, "Actor called has been deleted"));
		};
		DMibTestSuite("Destroy Delegated 2")
		{
			TCFuture<void> DestroyFuture;
			{
				TCPromise<void> DestroyPromise;
				{
					TCActor<CActor> MainActor = fg_Construct();
					{
						TCActor<CTestDestroyDelegatedActor> TestDestroyActor{fg_Construct(), MainActor};

						DestroyFuture = TestDestroyActor.f_Bind<&CTestDestroyDelegatedActor::f_TestDestroy>(DestroyPromise.f_Future());
						fg_Move(MainActor).f_Destroy().f_CallSync();
					}
				}
				DestroyPromise.f_SetResult();
			}

			DMibExpectException(fg_Move(DestroyFuture).f_CallSync(), DMibImpErrorInstance(CExceptionActorDeleted, "Actor called has been deleted"));
		};
		DMibTestSuite("Destroy Delegated 3")
		{
			TCFuture<void> DestroyFuture;
			{
				TCPromise<void> DestroyPromise;
				{
					TCActor<CActor> MainActor = fg_Construct();
					{
						TCActor<CTestDestroyDelegatedActor> Delegated{fg_Construct(), MainActor};
						{
							TCActor<CTestDestroyDelegatedActor> TestDestroyActor{fg_Construct(), Delegated};

							DestroyFuture = TestDestroyActor(&CTestDestroyDelegatedActor::f_TestDestroy, DestroyPromise.f_Future());
							fg_Move(MainActor).f_Destroy().f_CallSync();
						}
					}
				}
				DestroyPromise.f_SetResult();
			}

			DMibExpectException(fg_Move(DestroyFuture).f_CallSync(), DMibImpErrorInstance(CExceptionActorDeleted, "Actor called has been deleted"));
		};
	}

	void CCoroutines_Tests::fp_TestAsyncDestroy()
	{
		DMibTestSuite("Async Destroy")
		{
			DMibTestCategory("Sequence") -> TCFuture<void>
			{
				TCSharedPointer<CAsyncDestroyTestState> pTestState = fg_Construct();

				co_await fg_CallSafe
					(
						[pTestState]() -> TCFuture<void>
						{
							CToAsyncDestroy Variable(pTestState);

							auto AsyncDestroy = co_await fg_AsyncDestroy
								(
									[&, pTestState]() -> TCFuture<void>
									{
										auto ToDestroy = fg_Move(Variable);
										pTestState->m_DestroyCalledSequence = pTestState->m_Sequence.f_FetchAdd(1);

										co_await ToDestroy.f_Destroy();

										co_return {};
									}
								)
							;

							co_await g_Yield;

							pTestState->m_ExitSequence = pTestState->m_Sequence.f_FetchAdd(1);

							DMibExpect(pTestState->m_nDestroyed.f_Load(), ==, 0);
							DMibExpect(pTestState->m_nDestructed.f_Load(), ==, 0);

							co_return {};
						}
					)
				;

				DMibExpect(pTestState->m_ExitSequence, ==, 0);
				DMibExpect(pTestState->m_DestroyCalledSequence, ==, 1);
				DMibExpect(pTestState->m_nDestroyed.f_Load(), ==, 1);
				DMibExpect(pTestState->m_nDestructed.f_Load(), ==, 1);

				co_return {};
			};
			DMibTestCategory("Actor") -> TCFuture<void>
			{
				TCSharedPointer<CAsyncDestroyTestState> pTestState = fg_Construct();

				co_await fg_CallSafe
					(
						[pTestState]() -> TCFuture<void>
						{
							TCActor<CAsyncDestroyActor> Variable = fg_Construct(pTestState);

							auto AsyncDestroy = co_await fg_AsyncDestroy(Variable);

							co_await g_Yield;

							DMibExpect(pTestState->m_nDestroyed.f_Load(), ==, 0);
							DMibExpect(pTestState->m_nDestructed.f_Load(), ==, 0);

							co_return {};
						}
					)
				;

				DMibExpect(pTestState->m_nDestroyed.f_Load(), ==, 1);
				DMibExpect(pTestState->m_nDestructed.f_Load(), ==, 1);
				co_return {};
			};

			DMibTestCategory("Actor Abort Suspended") -> TCFuture<void>
			{
				TCSharedPointer<CAsyncDestroyTestState> pTestState = fg_Construct();

				TCFuture<void> DestroyFuture;
				{
					TCPromise<void> DestroyPromise;
					{
						TCActor<CAsyncDestroyActor> TestDestroyActor = fg_Construct(pTestState);

						DestroyFuture = TestDestroyActor(&CAsyncDestroyActor::f_TestDestroy, DestroyPromise.f_Future());
						fg_Move(TestDestroyActor).f_Destroy().f_CallSync();

						DMibExpect(pTestState->m_nDestroyed.f_Load(), ==, 2);
						DMibExpect(pTestState->m_nDestructed.f_Load(), ==, 2);
					}
					DestroyPromise.f_SetResult();
				}

				DMibExpectException(fg_Move(DestroyFuture).f_CallSync(), DMibImpErrorInstance(CExceptionActorDeleted, "Actor called has been deleted"));

				co_return {};
			};

			DMibTestCategory("Actor Abort Suspended Order") -> TCFuture<void>
			{
				TCSharedPointer<CAsyncDestroyTestState> pTestState = fg_Construct();

				TCFuture<void> DestroyFuture;
				{
					TCPromise<void> DestroyPromise0;
					TCPromise<void> DestroyPromise1;
					TCPromise<void> DestroyStartedPromise;
					{
						TCActor<CAsyncDestroyActor> TestDestroyActor = fg_Construct(pTestState);

						DestroyFuture = TestDestroyActor(&CAsyncDestroyActor::f_TestDestroyOrder, DestroyPromise0.f_Future(), DestroyPromise1.f_Future(), DestroyStartedPromise);

						auto DestroyActorFuture = fg_Move(TestDestroyActor).f_Destroy();
						co_await DestroyStartedPromise.f_Future();
						DestroyPromise0.f_SetResult();
						DestroyPromise1.f_SetResult();

						fg_Move(DestroyActorFuture).f_CallSync();

						DMibExpect(pTestState->m_nDestroyed.f_Load(), ==, 1);
						DMibExpect(pTestState->m_nDestructed.f_Load(), ==, 1);
					}
				}

				DMibExpectException(fg_Move(DestroyFuture).f_CallSync(), DMibImpErrorInstance(CExceptionActorDeleted, "Actor called has been deleted"));

				co_return {};
			};

			DMibTestCategory("Actor Async Destroy At Once") -> TCFuture<void>
			{
				TCSharedPointer<CAsyncDestroyTestState> pTestState = fg_Construct();

				TCActor<CAsyncDestroyActor> TestDestroyActor = fg_Construct(pTestState);
				TCFuture<void> DestroyFuture;
				{
					TCPromise<void> DestroyPromise0;
					TCPromise<void> DestroyStartedPromise;
					{
						DestroyFuture = TestDestroyActor(&CAsyncDestroyActor::f_TestDestroyAtOnce, DestroyPromise0.f_Future(), DestroyStartedPromise);

						co_await DestroyStartedPromise.f_Future();
						DestroyPromise0.f_SetResult();
					}
				}

				fg_Move(DestroyFuture).f_CallSync();
				fg_Move(TestDestroyActor).f_Destroy().f_CallSync();

				co_return {};
			};

			DMibTestCategory("Actor Async Destroy At Once Error") -> TCFuture<void>
			{
				TCSharedPointer<CAsyncDestroyTestState> pTestState = fg_Construct();

				TCActor<CAsyncDestroyActor> TestDestroyActor = fg_Construct(pTestState);
				TCFuture<void> DestroyFuture;
				{
					TCPromise<void> DestroyStartedPromise;
					{
						DestroyFuture = TestDestroyActor(&CAsyncDestroyActor::f_TestDestroyAtOnceError, DestroyStartedPromise);

						co_await DestroyStartedPromise.f_Future();
					}
				}

				DMibExpectException(fg_Move(DestroyFuture).f_CallSync(), DMibErrorInstance("Testing"));
				fg_Move(TestDestroyActor).f_Destroy().f_CallSync();

				co_return {};
			};

			DMibTestCategory("Actor Async Destroy At Once Discard") -> TCFuture<void>
			{
				TCSharedPointer<CAsyncDestroyTestState> pTestState = fg_Construct();

				TCActor<CAsyncDestroyActor> TestDestroyActor = fg_Construct(pTestState);
				{
					TCPromise<void> DestroyPromise0;
					TCPromise<void> DestroyStartedPromise;
					{
						{
							TestDestroyActor(&CAsyncDestroyActor::f_TestDestroyAtOnce, DestroyPromise0.f_Future(), DestroyStartedPromise).f_DiscardResult();
						}

						co_await DestroyStartedPromise.f_Future();
						DestroyPromise0.f_SetResult();
					}
				}
				fg_Move(TestDestroyActor).f_Destroy().f_CallSync();

				co_return {};
			};

			DMibTestCategory("Actor Async Destroy At Once Error Discard") -> TCFuture<void>
			{
				TCSharedPointer<CAsyncDestroyTestState> pTestState = fg_Construct();

				TCActor<CAsyncDestroyActor> TestDestroyActor = fg_Construct(pTestState);
				{
					TCPromise<void> DestroyStartedPromise;
					{
						{
							TestDestroyActor(&CAsyncDestroyActor::f_TestDestroyAtOnceError, DestroyStartedPromise).f_DiscardResult();
						}

						co_await DestroyStartedPromise.f_Future();
					}
				}
				fg_Move(TestDestroyActor).f_Destroy().f_CallSync();

				co_return {};
			};

			DMibTestCategory("Actor Async Destroy At Once No Destroy") -> TCFuture<void>
			{
				TCSharedPointer<CAsyncDestroyTestState> pTestState = fg_Construct();

				TCActor<CAsyncDestroyActor> TestDestroyActor = fg_Construct(pTestState);
				{
					TCPromise<void> DestroyStartedPromise;
					{
						{
							TestDestroyActor.f_Bind<&CAsyncDestroyActor::f_TestDestroyAtOnceNoDestory, EVirtualCall::mc_NotVirtual>(DestroyStartedPromise).f_DiscardResult();
						}

						co_await DestroyStartedPromise.f_Future();
					}
				}
				fg_Move(TestDestroyActor).f_Destroy().f_CallSync();

				co_return {};
			};

			DMibTestCategory("Async Generator") -> TCFuture<void>
			{
				TCSharedPointer<CAsyncDestroyTestState> pTestState = fg_Construct();

				auto Generator = fg_CallSafe
					(
						[pTestState]() -> TCAsyncGenerator<uint32>
						{
							TCActor<CAsyncDestroyActor> Variable = fg_Construct(pTestState);

							auto AsyncDestroy = co_await fg_AsyncDestroy(Variable);

							co_yield 1;

							DMibExpect(pTestState->m_nDestroyed.f_Load(), ==, 0);
							DMibExpect(pTestState->m_nDestructed.f_Load(), ==, 0);

							co_return {};
						}
					)
				;

				auto iIterator = co_await fg_Move(Generator).f_GetPipelinedIterator(1);
				DMibTest(DMibExpr(pTestState->m_nDestroyed.f_Load()) == DMibExpr(0) && DMibExpr("2"));
				DMibTest(DMibExpr(pTestState->m_nDestructed.f_Load()) == DMibExpr(0) && DMibExpr("2"));
				DMibAssertTrue(iIterator);
				DMibExpect(*iIterator, ==, 1);

				co_await ++iIterator;
				DMibExpectFalse(iIterator);

				DMibExpect(pTestState->m_nDestroyed.f_Load(), ==, 1);
				DMibExpect(pTestState->m_nDestructed.f_Load(), ==, 1);

				co_return {};
			};

			DMibTestCategory("Aborted Async Generator") -> TCFuture<void>
			{
				TCSharedPointer<CAsyncDestroyTestState> pTestState = fg_Construct();

				auto Generator = fg_CallSafe
					(
						[pTestState]() -> TCAsyncGenerator<uint32>
						{
							TCActor<CAsyncDestroyActor> Variable = fg_Construct(pTestState);

							auto AsyncDestroy = co_await fg_AsyncDestroy(Variable);

							co_yield 1;

							DMibExpect(pTestState->m_nDestroyed.f_Load(), ==, 0);
							DMibExpect(pTestState->m_nDestructed.f_Load(), ==, 0);

							co_yield 1;
							co_yield 1;

							co_return {};
						}
					)
				;

				DMibTest(DMibExpr(pTestState->m_nDestroyed.f_Load()) == DMibExpr(0) && DMibExpr("2"));
				DMibTest(DMibExpr(pTestState->m_nDestructed.f_Load()) == DMibExpr(0) && DMibExpr("2"));

				co_await fg_Move(Generator).f_Destroy();

				// The body of the coroutine dosen't start running until the iterator is gotten
				DMibTest(DMibExpr(pTestState->m_nDestroyed.f_Load()) == DMibExpr(0) && DMibExpr("3"));
				DMibTest(DMibExpr(pTestState->m_nDestructed.f_Load()) == DMibExpr(0) && DMibExpr("3"));

				co_return {};
			};

			DMibTestCategory("Aborted Async Generator Pipelined") -> TCFuture<void>
			{
				TCSharedPointer<CAsyncDestroyTestState> pTestState = fg_Construct();

				auto Generator = fg_CallSafe
					(
						[pTestState]() -> TCAsyncGenerator<uint32>
						{
							TCActor<CAsyncDestroyActor> Variable = fg_Construct(pTestState);

							auto AsyncDestroy = co_await fg_AsyncDestroy(Variable);

							co_yield 1;

							DMibExpect(pTestState->m_nDestroyed.f_Load(), ==, 0);
							DMibExpect(pTestState->m_nDestructed.f_Load(), ==, 0);

							co_yield 1;
							co_yield 1;

							co_return {};
						}
					)
				;

				auto iIterator = co_await fg_Move(Generator).f_GetPipelinedIterator(1);
				DMibTest(DMibExpr(pTestState->m_nDestroyed.f_Load()) == DMibExpr(0) && DMibExpr("2"));
				DMibTest(DMibExpr(pTestState->m_nDestructed.f_Load()) == DMibExpr(0) && DMibExpr("2"));
				DMibAssertTrue(iIterator);
				DMibExpect(*iIterator, ==, 1);

				co_await ++iIterator;
				DMibTest(!!DMibExpr(iIterator) && DMibExpr("2"));

				DMibTest(DMibExpr(pTestState->m_nDestroyed.f_Load()) == DMibExpr(0) && DMibExpr("3"));
				DMibTest(DMibExpr(pTestState->m_nDestructed.f_Load()) == DMibExpr(0) && DMibExpr("3"));

				co_await fg_Move(iIterator).f_Destroy();

				DMibExpect(pTestState->m_nDestroyed.f_Load(), ==, 1);
				DMibExpect(pTestState->m_nDestructed.f_Load(), ==, 1);

				co_return {};
			};

			DMibTestCategory("Aborted Async Generator Simple") -> TCFuture<void>
			{
				TCSharedPointer<CAsyncDestroyTestState> pTestState = fg_Construct();

				auto Generator = fg_CallSafe
					(
						[pTestState]() -> TCAsyncGenerator<uint32>
						{
							TCActor<CAsyncDestroyActor> Variable = fg_Construct(pTestState);

							auto AsyncDestroy = co_await fg_AsyncDestroy(Variable);

							co_yield 1;

							DMibExpect(pTestState->m_nDestroyed.f_Load(), ==, 0);
							DMibExpect(pTestState->m_nDestructed.f_Load(), ==, 0);

							co_yield 1;
							co_yield 1;

							co_return {};
						}
					)
				;

				auto iIterator = co_await fg_Move(Generator).f_GetSimpleIterator();
				DMibTest(DMibExpr(pTestState->m_nDestroyed.f_Load()) == DMibExpr(0) && DMibExpr("2"));
				DMibTest(DMibExpr(pTestState->m_nDestructed.f_Load()) == DMibExpr(0) && DMibExpr("2"));
				DMibAssertTrue(iIterator);
				DMibExpect(*iIterator, ==, 1);

				co_await ++iIterator;
				DMibTest(!!DMibExpr(iIterator) && DMibExpr("2"));

				DMibTest(DMibExpr(pTestState->m_nDestroyed.f_Load()) == DMibExpr(0) && DMibExpr("3"));
				DMibTest(DMibExpr(pTestState->m_nDestructed.f_Load()) == DMibExpr(0) && DMibExpr("3"));

				co_await fg_Move(iIterator).f_Destroy();

				DMibExpect(pTestState->m_nDestroyed.f_Load(), ==, 1);
				DMibExpect(pTestState->m_nDestructed.f_Load(), ==, 1);

				co_return {};
			};

			DMibTestCategory("Abandoned Async Generator Pipelined") -> TCFuture<void>
			{
				TCSharedPointer<CAsyncDestroyTestState> pTestState = fg_Construct();

				auto Generator = fg_CallSafe
					(
						[pTestState]() -> TCAsyncGenerator<uint32>
						{
							TCActor<CImmediateAsyncDestroyActor> Variable = fg_Construct(pTestState);

							auto AsyncDestroy = co_await fg_AsyncDestroy(Variable);

							co_yield 1;

							DMibExpect(pTestState->m_nDestroyed.f_Load(), ==, 0);
							DMibExpect(pTestState->m_nDestructed.f_Load(), ==, 0);

							co_yield 1;
							co_yield 1;

							co_return {};
						}
					)
				;

				{
					auto iIterator = co_await fg_Move(Generator).f_GetPipelinedIterator(1);
					DMibTest(DMibExpr(pTestState->m_nDestroyed.f_Load()) == DMibExpr(0) && DMibExpr("2"));
					DMibTest(DMibExpr(pTestState->m_nDestructed.f_Load()) == DMibExpr(0) && DMibExpr("2"));
					DMibAssertTrue(iIterator);
					DMibExpect(*iIterator, ==, 1);

					co_await ++iIterator;
					DMibTest(!!DMibExpr(iIterator) && DMibExpr("2"));

					DMibTest(DMibExpr(pTestState->m_nDestroyed.f_Load()) == DMibExpr(0) && DMibExpr("3"));
					DMibTest(DMibExpr(pTestState->m_nDestructed.f_Load()) == DMibExpr(0) && DMibExpr("3"));
				}

				co_await fp_BlockOnAllThreads();

				DMibExpect(pTestState->m_nDestroyed.f_Load(), ==, 1);
				DMibExpect(pTestState->m_nDestructed.f_Load(), ==, 1);

				co_return {};
			};

			DMibTestCategory("Abandoned Async Generator Simple") -> TCFuture<void>
			{
				TCSharedPointer<CAsyncDestroyTestState> pTestState = fg_Construct();

				auto Generator = fg_CallSafe
					(
						[pTestState]() -> TCAsyncGenerator<uint32>
						{
							TCActor<CImmediateAsyncDestroyActor> Variable = fg_Construct(pTestState);

							auto AsyncDestroy = co_await fg_AsyncDestroy(Variable);

							co_yield 1;

							DMibExpect(pTestState->m_nDestroyed.f_Load(), ==, 0);
							DMibExpect(pTestState->m_nDestructed.f_Load(), ==, 0);

							co_yield 1;
							co_yield 1;

							co_return {};
						}
					)
				;

				{
					auto iIterator = co_await fg_Move(Generator).f_GetSimpleIterator();
					DMibTest(DMibExpr(pTestState->m_nDestroyed.f_Load()) == DMibExpr(0) && DMibExpr("2"));
					DMibTest(DMibExpr(pTestState->m_nDestructed.f_Load()) == DMibExpr(0) && DMibExpr("2"));
					DMibAssertTrue(iIterator);
					DMibExpect(*iIterator, ==, 1);

					co_await ++iIterator;
					DMibTest(!!DMibExpr(iIterator) && DMibExpr("2"));

					DMibTest(DMibExpr(pTestState->m_nDestroyed.f_Load()) == DMibExpr(0) && DMibExpr("3"));
					DMibTest(DMibExpr(pTestState->m_nDestructed.f_Load()) == DMibExpr(0) && DMibExpr("3"));
				}

				co_await fp_BlockOnAllThreads();

				DMibExpect(pTestState->m_nDestroyed.f_Load(), ==, 1);
				DMibExpect(pTestState->m_nDestructed.f_Load(), ==, 1);

				co_return {};
			};

			DMibTestCategory("Aborted Changed Owner Async Generator Pipelined") -> TCFuture<void>
			{
				TCSharedPointer<CAsyncDestroyTestState> pTestState = fg_Construct();

				auto Generator = fg_CallSafe
					(
						[pTestState]() -> TCAsyncGenerator<uint32>
						{
							TCActor<CAsyncDestroyActor> Variable = fg_Construct(pTestState);

							auto AsyncDestroy = co_await fg_AsyncDestroy(Variable);

							co_await fg_ContinueRunningOnActor(fg_ThisConcurrentActor());

							co_yield 1;
							co_yield 1;
							co_yield 1;

							co_return {};
						}
					)
				;

				auto iIterator = co_await fg_Move(Generator).f_GetPipelinedIterator(1);
				DMibTest(DMibExpr(pTestState->m_nDestroyed.f_Load()) == DMibExpr(0) && DMibExpr("2"));
				DMibTest(DMibExpr(pTestState->m_nDestructed.f_Load()) == DMibExpr(0) && DMibExpr("2"));
				DMibAssertTrue(iIterator);
				DMibExpect(*iIterator, ==, 1);

				co_await ++iIterator;
				DMibTest(!!DMibExpr(iIterator) && DMibExpr("2"));

				DMibTest(DMibExpr(pTestState->m_nDestroyed.f_Load()) == DMibExpr(0) && DMibExpr("3"));
				DMibTest(DMibExpr(pTestState->m_nDestructed.f_Load()) == DMibExpr(0) && DMibExpr("3"));

				co_await fg_Move(iIterator).f_Destroy();

				DMibExpect(pTestState->m_nDestroyed.f_Load(), ==, 1);
				DMibExpect(pTestState->m_nDestructed.f_Load(), ==, 1);

				co_return {};
			};

			DMibTestCategory("Aborted Changed Owner Async Generator Simple") -> TCFuture<void>
			{
				TCSharedPointer<CAsyncDestroyTestState> pTestState = fg_Construct();

				auto Generator = fg_CallSafe
					(
						[pTestState]() -> TCAsyncGenerator<uint32>
						{
							TCActor<CAsyncDestroyActor> Variable = fg_Construct(pTestState);

							auto AsyncDestroy = co_await fg_AsyncDestroy(Variable);

							co_await fg_ContinueRunningOnActor(fg_ThisConcurrentActor());

							co_yield 1;
							co_yield 1;
							co_yield 1;

							co_return {};
						}
					)
				;

				auto iIterator = co_await fg_Move(Generator).f_GetSimpleIterator();
				DMibTest(DMibExpr(pTestState->m_nDestroyed.f_Load()) == DMibExpr(0) && DMibExpr("2"));
				DMibTest(DMibExpr(pTestState->m_nDestructed.f_Load()) == DMibExpr(0) && DMibExpr("2"));
				DMibAssertTrue(iIterator);
				DMibExpect(*iIterator, ==, 1);

				co_await ++iIterator;
				DMibTest(!!DMibExpr(iIterator) && DMibExpr("2"));

				DMibTest(DMibExpr(pTestState->m_nDestroyed.f_Load()) == DMibExpr(0) && DMibExpr("3"));
				DMibTest(DMibExpr(pTestState->m_nDestructed.f_Load()) == DMibExpr(0) && DMibExpr("3"));

				co_await fg_Move(iIterator).f_Destroy();

				DMibExpect(pTestState->m_nDestroyed.f_Load(), ==, 1);
				DMibExpect(pTestState->m_nDestructed.f_Load(), ==, 1);

				co_return {};
			};

			DMibTestCategory("Object") -> TCFuture<void>
			{
				TCSharedPointer<CAsyncDestroyTestState> pTestState = fg_Construct();

				co_await fg_CallSafe
					(
						[pTestState]() -> TCFuture<void>
						{
							CToAsyncDestroy Variable(pTestState);

							auto AsyncDestroy = co_await fg_AsyncDestroy(Variable);

							co_await g_Yield;

							DMibExpect(pTestState->m_nDestroyed.f_Load(), ==, 0);
							DMibExpect(pTestState->m_nDestructed.f_Load(), ==, 0);

							co_return {};
						}
					)
				;

				DMibExpect(pTestState->m_nDestroyed.f_Load(), ==, 1);
				DMibExpect(pTestState->m_nDestructed.f_Load(), ==, 1);
				co_return {};
			};
			DMibTestCategory("Exception") -> TCFuture<void>
			{
				TCSharedPointer<CAsyncDestroyTestState> pTestState = fg_Construct();

				auto Result = co_await fg_CallSafe
					(
						[pTestState]() -> TCFuture<void>
						{
							co_await ECoroutineFlag_CaptureMalterlibExceptions;

							CToAsyncDestroy Variable(pTestState);

							auto AsyncDestroy = co_await fg_AsyncDestroy(Variable);

							co_await g_Yield;

							DMibExpect(pTestState->m_nDestroyed.f_Load(), ==, 0);
							DMibExpect(pTestState->m_nDestructed.f_Load(), ==, 0);

							DMibError("Test");

							co_return {};
						}
					)
					.f_Wrap()
				;

				DMibExpectException(Result.f_Access(), DMibErrorInstance("Test"));

				DMibExpect(pTestState->m_nDestroyed.f_Load(), ==, 1);
				DMibExpect(pTestState->m_nDestructed.f_Load(), ==, 1);
				co_return {};
			};
			DMibTestCategory("Awaited Exception") -> TCFuture<void>
			{
				TCSharedPointer<CAsyncDestroyTestState> pTestState = fg_Construct();

				auto Result = co_await fg_CallSafe
					(
						[pTestState]() -> TCFuture<void>
						{
							co_await ECoroutineFlag_CaptureMalterlibExceptions;

							CToAsyncDestroy Variable(pTestState);

							auto AsyncDestroy = co_await fg_AsyncDestroy
								(
									[&, pTestState]() -> TCFuture<void>
									{
										auto ToDestroy = fg_Move(Variable);
										co_await g_Yield;
										co_await ToDestroy.f_Destroy();
										co_return {};
									}
								)
							;

							DMibExpect(pTestState->m_nDestroyed.f_Load(), ==, 0);
							DMibExpect(pTestState->m_nDestructed.f_Load(), ==, 0);

							co_await fg_CallSafe
								(
									[]() -> TCFuture<void>
									{
										co_return DMibErrorInstance("Test");
									}
								)
							;
							co_return {};
						}
					)
					.f_Wrap()
				;

				DMibExpectException(Result.f_Access(), DMibErrorInstance("Test"));

				DMibExpect(pTestState->m_nDestroyed.f_Load(), ==, 1);
				DMibExpect(pTestState->m_nDestructed.f_Load(), ==, 1);
				co_return {};
			};
			DMibTestCategory("Resume Exception") -> TCFuture<void>
			{
				TCSharedPointer<CAsyncDestroyTestState> pTestState = fg_Construct();

				auto Result = co_await fg_CallSafe
					(
						[pTestState]() -> TCFuture<void>
						{
							co_await ECoroutineFlag_CaptureMalterlibExceptions;

							CToAsyncDestroy Variable(pTestState);

							auto AsyncDestroy = co_await fg_AsyncDestroy
								(
									[&, pTestState]() -> TCFuture<void>
									{
										auto ToDestroy = fg_Move(Variable);
										co_await g_Yield;
										co_await ToDestroy.f_Destroy();
										co_return {};
									}
								)
							;

							bool bThrowResume = false;

							auto OnResume = co_await fg_OnResume
								(
									[&]() -> NException::CExceptionPointer
									{
										if (bThrowResume)
											return DMibErrorInstance("Test");

										return {};
									}
								)
							;

							bThrowResume = true;

							DMibExpect(pTestState->m_nDestroyed.f_Load(), ==, 0);
							DMibExpect(pTestState->m_nDestructed.f_Load(), ==, 0);

							co_await g_Yield;

							co_return {};
						}
					)
					.f_Wrap()
				;

				DMibExpectException(Result.f_Access(), DMibErrorInstance("Test"));

				DMibExpect(pTestState->m_nDestroyed.f_Load(), ==, 1);
				DMibExpect(pTestState->m_nDestructed.f_Load(), ==, 1);
				co_return {};
			};
			DMibTestCategory("Initial Resume Exception") -> TCFuture<void>
			{
				TCSharedPointer<CAsyncDestroyTestState> pTestState = fg_Construct();

				auto Result = co_await fg_CallSafe
					(
						[pTestState]() -> TCFuture<void>
						{
							co_await ECoroutineFlag_CaptureMalterlibExceptions;

							CToAsyncDestroy Variable(pTestState);

							auto AsyncDestroy = co_await fg_AsyncDestroy
								(
									[&, pTestState]() -> TCFuture<void>
									{
										auto ToDestroy = fg_Move(Variable);
										co_await g_Yield;
										co_await ToDestroy.f_Destroy();
										co_return {};
									}
								)
							;

							DMibExpect(pTestState->m_nDestroyed.f_Load(), ==, 0);
							DMibExpect(pTestState->m_nDestructed.f_Load(), ==, 0);

							auto OnResume = co_await fg_OnResume
								(
									[&]() -> NException::CExceptionPointer
									{
										return DMibErrorInstance("Test");

										return {};
									}
								)
							;

							co_return {};
						}
					)
					.f_Wrap()
				;

				DMibExpectException(Result.f_Access(), DMibErrorInstance("Test"));

				DMibExpect(pTestState->m_nDestroyed.f_Load(), ==, 1);
				DMibExpect(pTestState->m_nDestructed.f_Load(), ==, 1);
				co_return {};
			};
			DMibTestCategory("Explicit") -> TCFuture<void>
			{
				TCSharedPointer<CAsyncDestroyTestState> pTestState = fg_Construct();

				co_await fg_CallSafe
					(
						[pTestState]() -> TCFuture<void>
						{
							CToAsyncDestroy Variable(pTestState);

							auto AsyncDestroy = co_await fg_AsyncDestroy(Variable);

							co_await g_Yield;

							DMibExpect(pTestState->m_nDestroyed.f_Load(), ==, 0);
							DMibExpect(pTestState->m_nDestructed.f_Load(), ==, 0);

							co_await fg_Move(AsyncDestroy);

							DMibExpect(pTestState->m_nDestroyed.f_Load(), ==, 1);
							DMibExpect(pTestState->m_nDestructed.f_Load(), ==, 1);

							co_return {};
						}
					)
				;

				{
					DMibTestPath("After");
					DMibExpect(pTestState->m_nDestroyed.f_Load(), ==, 1);
					DMibExpect(pTestState->m_nDestructed.f_Load(), ==, 1);
				}
				co_return {};
			};
			DMibTestCategory("For Loop") -> TCFuture<void>
			{
				TCSharedPointer<CAsyncDestroyTestState> pTestState = fg_Construct();

				co_await fg_CallSafe
					(
						[pTestState]() -> TCFuture<void>
						{
							for (umint iIteration = 0; iIteration < 10; ++iIteration)
							{
								CToAsyncDestroy Variable(pTestState);
								auto AsyncDestroy = co_await fg_AsyncDestroy(Variable);
							}

							DMibExpect(pTestState->m_nStartDestroy.f_Load(), ==, 10);
							DMibExpect(pTestState->m_nDestroyed.f_Load(), ==, 0);
							DMibExpect(pTestState->m_nDestructed.f_Load(), ==, 0);

							co_return {};
						}
					)
				;

				{
					DMibTestPath("After");
					DMibExpect(pTestState->m_nStartDestroy.f_Load(), ==, 10);
					DMibExpect(pTestState->m_nDestroyed.f_Load(), ==, 10);
					DMibExpect(pTestState->m_nDestructed.f_Load(), ==, 10);
				}

				co_return {};
			};
			DMibTestCategory("For Loop Wait") -> TCFuture<void>
			{
				TCSharedPointer<CAsyncDestroyTestState> pTestState = fg_Construct();

				co_await fg_CallSafe
					(
						[pTestState]() -> TCFuture<void>
						{
							for (umint iIteration = 0; iIteration < 10; ++iIteration)
							{
								{
									CToAsyncDestroy Variable(pTestState);
									auto AsyncDestroy = co_await fg_AsyncDestroy(Variable);
								}
								co_await g_AsyncDestroy;
								for (auto &Result : co_await g_AsyncDestroy.f_Wrap())
								{
									if (!Result)
										DMibConOut("Error: {}\n", Result.f_GetExceptionStr());
								}
							}

							DMibExpect(pTestState->m_nStartDestroy.f_Load(), ==, 10);
							DMibExpect(pTestState->m_nDestroyed.f_Load(), ==, 10);
							DMibExpect(pTestState->m_nDestructed.f_Load(), ==, 10);

							co_return {};
						}
					)
				;

				{
					DMibTestPath("After");
					DMibExpect(pTestState->m_nStartDestroy.f_Load(), ==, 10);
					DMibExpect(pTestState->m_nDestroyed.f_Load(), ==, 10);
					DMibExpect(pTestState->m_nDestructed.f_Load(), ==, 10);
				}

				co_return {};
			};
			DMibTestCategory("Destroy exception") -> TCFuture<void>
			{
				TCSharedPointer<CAsyncDestroyTestState> pTestState = fg_Construct();

				auto Result = co_await fg_CallSafe
					(
						[pTestState]() -> TCFuture<void>
						{
							CToAsyncDestroy Variable(pTestState);

							auto AsyncDestroy = co_await fg_AsyncDestroy
								(
									[&, pTestState]() -> TCFuture<void>
									{
										auto ToDestroy = fg_Move(Variable);

										co_await ToDestroy.f_Destroy();

										co_return DMibErrorInstance("Test");
									}
								)
							;

							co_await g_Yield;

							pTestState->m_ExitSequence = pTestState->m_Sequence.f_FetchAdd(1);

							DMibExpect(pTestState->m_nDestroyed.f_Load(), ==, 0);
							DMibExpect(pTestState->m_nDestructed.f_Load(), ==, 0);

							co_return {};
						}
					)
					.f_Wrap()
				;

				DMibExpect(pTestState->m_nDestroyed.f_Load(), ==, 1);
				DMibExpect(pTestState->m_nDestructed.f_Load(), ==, 1);
				DMibExpectException(Result.f_Access(), DMibErrorInstance("Test"));

				co_return {};
			};
			DMibTestCategory("Destroy exception direct") -> TCFuture<void>
			{
				auto Result = co_await fg_CallSafe
					(
						[]() -> TCFuture<void>
						{
							auto AsyncDestroy = co_await fg_AsyncDestroy
								(
									[&]() -> TCFuture<void>
									{
										co_return DMibErrorInstance("Test");
									}
								)
							;

							co_await g_Yield;

							co_return {};
						}
					)
					.f_Wrap()
				;

				DMibExpectException(Result.f_Access(), DMibErrorInstance("Test"));

				co_return {};
			};
			DMibTestCategory("Blocking Actor Checkout") -> TCFuture<void>
			{
				TCSharedPointer<CGateTestState> pTestState = fg_Construct();

				co_await fsp_ExpectResultAfterRelease
					(
						pTestState
						, fg_CallSafe
						(
							[pTestState]() -> TCFuture<void>
							{
								auto BlockingActorCheckout = fg_BlockingActor();
								auto DestroyCheckout = co_await fg_AsyncDestroy(BlockingActorCheckout);

								co_await
									(
										g_Dispatch(BlockingActorCheckout) / [Capture = fsp_GatedCapture(pTestState)]
										{
										}
									)
								;
								pTestState->m_Returned.m_Promise.f_SetResult();

								co_return {};
							}
						)
					)
				;

				co_return {};
			};
			DMibTestCategory("Synchronize On Exit") -> TCFuture<void>
			{
				TCSharedPointer<CGateTestState> pTestState = fg_Construct();

				co_await fsp_ExpectResultAfterRelease
					(
						pTestState
						, fg_CallSafe
						(
							[pTestState]() -> TCFuture<void>
							{
								auto BlockingActorCheckout = fg_BlockingActor();
								auto Synchronize = co_await fg_SynchronizeOnExit(BlockingActorCheckout);

								co_await
									(
										g_Dispatch(BlockingActorCheckout) / [Capture = fsp_GatedCapture(pTestState)]
										{
										}
									)
								;
								pTestState->m_Returned.m_Promise.f_SetResult();

								co_return {};
							}
						)
					)
				;

				co_return {};
			};
			DMibTestCategory("Synchronize On Exit Coroutine") -> TCFuture<void>
			{
				TCSharedPointer<CGateTestState> pTestState = fg_Construct();

				co_await fsp_ExpectResultAfterRelease
					(
						pTestState
						, fg_CallSafe
						(
							[pTestState]() -> TCFuture<void>
							{
								auto BlockingActorCheckout = fg_BlockingActor();
								TCActor<CBlockingActor> Actor = BlockingActorCheckout.f_Actor();
								auto Synchronize = co_await fg_SynchronizeOnExit(Actor);

								co_await
									(
										g_Dispatch(BlockingActorCheckout) / [Capture = fsp_GatedCapture(pTestState)]() -> TCFuture<void>
										{
											co_return {};
										}
									)
								;
								pTestState->m_Returned.m_Promise.f_SetResult();

								co_return {};
							}
						)
					)
				;

				co_return {};
			};
			DMibTestCategory("Synchronize On Exit Empty") -> TCFuture<void>
			{
				co_await fg_CallSafe
					(
						[]() -> TCFuture<void>
						{
							TCActor<> Actor;
							auto Synchronize = co_await fg_SynchronizeOnExit(Actor);

							co_return {};
						}
					)
					.f_Timeout(g_Timeout, "No result")
				;

				co_return {};
			};
			DMibTestCategory("Synchronize On Exit Target Destroyed") -> TCFuture<void>
			{
				// The actor is destroyed after the awaited work and before the synchronizing call, which then has nothing to wait for
				auto Result = co_await fg_CallSafe
					(
						[]() -> TCFuture<void>
						{
							TCActor<> Target = fg_ConstructActor<CActor>();
							auto Synchronize = co_await fg_SynchronizeOnExit(Target);

							co_await
								(
									g_Dispatch(Target) / []
									{
									}
								)
							;

							TCActor<> ToDestroy = Target;
							co_await fg_Move(ToDestroy).f_Destroy();

							co_return {};
						}
					)
					.f_Timeout(g_Timeout, "No result").f_Wrap()
				;

				DMibExpect(!!Result, ==, true);

				co_return {};
			};
			DMibTestCategory("Owner Destroyed In Final Suspension") -> TCFuture<void>
			{
				TCActor<> Owner = fg_ConstructActor<CActor>();
				co_await fsp_TestFinalSuspensionAfterDestroy(Owner, Owner);

				co_return {};
			};
			DMibTestCategory("Delegated Owner Destroyed In Final Suspension") -> TCFuture<void>
			{
				TCActor<CActor> Parent = fg_Construct();
				TCActor<CTestDestroyDelegatedActor> Owner{fg_Construct(), Parent};
				co_await fsp_TestFinalSuspensionAfterDestroy(Owner, Owner);

				co_return {};
			};
			DMibTestCategory("Parent Of Delegated Owner Destroyed In Final Suspension") -> TCFuture<void>
			{
				TCActor<CActor> Parent = fg_Construct();
				TCActor<CTestDestroyDelegatedActor> Owner{fg_Construct(), Parent};
				co_await fsp_TestFinalSuspensionAfterDestroy(Owner, Parent);

				co_return {};
			};
			DMibTestCategory("Synchronize On Exit Checkout Owner Destroyed") -> TCFuture<void>
			{
				// The checkout's synchronizing call waits for the gated destruction of the capture, and the owner of the coroutine is
				// destroyed meanwhile: the caller gets the result once the capture is gone
				TCSharedPointer<CGateTestState> pTestState = fg_Construct();
				TCActor<> Owner = fg_ConstructActor<CActor>();

				TCFuture<void> Work = g_Dispatch(Owner) / [pTestState]() -> TCFuture<void>
					{
						auto Checkout = fg_BlockingActor();
						auto Synchronize = co_await fg_SynchronizeOnExit(Checkout);

						co_await
							(
								g_Dispatch(Checkout) / [Capture = fsp_GatedCapture(pTestState)]
								{
								}
							)
						;
						pTestState->m_Returned.m_Promise.f_SetResult();

						co_return {};
					}
				;

				co_await fsp_ExpectResultAfterRelease(pTestState, fg_Move(Work), fg_Move(Owner));

				co_return {};
			};
#if DMibEnableSafeCheck > 0
			DMibTestCategory("Require co_await") -> TCFuture<void>
			{
				TCSharedPointer<CAsyncDestroyTestState> pTestState = fg_Construct();

				auto Result = co_await fg_CallSafe
					(
						[pTestState]() -> TCFuture<void>
						{
							co_await ECoroutineFlag_CaptureExceptions;

							CToAsyncDestroy Variable(pTestState);
							// NOLINTNEXTLINE(malterlib-async-destroy): deliberately not awaited, this tests the runtime check of a missing co_await
							auto AsyncDestroy = fg_AsyncDestroy(Variable);

							co_return {};
						}
					)
					.f_Wrap()
				;

				DMibExpectException(Result.f_Access(), DMibErrorInstanceSafeCheck("fg_Exchange(mp_bAwaited, true) 'You forgot to co_await the async destroy'"));
				co_return {};
			};
			DMibTestCategory("Require co_await double exception") -> TCFuture<void>
			{
				TCSharedPointer<CAsyncDestroyTestState> pTestState = fg_Construct();

				auto Result = co_await fg_CallSafe
					(
						[pTestState]() -> TCFuture<void>
						{
							co_await ECoroutineFlag_CaptureExceptions;

							CToAsyncDestroy Variable(pTestState);
							// NOLINTNEXTLINE(malterlib-async-destroy): deliberately not awaited, this tests the runtime check of a missing co_await
							auto AsyncDestroy = fg_AsyncDestroy(Variable);

							co_return DMibErrorInstance("Test");

							co_return {};
						}
					)
					.f_Wrap()
				;

				DMibExpectException(Result.f_Access(), DMibErrorInstanceExceptionVector("Test\nfg_Exchange(mp_bAwaited, true) 'You forgot to co_await the async destroy'", {}));
				co_return {};
			};
#endif
		};
	}

	void CCoroutines_Tests::fp_TestOnResume()
	{
		DMibTestSuite("OnResume")
		{
			DMibTestCategory("General")
			{
				TCActor<CTestActor> TestActor(fg_Construct());
				auto Destroy = g_OnScopeExit / [&]
					{
						fg_Move(TestActor).f_Destroy().f_CallSync();
					}
				;

				DMibExpectException(TestActor(&CTestActor::f_TestOnResumeException, false).f_CallSync(), DMibErrorInstance("Aborted"));
				DMibExpectException(TestActor(&CTestActor::f_TestOnResumeException, true).f_CallSync(), DMibErrorInstance("Aborted"));

				DMibExpectException(TestActor(&CTestActor::f_TestOnResumeExceptionNoSuspend, false).f_CallSync());
				DMibExpectException(TestActor(&CTestActor::f_TestOnResumeExceptionNoSuspend, true).f_CallSync(), DMibErrorInstance("Aborted"));

				// TCAsyncResult<int32> - return value on initial call (immediate return)
				DMibExpect(TestActor(&CTestActor::f_TestOnResumeValue, true).f_CallSync(), ==, 42);
				// TCAsyncResult<int32> - return value after suspend (first call empty, second call returns value)
				DMibExpect(TestActor(&CTestActor::f_TestOnResumeValue, false).f_CallSync(), ==, 42);
				// TCAsyncResult<int32> - no suspend, return value on initial call
				DMibExpect(TestActor(&CTestActor::f_TestOnResumeValueNoSuspend, true).f_CallSync(), ==, 42);
				// TCAsyncResult<int32> - no suspend, empty result initially (no suspend means functor not called again, so continues to natural return)
				DMibExpect(TestActor(&CTestActor::f_TestOnResumeValueNoSuspend, false).f_CallSync(), ==, 99);
				// TCAsyncResult<int32> - exception on initial call
				DMibExpectException(TestActor(&CTestActor::f_TestOnResumeResultException, true).f_CallSync(), DMibErrorInstance("OnResumeException"));
				// TCAsyncResult<int32> - exception after suspend
				DMibExpectException(TestActor(&CTestActor::f_TestOnResumeResultException, false).f_CallSync(), DMibErrorInstance("OnResumeException"));

				// TCAsyncResult<void> - return void value on initial call
				DMibExpectException(TestActor(&CTestActor::f_TestOnResumeVoidValue, true).f_CallSync());
				// TCAsyncResult<void> - return void value after suspend
				DMibExpectException(TestActor(&CTestActor::f_TestOnResumeVoidValue, false).f_CallSync());
				// TCAsyncResult<void> - exception on initial call
				DMibExpectException(TestActor(&CTestActor::f_TestOnResumeVoidException, true).f_CallSync(), DMibErrorInstance("OnResumeVoidException"));
				// TCAsyncResult<void> - exception after suspend
				DMibExpectException(TestActor(&CTestActor::f_TestOnResumeVoidException, false).f_CallSync(), DMibErrorInstance("OnResumeVoidException"));

				// fg_OnResume with g_CaptureExceptions - return value initially
				DMibExpect(TestActor(&CTestActor::f_TestOnResumeValueWithCaptureExceptions, true).f_CallSync(), ==, 42);
				// fg_OnResume with g_CaptureExceptions - return value after suspend
				DMibExpect(TestActor(&CTestActor::f_TestOnResumeValueWithCaptureExceptions, false).f_CallSync(), ==, 42);
				// fg_OnResume with g_CaptureExceptions - exception initially
				DMibExpectException(TestActor(&CTestActor::f_TestOnResumeExceptionWithCaptureExceptions, true).f_CallSync(), DMibErrorInstance("OnResumeWithCapture"));
				// fg_OnResume with g_CaptureExceptions - exception after suspend
				DMibExpectException(TestActor(&CTestActor::f_TestOnResumeExceptionWithCaptureExceptions, false).f_CallSync(), DMibErrorInstance("OnResumeWithCapture"));
			};
#if DMibEnableSafeCheck > 0
			DMibTestCategory("Require co_await") -> TCFuture<void>
			{
				auto Result = co_await fg_CallSafe
					(
						[]() -> TCFuture<void>
						{
							co_await ECoroutineFlag_CaptureExceptions;

							auto OnResume = fg_OnResume
								(
									[&]() -> NException::CExceptionPointer
									{
										return {};
									}
								)
							;

							co_return {};
						}
					)
					.f_Wrap()
				;

				DMibExpectException(Result.f_Access(), DMibErrorInstanceSafeCheck("fg_Exchange(mp_bAwaited, true) 'You forgot to co_await the on resume'"));
				co_return {};
			};
			DMibTestCategory("Require co_await double exception") -> TCFuture<void>
			{
				auto Result = co_await fg_CallSafe
					(
						[]() -> TCFuture<void>
						{
							co_await ECoroutineFlag_CaptureExceptions;

							auto OnResume = fg_OnResume
								(
									[&]() -> NException::CExceptionPointer
									{
										return {};
									}
								)
							;

							co_return DMibErrorInstance("Test");

							co_return {};
						}
					)
					.f_Wrap()
				;

				DMibExpectException(Result.f_Access(), DMibErrorInstanceExceptionVector("Test\nfg_Exchange(mp_bAwaited, true) 'You forgot to co_await the on resume'", {}));
				co_return {};
			};
#endif
		};
	}

	void CCoroutines_Tests::fp_TestCapture()
	{
		DMibTestSuite("Capture")
		{
			DMibTestCategory("General")
			{
				NStr::CStr CaptureInsideTryCatchError = "false 'It's not supported to capture exceptions inside a try/catch statement'";

				TCActor<CTestActor> TestActor(fg_Construct());
				auto Destroy = g_OnScopeExit / [&]
					{
						fg_Move(TestActor).f_Destroy().f_CallSync();
					}
				;

				DMibExpectException(TestActor(&CTestActor::f_TestThrowExceptionCaptureScope).f_CallSync(), DMibErrorInstance("Test Exception"));
				DMibExpectException(TestActor(&CTestActor::f_TestThrowExceptionCaptureScopeDouble).f_CallSync(), DMibErrorInstance("Test Exception"));
				DMibExpectException(TestActor(&CTestActor::f_TestThrowExceptionCaptureScopeOuterScope).f_CallSync(), DMibErrorInstance("Test Exception"));
				DMibExpectException(TestActor(&CTestActor::f_TestThrowExceptionCaptureScopeNoException).f_CallSync());
				DMibExpectException(TestActor(&CTestActor::f_TestThrowExceptionCaptureScopeNoExceptionCaught).f_CallSync());

				DMibExpectException(TestActor(&CTestActor::f_TestCaptureSpecific).f_CallSync(), DMibCustomExceptionInstance("Test Custom"));
				DMibExpectException(TestActor(&CTestActor::f_TestCaptureSpecificUserMessage).f_CallSync(), DMibErrorInstance("User Message Custom"));
				DMibExpectException(TestActor(&CTestActor::f_TestCaptureSpecific2).f_CallSync(), DMibCustomException2Instance("Test Custom"));
				DMibExpectException(TestActor(&CTestActor::f_TestCaptureSpecificInner).f_CallSync(), DMibCustomException2Instance("Test Custom"));
				DMibExpectException(TestActor(&CTestActor::f_TestCaptureSpecificInnerNormal).f_CallSync(), DMibErrorInstance("Test Normal"));
				DMibExpectException(TestActor(&CTestActor::f_TestCaptureSpecificOuter).f_CallSync(), DMibErrorInstance("Test Normal"));

				DMibExpectException(TestActor(&CTestActor::f_TestCaptureLogError).f_CallSync(), DMibErrorInstance("Test Log"));
				DMibExpectException(TestActor(&CTestActor::f_TestCaptureLogErrorUserMessage).f_CallSync(), DMibErrorInstance("User Message"));
				DMibExpectException(TestActor(&CTestActor::f_TestCaptureLogErrorUserMessageNested).f_CallSync(), DMibErrorInstance("User Message Nested"));

				DMibExpectException(TestActor(&CTestActor::f_TestCaptureSpecificAfterSupend).f_CallSync(), DMibErrorInstance("User Message Custom"));
				DMibExpectException(TestActor(&CTestActor::f_TestCaptureLogErrorAfterSupend).f_CallSync(), DMibErrorInstance("Test Log"));
				DMibExpectException(TestActor(&CTestActor::f_TestCaptureLogErrorUserMessageAfterSupend).f_CallSync(), DMibErrorInstance("User Message"));
				DMibExpectException(TestActor(&CTestActor::f_TestCaptureLogErrorUserMessageNestedAfterSupend).f_CallSync(), DMibErrorInstance("User Message Nested"));
#if DMibEnableSafeCheck > 0
				DMibExpectViolatesSafeCheck(TestActor(&CTestActor::f_TestThrowExceptionCaptureScopeNoExceptionInsideTry).f_CallSync(), CaptureInsideTryCatchError);
				DMibExpectViolatesSafeCheck(TestActor(&CTestActor::f_TestCaptureLogErrorUserMessageLeaked).f_CallSync(), CaptureInsideTryCatchError)(ETest_ExpectFail);
				DMibExpectViolatesSafeCheck(TestActor(&CTestActor::f_TestCaptureLogErrorUserMessageLeakedAfterSupend).f_CallSync(), CaptureInsideTryCatchError)(ETest_ExpectFail);
				DMibExpectViolatesSafeCheck(TestActor(&CTestActor::f_TestCaptureLogErrorUserMessageLeakedAfterSupendOuter).f_CallSync(), CaptureInsideTryCatchError);

				// fg_OnResume returning value with capture inside try/catch - without outer capture scope
				DMibExpectViolatesSafeCheck(TestActor(&CTestActor::f_TestOnResumeValueWithCaptureInsideTryCatch, true).f_CallSync(), CaptureInsideTryCatchError);
				DMibExpectViolatesSafeCheck(TestActor(&CTestActor::f_TestOnResumeValueWithCaptureInsideTryCatch, false).f_CallSync(), CaptureInsideTryCatchError);

				// fg_OnResume returning value with capture inside try/catch - with outer capture scope
				DMibExpectViolatesSafeCheck(TestActor(&CTestActor::f_TestOnResumeValueWithCaptureInsideTryCatchOuter, true).f_CallSync(), CaptureInsideTryCatchError);
				DMibExpectViolatesSafeCheck(TestActor(&CTestActor::f_TestOnResumeValueWithCaptureInsideTryCatchOuter, false).f_CallSync(), CaptureInsideTryCatchError);
#endif
			};
#if 0
			// Throwing from unhandled_exception is not supported on MSVC
			// Clang doesn't call the correct destructors when throwing from unhandled_exception

			DMibTestCategory("NotCaught")
			{
				if (fg_MemoryManagerFeatures() & EMemoryManagerFeatureFlag_TraceLeaks)
					return; // Clang doesn't call the correct destructors when throwing from unhandled_exception

				CActorRunLoopTestHelper RunLoopHelper;

				auto fTest = [&]() -> TCFuture<void>
					{
						auto CaptureExceptions = co_await (g_CaptureExceptions.f_Specific<CCustomException>() % (fg_LogError("Test", "Test") % "User Message Custom"));
						DMibError("Test Custom");
						co_return {};
					}
				;
				DMibExpectException(fTest().f_CallSync(RunLoopHelper.m_pRunLoop), DMibErrorInstance("Test Custom"));
			};
#endif
		};
	}

	void CCoroutines_Tests::fp_TestParamDetection()
	{
		DMibTestSuite("ParamDetection") -> TCFuture<void>
		{
			CTestClass Testing;

			co_await CTestActor2::fs_TestParams(&Testing, 5);

			co_return {};
		};
	}

	void CCoroutines_Tests::f_DoTests()
	{
#if DMibEnableSafeCheck > 0
		auto bDebugCoroutineSafeCheck = CFutureCoroutineContext::ms_bDebugCoroutineSafeCheck;
		CFutureCoroutineContext::ms_bDebugCoroutineSafeCheck = true;
		auto Cleanup = g_OnScopeExit / [&]
			{
				CFutureCoroutineContext::ms_bDebugCoroutineSafeCheck = bDebugCoroutineSafeCheck;
			}
		;
#endif
		fp_TestGeneral();
		fp_TestAuditor();
		fp_TestDestroy();
		fp_TestAsyncDestroy();
		fp_TestOnResume();
		fp_TestCapture();
		fp_TestParamDetection();
	}

	DMibTestRegister(CCoroutines_Tests, Malterlib::Concurrency);
}
