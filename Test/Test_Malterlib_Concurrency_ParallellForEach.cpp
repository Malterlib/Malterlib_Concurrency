// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <Mib/Concurrency/ParallellForEach>
#include <Mib/Test/Exception>

namespace NMib::NConcurrency
{
	struct CParallellForEach_Tests : NTest::CTest
	{
		void f_DoTests();
	};

	void CParallellForEach_Tests::f_DoTests()
	{
		DMibTestSuite("Completion and Exception Propagation")
		{
			bool bAllProcessed = true;
			TCAsyncResult<void> ExceptionResult;

			// Construct the pool on a separate thread because CThreadPool can change the calling thread's NUMA affinity.
			auto pThread = NThread::CThreadObject::fs_StartThread
				(
					[&](NThread::CThreadObject *_pThread) -> aint
					{
						CThreadPool ThreadPool(4);

						// Repeat short runs to exercise both orders in which the caller and the last worker can finish.
						for (umint iRun = 0; iRun < 2000; ++iRun)
						{
							NContainer::TCVector<NAtomic::TCAtomic<umint>> Counts;
							Counts.f_SetLen(8);

							fg_ParallellForEach
								(
									Counts
									, [](NAtomic::TCAtomic<umint> &_Count)
									{
										++_Count;
									}
									, ThreadPool
								)
							;

							for (auto &Count : Counts)
							{
								if (Count.f_Load() != 1)
									bAllProcessed = false;
							}
						}

						NContainer::TCVector<umint> Values;
						Values.f_SetLen(16);

						try
						{
							fg_ParallellForEach
								(
									Values
									, [](umint &_Value)
									{
										DMibError("Test");
									}
									, ThreadPool
								)
							;

							ExceptionResult.f_SetResult();
						}
						catch (...)
						{
							ExceptionResult.f_SetCurrentException();
						}

						return 0;
					}
					, "ParallellForEachTest"
				)
			;

			pThread.f_Clear();

			DMibExpectTrue(bAllProcessed);
			DMibExpectException(ExceptionResult.f_Get(), DMibErrorInstance("Test"));
		};
	}

	DMibTestRegister(CParallellForEach_Tests, Malterlib::Concurrency);
}
