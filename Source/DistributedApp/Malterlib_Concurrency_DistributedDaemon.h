// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

#include <Mib/Core/Core>
#include <Mib/Daemon/Daemon>
#include <Mib/Container/Vector>

#include "Malterlib_Concurrency_DistributedApp.h"

namespace NMib::NConcurrency
{
	struct CDistributedDaemon : public CAllowUnsafeThis
	{
		CDistributedDaemon
			(
				NStr::CStr const &_DaemonName
				, NStr::CStr const &_DaemonDisplayName
				, NStr::CStr const &_DaemonDescription
				, NFunction::TCFunction<TCActor<CDistributedAppActor> ()> const &_fActorFactory
			)
		;
		~CDistributedDaemon();

		aint f_Run();

		NStr::CStr const m_DaemonName;
		NStr::CStr const m_DaemonDisplayName;
		NStr::CStr const m_DaemonDescription;
		TCActor<CDistributedAppActor> m_AppActor;
		NStr::CStr m_Icon = "MalterlibLogo.png";
		NDaemon::EDaemonMode m_DefaultMode = NDaemon::EDaemonMode_Global;
		bool m_bAlwaysRunStatusApp = false;
		NStorage::TCSharedPointer<CRunLoop> m_pRunLoop;
		EExecutionPriority m_ExecutionPriority = EExecutionPriority_Normal;
		NContainer::TCVector<NStr::CStr> m_DaemonDependencies;
		bool m_bRequiresGraphicalSessionInUserMode = true;
		bool m_bRunLoopOnMainThread = false; // While the daemon runs, its main thread runs m_pRunLoop, for actors that run on the main thread on Linux

	private:
		void fp_AddDaemonCommands(CDistributedAppCommandLineSpecification &o_CommandLine, CDistributedAppActor_Settings const &_Settings, NEncoding::CEJsonSorted &&_DaemonSettings);

		NFunction::TCFunction<TCActor<CDistributedAppActor> ()> mp_fActorFactory;
		CDistributedAppActor_Settings mp_Settings;
	};
}
