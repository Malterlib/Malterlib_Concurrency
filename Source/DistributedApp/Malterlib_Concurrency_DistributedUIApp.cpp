// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "Malterlib_Concurrency_DistributedUIApp.h"

#include <Mib/Encoding/JsonShortcuts>
#include <Mib/Concurrency/OSMainRunLoop>
#include <Mib/Concurrency/ActorHolderOSMainRunLoop>

namespace NMib::NConcurrency
{
	struct CDistributedUIApp::CInternal
	{
		struct CMainLoopActor : public CActor
		{
			using CActorHolder = COSMainRunLoopActorHolder;
		};

		~CInternal();

		NStorage::TCSharedPointer<COSMainRunLoop> m_pRunLoop = fg_Construct();
		TCActor<CMainLoopActor> m_HelperActor{fg_Construct()};
		NStorage::TCOptional<CCurrentActorScope> m_CurrentActor{fg_Construct(fg_ConcurrencyThreadLocal(), m_HelperActor)};
		CRunDistributedAppHelper m_RunHelper;
	};

	CDistributedUIApp::CInternal::~CInternal()
	{
		m_CurrentActor.f_Clear();
		m_HelperActor->f_BlockDestroy(m_pRunLoop->f_ActorDestroyLoop());
		m_HelperActor.f_Clear();
		while (m_pRunLoop->m_RefCount.f_Get() > 0)
			m_pRunLoop->f_WaitOnce();
		m_pRunLoop.f_Clear();
	}

	CDistributedUIApp::CDistributedUIApp(NFunction::TCFunction<TCActor<CDistributedAppActor> ()> const &_fActorFactory)
		: mp_fActorFactory(_fActorFactory)
	{
	}

#if defined(DPlatformFamily_macOS)
#else
	void CDistributedUIApp::fsp_RunMain()
	{
		DMibPDebugBreak; // Not implemented
	}
#endif

	CDistributedUIApp::~CDistributedUIApp() = default;

	NStorage::TCSharedPointer<CRunLoop> CDistributedUIApp::f_GetRunLoop() const
	{
		return mp_pInternal->m_pRunLoop;
	}

	void CDistributedUIApp::fp_AddCommands(CDistributedAppCommandLineSpecification &o_CommandLine, CDistributedAppActor_Settings const &_Settings)
	{
		auto DefaultSection = o_CommandLine.f_GetDefaultSection();

		auto RunCommand = DefaultSection.f_RegisterDirectCommand
			(
				{
					"Names"_o= _o["--run-application"]
					, "Description"_o= "Runs the application.\n"
					, "ErrorOnOptionAsParameter"_o= false
					, "ErrorOnOptionAsParameterWhenDefaultCommand"_o= false
					, "ErrorOnCommandAsParameter"_o= false
					, "GreedyDefaultCommandParameters"_o= true
					, "Parameters"_o=
					{
						"AllParams...?"_o=
						{
							"Type"_o= _o[""]
							, "Default"_o= _o[]
							, "Description"_o= "Catch all parameters."
						}
					}
				}
				, [this](NEncoding::CEJsonSorted const &_Params, CDistributedAppCommandLineClient &_CommandLineClient) -> uint32
				{
					mp_bRunAsApplication = true;
					return 0;
				}
				, EDistributedAppCommandFlag_RunLocalApp | EDistributedAppCommandFlag_WaitForRemotes
			)
		;

		if (!fg_GetSys()->f_GetEnvironmentVariable("TERM"))
			o_CommandLine.f_SetDefaultCommand(RunCommand);
	}

	void CDistributedUIApp::f_Stop()
	{
		if (!mp_pInternal)
			return;

		auto pInternal = fg_Move(mp_pInternal);
		pInternal->m_RunHelper.f_Stop();
	}

	// On Linux a command for the app collects the client info, which reads the terminal's login record, so call this on the
	// main thread with SIGALRM not blocked
	aint CDistributedUIApp::f_Run()
	{
		mp_pInternal = fg_Construct();

		auto Return = mp_pInternal->m_RunHelper.f_RunCommandLine
			(
				mp_fActorFactory
				, [this](NStorage::TCSharedPointer<CDistributedAppCommandLineSpecification> _pCommandLine, CDistributedAppActor_Settings _Settings) -> TCFuture<void>
				{
					fp_AddCommands(*_pCommandLine, _Settings);
					co_return {};
				}
				, false
				, mp_pInternal->m_pRunLoop
			)
		;

		if (mp_bRunAsApplication)
			fsp_RunMain();
		else
			mp_pInternal->m_RunHelper.f_Stop();

		mp_pInternal.f_Clear();

		return Return;
	}
}
