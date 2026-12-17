// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <Mib/Core/Core>
#include <Mib/Concurrency/ConcurrencyManager>

#include "Malterlib_Concurrency_ActorHolder_OSMainRunLoop.h"

#if defined(DPlatformFamily_macOS)
#	include <Mib/Core/PlatformSpecific/PosixErrNo>
#	include <dispatch/dispatch.h>
#elif defined(DPlatformFamily_Linux)
namespace NMib::NConcurrency::NPrivate
{
	void fg_OSMainRunLoop_Initialize();
	void fg_OSMainRunLoop_Dispatch(NFunction::TCFunctionMovable<void ()> &&_fFunction);
}
#endif

namespace NMib::NConcurrency
{
	COSMainRunLoopActorHolder::COSMainRunLoopActorHolder
		(
			CConcurrencyManager *_pConcurrencyManager
			, bool _bImmediateDelete
			, EPriority _Priority
			, NStorage::TCSharedPointer<ICDistributedActorData> &&_pDistributedActorData
		)
		: CDefaultActorHolder(_pConcurrencyManager, _bImmediateDelete, _Priority, fg_Move(_pDistributedActorData))
	{
#if defined(DPlatformFamily_Linux)
		NPrivate::fg_OSMainRunLoop_Initialize();
#elif !defined(DPlatformFamily_macOS)
		DMibPDebugBreak; // Not implemented
#endif
	}

	COSMainRunLoopActorHolder::~COSMainRunLoopActorHolder()
	{
	}

	void COSMainRunLoopActorHolder::fp_StartQueueProcessing()
	{
	}

	void COSMainRunLoopActorHolder::fp_QueueProcessDestroy(FActorQueueDispatch &&_fFunctor, CConcurrencyThreadLocal &_ThreadLocal)
	{
		TCActorHolderWeakPointer<COSMainRunLoopActorHolder> pThisReference = fg_Explicit(this); // Keep memory alive
		if (fp_AddToQueue(fg_Move(_fFunctor), _ThreadLocal))
		{
#if defined(DPlatformFamily_macOS)
			auto *pThis = this;
			dispatch_async
				(
					dispatch_get_main_queue()
					, ^()
					{
						(void)pThisReference;
						if (pThis->mp_Destroyed.f_Load() >= 4)
							return;
						pThis->fp_RunProcess(fg_ConcurrencyThreadLocal());
					}
				)
			;
#elif defined(DPlatformFamily_Linux)
			NPrivate::fg_OSMainRunLoop_Dispatch
				(
					[pThisReference = fg_Move(pThisReference), pThis = this]
					{
						if (pThis->mp_Destroyed.f_Load() >= 4)
							return;
						pThis->fp_RunProcess(fg_ConcurrencyThreadLocal());
					}
				)
			;
#endif
		}
	}

	void COSMainRunLoopActorHolder::fp_QueueRunProcess(CConcurrencyThreadLocal &_ThreadLocal)
	{
#if defined(DPlatformFamily_macOS)
		TCActorHolderSharedPointer<COSMainRunLoopActorHolder> pThis = fg_Explicit(this);
		dispatch_async
			(
				dispatch_get_main_queue()
				, ^()
				{
					pThis->fp_RunProcess(fg_ConcurrencyThreadLocal());
				}
			)
		;
#elif defined(DPlatformFamily_Linux)
		NPrivate::fg_OSMainRunLoop_Dispatch
			(
				[pThis = TCActorHolderSharedPointer<COSMainRunLoopActorHolder>(fg_Explicit(this))]
				{
					pThis->fp_RunProcess(fg_ConcurrencyThreadLocal());
				}
			)
		;
#endif
	}

	void COSMainRunLoopActorHolder::fp_QueueProcess(FActorQueueDispatch &&_fFunctor, CConcurrencyThreadLocal &_ThreadLocal)
	{
		if (fp_AddToQueue(fg_Move(_fFunctor), _ThreadLocal))
		{
#if defined(DPlatformFamily_macOS)
			TCActorHolderSharedPointer<COSMainRunLoopActorHolder> pThis = fg_Explicit(this);
			dispatch_async
				(
					dispatch_get_main_queue()
					, ^()
					{
						pThis->fp_RunProcess(fg_ConcurrencyThreadLocal());
					}
				)
			;
#elif defined(DPlatformFamily_Linux)
			NPrivate::fg_OSMainRunLoop_Dispatch
				(
					[pThis = TCActorHolderSharedPointer<COSMainRunLoopActorHolder>(fg_Explicit(this))]
					{
						pThis->fp_RunProcess(fg_ConcurrencyThreadLocal());
					}
				)
			;
#endif
		}
	}

	void COSMainRunLoopActorHolder::fp_QueueProcessEntry(CConcurrentRunQueueEntryHolder &&_Entry, CConcurrencyThreadLocal &_ThreadLocal)
	{
		if (fp_AddToQueue(fg_Move(_Entry), _ThreadLocal))
		{
#if defined(DPlatformFamily_macOS)
			TCActorHolderSharedPointer<COSMainRunLoopActorHolder> pThis = fg_Explicit(this);
			dispatch_async
				(
					dispatch_get_main_queue()
					, ^()
					{
						pThis->fp_RunProcess(fg_ConcurrencyThreadLocal());
					}
				)
			;
#elif defined(DPlatformFamily_Linux)
			NPrivate::fg_OSMainRunLoop_Dispatch
				(
					[pThis = TCActorHolderSharedPointer<COSMainRunLoopActorHolder>(fg_Explicit(this))]
					{
						pThis->fp_RunProcess(fg_ConcurrencyThreadLocal());
					}
				)
			;
#endif
		}
	}

	void COSMainRunLoopActorHolder::fp_DestroyThreaded()
	{
		mp_Destroyed.f_Exchange(4);
		CDefaultActorHolder::fp_DestroyThreaded();
	}
}
