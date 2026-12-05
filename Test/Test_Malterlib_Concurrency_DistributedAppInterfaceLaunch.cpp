// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <Mib/Test/Exception>
#include <Mib/Concurrency/DistributedActorTestHelpers>
#include <Mib/Concurrency/DistributedActorTrustManager>
#include <Mib/Concurrency/DistributedAppInterfaceLaunch>
#include <Mib/Concurrency/DistributedTrustTestHelpers>
#include <Mib/Process/StdIn>

using namespace NMib;
using namespace NMib::NConcurrency;
using namespace NMib::NContainer;
using namespace NMib::NStr;
using namespace NMib::NProcess;
using namespace NMib::NTest;

static fp64 gs_Timeout = 60.0 * gc_TimeoutMultiplier;

namespace
{
	constexpr umint gc_nSequentialRequests = 4;
	// The burst is one write within PIPE_BUF (512 bytes on POSIX) and the console's write size on Windows, so the launch reads it at once and
	// every request of it arrives while one ticket is generated or sent.
	constexpr umint gc_nBurstRequests = 16;

	// Runs in the launched process. Requests tickets through stderr as a distributed app does, and prints the tickets it gets on stdout.
	void fg_RequestTicketsFromLaunch()
	{
		CStr RequestMagic = fg_GetSys()->f_GetProtectedEnvironmentVariable("MalterlibDistributedAppInterfaceServerRequestTicket");
		DMibAssertFalse(RequestMagic.f_IsEmpty());

		CStr TicketPrefix = RequestMagic + ":";
		CBlockingStdInReader StdIn;

		auto fReadTicket = [&]() -> CStr
			{
				while (true)
				{
					CStr Line = StdIn.f_ReadLine();
					if (Line.f_StartsWith(TicketPrefix))
						return Line.f_Extract(TicketPrefix.f_GetLen()).f_Trim();
				}
			}
		;

		for (umint iRequest = 0; iRequest < gc_nSequentialRequests; ++iRequest)
		{
			DMibConErrOut("{}\n", RequestMagic);
			DMibConOut("Ticket:{}\n", fReadTicket());
		}

		CStr BurstRequests;
		for (umint iRequest = 0; iRequest < gc_nBurstRequests; ++iRequest)
			BurstRequests += RequestMagic + "\n";

		DMibConErrOut("{}", BurstRequests);
		DMibConOut("BurstTicket:{}\n", fReadTicket());
	}

	struct CDistributedAppInterfaceLaunch_Tests : public CTest
	{
		void f_DoTests();
	};

	void CDistributedAppInterfaceLaunch_Tests::f_DoTests()
	{
		DMibTestSuite("Ticket requests")
		{
			if (fg_TestReportFlags() & ETestReportFlag_ProcessRecursive)
			{
				fg_RequestTicketsFromLaunch();
				return;
			}

			CActorRunLoopTestHelper RunLoopHelper;

			CStr RootDirectory = NFile::CFile::fs_GetProgramDirectory() / "DistributedAppInterfaceLaunchTests";
			fg_TestAddCleanupPath(RootDirectory);
			NFile::CFile::fs_CreateDirectory(RootDirectory);

			CTrustManagerTestHelper ServerState;
			CTrustManagerTestHelper ClientState;

			TCActor<CDistributedActorTrustManager> ServerTrustManager = ServerState.f_TrustManager("Server");
			TCActor<CDistributedActorTrustManager> ClientTrustManager = ClientState.f_TrustManager("Client");
			auto CleanupTrustManagers = g_OnScopeExit / [&]
				{
					ClientTrustManager->f_BlockDestroy(RunLoopHelper.m_pRunLoop->f_ActorDestroyLoop());
					ServerTrustManager->f_BlockDestroy(RunLoopHelper.m_pRunLoop->f_ActorDestroyLoop());
				}
			;

			CDistributedActorTrustManager_Address ServerAddress;
			ServerAddress.m_URL = "wss://[UNIX(666):{}]/"_f << NNetwork::fg_GetSafeUnixSocketPath(RootDirectory / "Server.sock");
			ServerTrustManager(&CDistributedActorTrustManager::f_AddListen, ServerAddress, 0).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);

			TCActor<CDistributedAppInterfaceLaunchActor> Launch = fg_ConstructActor<CDistributedAppInterfaceLaunchActor>
				(
					ServerAddress.m_URL
					, ServerTrustManager
					, g_ActorFunctor(fg_ConcurrentActor()) / [](CStr _HostID, CCallingHostInfo _HostInfo, CByteVector _CertificateRequest) -> TCFuture<void>
					{
						co_return {};
					}
					, g_ActorFunctor(fg_ConcurrentActor()) / [](CStr _Error) -> TCFuture<void>
					{
						co_return {};
					}
					, "TicketRequests"
					, "TicketRequests"
					, false
				)
			;
			auto CleanupLaunch = g_OnScopeExit / [&]
				{
					Launch->f_BlockDestroy(RunLoopHelper.m_pRunLoop->f_ActorDestroyLoop());
				}
			;

			CProcessLaunchActor::CSimpleLaunch SimpleLaunch
				(
					NFile::CFile::fs_GetProgramPath()
					, fg_CreateVector<CStr>("--test", fg_TestGetCurrentPath(), "--process-recursive")
					, RootDirectory
					, CProcessLaunchActor::ESimpleLaunchFlag_None
				)
			;

			auto LaunchResult = Launch(&CProcessLaunchActor::f_LaunchSimple, fg_Move(SimpleLaunch)).f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout);
			if (LaunchResult.m_ExitCode)
				DMibConErrOut("{}\n", LaunchResult.f_GetCombinedOut());
			DMibAssert(LaunchResult.m_ExitCode, ==, 0);

			TCVector<CStr> Tickets;
			CStr BurstTicket;
			CStr StdOut = LaunchResult.f_GetStdOut();
			while (!StdOut.f_IsEmpty())
			{
				CStr Line = fg_GetStrLineSep(StdOut).f_Trim();
				if (Line.f_StartsWith("Ticket:"))
					Tickets.f_Insert(Line.f_Extract(fg_StrLen("Ticket:")));
				else if (Line.f_StartsWith("BurstTicket:"))
					BurstTicket = Line.f_Extract(fg_StrLen("BurstTicket:"));
			}

			DMibAssert(Tickets.f_GetLen(), ==, gc_nSequentialRequests);
			DMibAssertFalse(BurstTicket.f_IsEmpty());

			auto fRedeem = [&](CStr const &_Ticket)
				{
					return ClientTrustManager
						(
							&CDistributedActorTrustManager::f_AddClientConnection
							, CDistributedActorTrustManager::CTrustTicket::fs_FromStringTicket(_Ticket)
							, gs_Timeout / 2
							, -1
							, 0
						)
						.f_CallSync(RunLoopHelper.m_pRunLoop, gs_Timeout)
					;
				}
			;

			// Each request revoked the unredeemed ticket before it, so only the ticket that answered the last requests is valid.
			umint iTicket = 0;
			for (auto &Ticket : Tickets)
			{
				DMibTestPath("Replaced ticket {}"_f << iTicket++);
				DMibExpectExceptionType(fRedeem(Ticket), NException::CException);
			}

			{
				DMibTestPath("Burst ticket");
				DMibExpectNoException(fRedeem(BurstTicket));
			}
		};
	}

	DMibTestRegister(CDistributedAppInterfaceLaunch_Tests, Malterlib::Concurrency);
}
