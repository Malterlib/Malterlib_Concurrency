// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <Mib/Core/Core>
#include <Mib/Cryptography/RandomID>
#include <Mib/Concurrency/ActorSubscription>
#include <Mib/Encoding/EJson>

#include "Malterlib_Concurrency_DistributedAppInterfaceLaunch.h"

namespace NMib::NConcurrency
{
	// The launcher recognizes ticket requests on stderr by the token in MalterlibDistributedAppInterfaceServerRequestTicket.
	// When reusing an environment, pass its token as _RequestTicketMagic. Leave the argument empty to generate a random token.
	CDistributedAppInterfaceLaunchActor::CDistributedAppInterfaceLaunchActor
		(
			NWeb::NHTTP::CUrl const &_Address
			, TCActor<CDistributedActorTrustManager> const &_TrustManager
			, FOnUseTicket &&_fOnUseTicket
			, TCActorFunctor<TCFuture<void> (NStr::CStr _Error)> &&_fOnLaunchError
			, NStr::CStr const &_Description
			, NStr::CStr const &_LaunchID
			, bool _bDelegateTrust
			, NStr::CStr const &_RequestTicketMagic
		)
		: mp_Address(_Address)
		, mp_TrustManager(_TrustManager)
		, mp_fOnUseTicket(fg_Move(_fOnUseTicket))
		, mp_fOnLaunchError(fg_Move(_fOnLaunchError))
		, mp_RequestTicketMagic(_RequestTicketMagic.f_IsEmpty() ? NCryptography::fg_RandomID() : _RequestTicketMagic)
		, mp_Description(_Description)
		, mp_LaunchID(_LaunchID)
		, mp_bDelegateTrust(_bDelegateTrust)
	{
	}

	// Supply a callback that returns a ticket serialized with CTrustTicket::f_ToStringTicket. The child must use the new request token from the launch environment.
	CDistributedAppInterfaceLaunchActor::CDistributedAppInterfaceLaunchActor
		(
			NWeb::NHTTP::CUrl const &_Address
			, FRequestTicket &&_fRequestTicket
			, TCActorFunctor<TCFuture<void> (NStr::CStr _Error)> &&_fOnLaunchError
			, NStr::CStr const &_Description
			, NStr::CStr const &_LaunchID
		)
		: mp_Address(_Address)
		, mp_fOnLaunchError(fg_Move(_fOnLaunchError))
		, mp_fRequestTicket(fg_Move(_fRequestTicket))
		, mp_RequestTicketMagic(NCryptography::fg_RandomID())
		, mp_Description(_Description)
		, mp_LaunchID(_LaunchID)
	{
	}

	CDistributedAppInterfaceLaunchActor::~CDistributedAppInterfaceLaunchActor()
	{
	}

	bool CDistributedAppInterfaceLaunchActor::fp_WillFilterOutput()
	{
		return true;
	}

	void CDistributedAppInterfaceLaunchActor::fp_ModifyLaunch(CLaunch &o_Launch)
	{
		o_Launch.m_bWholeLineOutput = true;
		auto &LaunchParams = o_Launch.m_Params;
		if (LaunchParams.m_Environment.f_IsEmpty())
			LaunchParams.m_bMergeEnvironment = true;
		LaunchParams.m_Environment["MalterlibDistributedAppInterfaceServerAddress"] = mp_Address.f_Encode();
		LaunchParams.m_Environment["MalterlibDistributedAppInterfaceServerRequestTicket"] = mp_RequestTicketMagic;
		LaunchParams.m_Environment["MalterlibDistributedAppInterfaceServerLaunchID"] = mp_LaunchID;
		if (mp_bDelegateTrust)
			LaunchParams.m_Environment["MalterlibDistributedAppInterfaceServerOptions"] = "DelegateTrust";

		LaunchParams.m_Environment["MalterlibProtectedEnvironment"] =
			"MalterlibDistributedAppInterfaceServerAddress"
			";MalterlibDistributedAppInterfaceServerRequestTicket"
			";MalterlibDistributedAppInterfaceServerOptions"
			";MalterlibDistributedAppInterfaceServerLaunchID"
		;
	}

	void CDistributedAppInterfaceLaunchActor::fp_FilterOutput(NProcess::EProcessLaunchOutputType _OutputType, NStr::CStr &o_Output)
	{
		if (o_Output.f_IsEmpty())
			return;
		if (_OutputType == NProcess::EProcessLaunchOutputType_StdErr)
		{
			auto iRequestMagic = o_Output.f_Find(mp_RequestTicketMagic);
			while (iRequestMagic >= 0)
			{
				auto iOutputLen = o_Output.f_GetLen();
				ch8 const *pOutput = o_Output.f_GetStr();

				auto iEndLine = iRequestMagic + mp_RequestTicketMagic.f_GetLen();
				auto iStartCommand = iEndLine;

				while (iEndLine < iOutputLen && pOutput[iEndLine] != '\n')
					++iEndLine;

				if (pOutput[iStartCommand] == ':')
					++iStartCommand;

				NStr::CStr CommandData = o_Output.f_Extract(iStartCommand, iEndLine - iStartCommand);

				if (pOutput[iEndLine] == '\n')
					++iEndLine;

				o_Output = o_Output.f_Delete(iRequestMagic, iEndLine - iRequestMagic);

				if (CommandData.f_IsEmpty())
					fp_HandleTicketRequest();
				else
				{
					NStr::CStr Command = NStr::fg_GetStrSep(CommandData, ":");
					if (Command == "Error")
					{
						try
						{
							NEncoding::CEJsonSorted const Data = NEncoding::CEJsonSorted::fs_FromString(CommandData);
							if (mp_fOnLaunchError)
								mp_fOnLaunchError.f_CallDiscard(Data["Error"].f_String());
						}
						catch (NException::CException const &_Exception)
						{
							(void)_Exception;
							DMibLogWithCategory(Malterlib/Concurrency, Info, "For '{}', failed to parse error command: {}", mp_Description, _Exception);
						}
					}
					else
						DMibLogWithCategory(Malterlib/Concurrency, Info, "For '{}', unknown DistributedAppInterface command: {}", mp_Description, Command);
				}
				iRequestMagic = o_Output.f_Find(mp_RequestTicketMagic);
			}
		}
	}

