// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

#include <Mib/Core/Core>
#include <Mib/Concurrency/ThreadSafeQueue>
#include <Mib/Concurrency/AsyncResult>

namespace NMib::NConcurrency
{
	struct CThreadPool
	{
		CThreadPool(umint _nThreads = fg_Max(aint(NSys::fg_Thread_GetVirtualCores()) - 3, 0));
		~CThreadPool();

		void f_Dispatch(NFunction::TCFunction<void ()> &&_fFunctor);
		void f_Dispatch(NFunction::TCFunction<void ()> const &_fFunctor);
		bool f_DispatchOne();
		bool f_IsSingleThreaded() const;

	private:
		NContainer::TCVector<NStorage::TCUniquePointer<NThread::CThreadObject>> mp_Threads;
		NContainer::TCThreadSafeQueue<NFunction::TCFunction<void ()>> mp_DispatchQueue;

		NThread::CSemaphore mp_Semaphore;
	};

	extern NStorage::TCAggregate<CThreadPool> g_ThreadPool;

	CThreadPool &fg_DefaultThreadPool();

	template <typename tf_CContainer, typename tf_CFunctor>
	DMibUnverified void fg_ParallellForEach(tf_CContainer &&_Container, DMibRunsGivenFunctionInPlace tf_CFunctor &&_Functor, CThreadPool &_ThreadPool = fg_DefaultThreadPool());
}

#include "Malterlib_Concurrency_ParallellForEach.hpp"

#ifndef DMibPNoShortCuts
using namespace NMib::NConcurrency;
#endif
