// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <Mib/Concurrency/ConcurrencyManager>
#include <Mib/Concurrency/ParallellForEach>
#include <Mib/Test/Exception>

namespace NMib::NConcurrency
{
	namespace
	{
		// Occupies the stack that the call before it used, and tells whether something else writes there
		inline_never bool fg_IsEndedStackWritten()
		{
			uint32 volatile Stack[2048];
			for (umint iWord = 0; iWord < 2048; ++iWord)
				Stack[iWord] = uint32(iWord);

			for (umint iYield = 0; iYield < 256; ++iYield)
				yield_cpu;

			bool bWritten = false;
			for (umint iWord = 0; iWord < 2048; ++iWord)
			{
				if (Stack[iWord] != uint32(iWord))
					bWritten = true;
			}

			return bWritten;
		}
	}

	struct CParallellForEach_Tests : NTest::CTest
	{
		void f_DoTests();
	};

	void CParallellForEach_Tests::f_DoTests()
	{
		DMibTestSuite("NothingOutlivesTheCall")
		{
			CThreadPool ThreadPool(4);
			bool bAllCalled = true;
			umint nWritten = 0;
			for (umint iIteration = 0; iIteration < 20000; ++iIteration)
			{
				NContainer::TCVector<zuint32> Values;
				Values.f_SetLen(4);
				fg_ParallellForEach
					(
						Values
						, [](zuint32 &o_Value)
						{
							++o_Value;
						}
						, ThreadPool
					)
				;
				if (fg_IsEndedStackWritten())
					++nWritten;

				for (auto &Value : Values)
				{
					if (Value != 1)
						bAllCalled = false;
				}
			}
			DMibExpectTrue(bAllCalled);
			DMibExpect(nWritten, ==, umint(0));
		};

		DMibTestSuite("Exceptions")
		{
			CThreadPool ThreadPool(4);
			for (umint iThrow : {umint(0), umint(7), umint(15)})
			{
				DMibTestPath(NStr::CStr::fs_ToStr(iThrow));

				NContainer::TCVector<umint> Values;
				for (umint iValue = 0; iValue < 16; ++iValue)
					Values.f_Insert(iValue);

				NAtomic::TCAtomic<umint> nCalled = 0;
				DMibExpectException
					(
						fg_ParallellForEach
						(
							Values
							, [&](umint _iValue)
							{
								++nCalled;
								if (_iValue == iThrow)
									DMibError("Functor failed");
							}
							, ThreadPool
						)
						, DMibErrorInstance("Functor failed")
					)
				;
				DMibExpect(nCalled.f_Load(), ==, umint(16));

				umint iCaught = 1000;
				try
				{
					fg_ParallellForEach
						(
							Values
							, [&](umint _iValue)
							{
								if (_iValue == iThrow)
									throw _iValue;
							}
							, ThreadPool
						)
					;
				}
				catch (umint _iValue)
				{
					iCaught = _iValue;
				}
				DMibExpect(iCaught, ==, iThrow);
			}
		};
	}

	DMibTestRegister(CParallellForEach_Tests, Malterlib::Concurrency);
}