	void CDistributedAppInterfaceLaunchActor::fp_HandleTicketRequest()
	{
		if (mp_fRequestTicket)
		{
			DMibLogWithCategory(Malterlib/Concurrency, Info, "Requesting ticket for '{}'", mp_Description);

			// The launcher forwards every request. The provider must limit outstanding tickets for each launch.
			mp_fRequestTicket() > [this](TCAsyncResult<NStr::CStr> &&_Ticket)
				{
					// The stdin protocol has no error reply. If no ticket arrives, the distributed app times out waiting for one.
					if (!_Ticket)
					{
						DMibLogWithCategory(Malterlib/Concurrency, Error, "Failed to request ticket for '{}': {}", mp_Description, _Ticket.f_GetExceptionStr());
						return;
					}

					DMibLogWithCategory(Malterlib/Concurrency, Info, "Sending ticket to '{}'", mp_Description);
					CProcessLaunchActor::f_SendStdIn(mp_RequestTicketMagic + ":" + *_Ticket + "\n") > [this](TCAsyncResult<void> &&_Result)
						{
							(void)this;
							if (!_Result)
								DMibLogWithCategory(Malterlib/Concurrency, Error, "Failed to send ticket to '{}'", mp_Description);
						}
					;
				}
			;
			return;
		}

		// A child can keep requesting tickets without redeeming them or reading stdin. Share one reply across requests during generation
		// and remember at most one more request during a write.
		// Dropping the previous subscription queues revocation on the trust manager before the launcher requests a replacement.
		switch (mp_TicketReply)
		{
		case ETicketReply::mc_None: break;
		case ETicketReply::mc_Generating:
		case ETicketReply::mc_SendingRequested:
			return;
		case ETicketReply::mc_Sending:
			mp_TicketReply = ETicketReply::mc_SendingRequested;
			return;
		}

		mp_HandleRequests.f_Clear();
		mp_TicketReply = ETicketReply::mc_Generating;

		DMibLogWithCategory(Malterlib/Concurrency, Info, "Generating ticket for '{}'", mp_Description);

		NStr::CStr HandleRequestID = NCryptography::fg_RandomID(mp_HandleRequests);

		mp_TrustManager
			(
				&CDistributedActorTrustManager::f_GenerateConnectionTicket
				, mp_Address
				, g_ActorFunctor
				(
					g_ActorSubscription / [this, HandleRequestID]() -> TCFuture<void>
					{
						auto pHandleRequest = mp_HandleRequests.f_FindEqual(HandleRequestID);
						if (!pHandleRequest)
							co_return {};

						if (pHandleRequest->m_NotificationsSubscription)
							co_await pHandleRequest->m_NotificationsSubscription->f_Destroy();

						mp_HandleRequests.f_Remove(HandleRequestID);

						co_return {};
					}
				)
				/ [this, HandleRequestID](NStr::CStr _HostID, CCallingHostInfo _HostInfo, NContainer::CByteVector _CertificateRequest) -> TCFuture<void>
				{
					co_await mp_fOnUseTicket(_HostID, _HostInfo, _CertificateRequest);

					mp_HandleRequests.f_Remove(HandleRequestID);

					co_return {};
				}
				, nullptr
			)
			> [this, HandleRequestID](TCAsyncResult<CDistributedActorTrustManager::CTrustGenerateConnectionTicketResult> &&_Ticket)
			{
				if (!_Ticket)
				{
					mp_TicketReply = ETicketReply::mc_None;
					DMibLogWithCategory(Malterlib/Concurrency, Error, "Failed to generate ticket for '{}': {}", mp_Description, _Ticket.f_GetExceptionStr());
					return;
				}

				mp_TicketReply = ETicketReply::mc_Sending;
				auto &Request = mp_HandleRequests[HandleRequestID];
				Request.m_NotificationsSubscription = fg_Move(_Ticket->m_NotificationsSubscription);
				DMibLogWithCategory(Malterlib/Concurrency, Info, "Sending ticket to '{}'", mp_Description);
				CProcessLaunchActor::f_SendStdIn(mp_RequestTicketMagic + ":" + _Ticket->m_Ticket.f_ToStringTicket() + "\n") > [this](TCAsyncResult<void> &&_Result)
					{
						bool bRequested = mp_TicketReply == ETicketReply::mc_SendingRequested;
						mp_TicketReply = ETicketReply::mc_None;

						if (!_Result)
						{
							DMibLogWithCategory(Malterlib/Concurrency, Error, "Failed to send ticket to '{}'", mp_Description);
							return;
						}

						if (bRequested)
							fp_HandleTicketRequest();
					}
				;
			}
		;
	}
}
