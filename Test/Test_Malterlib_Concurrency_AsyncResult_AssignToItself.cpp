// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <Mib/Concurrency/ConcurrencyManager>
#include <Mib/Test/Exception>

using namespace NMib;
using namespace NMib::NConcurrency;
using namespace NMib::NStr;

namespace
{
	struct CAsyncResultAssignToItself_Tests : public NTest::CTest
	{
		void f_DoTests();
	};

	// A value that shows when it is read after its end
	struct CMarkedValue
	{
		CMarkedValue(int _Value);
		CMarkedValue(CMarkedValue const &_Other) = default;
		~CMarkedValue();

		int m_Value;
	};

	CMarkedValue::CMarkedValue(int _Value)
		: m_Value(_Value)
	{
	}

	CMarkedValue::~CMarkedValue()
	{
		fg_Volatile(m_Value) = -1;
	}

	void CAsyncResultAssignToItself_Tests::f_DoTests()
	{
		DMibTestSuite("Value")
		{
			TCAsyncResult<CMarkedValue> Result;
			Result.f_SetResult(CMarkedValue(5));
			auto &Alias = Result;

			{
				DMibTestPath("Copy");
				Result = Alias;
				DMibAssertTrue(!!Result);
				DMibExpect(Result->m_Value, ==, 5);
			}

			{
				DMibTestPath("Move");
				Result = fg_Move(Alias);
				DMibAssertTrue(!!Result);
				DMibExpect(Result->m_Value, ==, 5);
			}
		};

		DMibTestSuite("Exception")
		{
			TCAsyncResult<void> Result;
			Result.f_SetException(DMibErrorInstance("The error of the result"));
			auto &Alias = Result;

			{
				DMibTestPath("Copy");
				Result = Alias;
				DMibAssertFalse(!!Result);
				DMibExpect(Result.f_GetExceptionStr(), ==, CStr("The error of the result"));
			}

			{
				DMibTestPath("Move");
				Result = fg_Move(Alias);
				DMibAssertFalse(!!Result);
				DMibExpect(Result.f_GetExceptionStr(), ==, CStr("The error of the result"));
			}
		};
	}

	DMibTestRegister(CAsyncResultAssignToItself_Tests, Malterlib::Concurrency);
}
