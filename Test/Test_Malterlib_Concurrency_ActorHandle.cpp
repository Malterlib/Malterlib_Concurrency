// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <Mib/Core/Core>
#include <Mib/Concurrency/ConcurrencyManager>

using namespace NMib;
using namespace NMib::NConcurrency;

namespace
{
	struct CDerivedActor : public CActor
	{
	};

	struct CActorHandle_Tests : public NTest::CTest
	{
		void f_DoTests();
	};

	void CActorHandle_Tests::f_DoTests()
	{
		DMibTestSuite("MoveToBase")
		{
			TCActor<CDerivedActor> Derived = fg_Construct();
			auto *pInternal = Derived.f_Get();

			TCActor<CActor> Base(fg_Move(Derived));

			DMibExpectTrue(Derived.f_IsEmpty()); // The share went with the move
			DMibExpect((void *)Base.f_Get(), ==, (void *)pInternal);

			Base->f_BlockDestroy();
		};
	}

	DMibTestRegister(CActorHandle_Tests, Malterlib::Concurrency);
}
