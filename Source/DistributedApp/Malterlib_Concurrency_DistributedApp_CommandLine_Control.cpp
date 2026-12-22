// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <Mib/Core/Core>
#include <Mib/CommandLine/TableRenderer>

#include "Malterlib_Concurrency_DistributedApp.h"

namespace NMib::NConcurrency
{
	using namespace NStr;
	using namespace NContainer;
	using namespace NCommandLine;
	using namespace NProcess;

	namespace
	{
		// In an SSH session the client runs on the remote host, not at the user's seat: neither its clipboard nor its platform's
		// keyboard conventions are the seat's. This relies on the SSH_CONNECTION or SSH_TTY that the session's processes inherit,
		// or on the terminal's login record; a tmux or screen pane keeps the environment of when it was created.
		bool fg_IsSSHSession()
		{
			CSystem &System = *fg_GetSys();

			if (!System.f_GetEnvironmentVariable("SSH_CONNECTION").f_IsEmpty() || !System.f_GetEnvironmentVariable("SSH_TTY").f_IsEmpty())
				return true;

			return NSys::fg_ConsoleTerminalLoginIsRemote();
		}
	}

	ICCommandLine::ICCommandLine()
	{
		DMibPublishActorFunction(ICCommandLine::f_RunCommandLine);
	}

	ICCommandLineControl::ICCommandLineControl()
	{
		DMibPublishActorFunction(ICCommandLineControl::f_RegisterForStdIn);
		DMibPublishActorFunction(ICCommandLineControl::f_RegisterForStdInBinary);
		DMibPublishActorFunction(ICCommandLineControl::f_RegisterForCancellation);
		DMibPublishActorFunction(ICCommandLineControl::f_RegisterForScreenChange);
		DMibPublishActorFunction(ICCommandLineControl::f_ReadBinary);
		DMibPublishActorFunction(ICCommandLineControl::f_ReadLine);
		DMibPublishActorFunction(ICCommandLineControl::f_ReadPrompt);
		DMibPublishActorFunction(ICCommandLineControl::f_AbortReads);
		DMibPublishActorFunction(ICCommandLineControl::f_Clipboard_SetText);
		DMibPublishActorFunction(ICCommandLineControl::f_Clipboard_GetText);
		DMibPublishActorFunction(ICCommandLineControl::f_StdOut);
		DMibPublishActorFunction(ICCommandLineControl::f_StdOutBinary);
		DMibPublishActorFunction(ICCommandLineControl::f_StdErr);
		DMibPublishActorFunction(ICCommandLineControl::f_StdErrBinary);
		DMibPublishActorFunction(ICCommandLineControl::f_U2F_Register);
		DMibPublishActorFunction(ICCommandLineControl::f_U2F_Authenticate);
		DMibPublishActorFunction(ICCommandLineControl::f_Request);
	}

	ICCommandLineControl::~ICCommandLineControl() = default;

	TCFuture<void> CCommandLineControl::f_StdOut(CStrIO const &_Output) const
	{
		if (!m_ControlActor)
			return g_Void;

		umint OutputLen = _Output.f_GetLen();
		if (OutputLen <= CActorDistributionManager::mc_HalfMaxMessageSize)
			return m_ControlActor.f_CallActor(&ICCommandLineControl::f_StdOut)(_Output);

		TCFutureVector<void> Results;
		NMisc::fg_ChunkRange
			(
				umint(0)
				, OutputLen
				, CActorDistributionManager::mc_HalfMaxMessageSize
				, [&](umint _Start, umint _Len)
				{
					m_ControlActor.f_CallActor(&ICCommandLineControl::f_StdOut)(_Output.f_Extract(_Start, _Len)) > Results;
				}
			)
		;

		TCPromiseFuturePair<void> Promise;
		fg_AllDoneWrapped(Results).f_OnResultSet(fg_Move(Promise.m_Promise).f_ReceiveAnyUnwrap());
		return fg_Move(Promise.m_Future);
	}

	// Sent in chunks that fit in a message. A peer from before f_StdErrBinary gets stderr as text
	TCFuture<void> CCommandLineControl::fsp_SendBinary(CCommandLineControl const &_This, uint8 const *_pData, umint _DataLen, bool _bStdErr)
	{
		if (!_This.m_ControlActor)
			return g_Void;

		bool bStdErrAsText = _bStdErr && _This.m_ControlActor->f_InterfaceVersion() < ICCommandLineControl::EProtocolVersion_SupportStdErrBinary;

		auto fSend = [&](umint _Start, umint _Len) -> TCFuture<void>
			{
				if (bStdErrAsText)
				{
					CStrIO ToSend;
					ToSend.f_AddStr((ch8 const *)(_pData + _Start), _Len);
					return _This.m_ControlActor.f_CallActor(&ICCommandLineControl::f_StdErr)(fg_Move(ToSend));
				}

				CIOByteVector ToSend;
				ToSend.f_Insert(_pData + _Start, _Len);
				if (_bStdErr)
					return _This.m_ControlActor.f_CallActor(&ICCommandLineControl::f_StdErrBinary)(fg_Move(ToSend));
				else
					return _This.m_ControlActor.f_CallActor(&ICCommandLineControl::f_StdOutBinary)(fg_Move(ToSend));
			}
		;

		if (_DataLen <= CActorDistributionManager::mc_HalfMaxMessageSize)
			return fSend(0, _DataLen);

		TCFutureVector<void> Results;
		NMisc::fg_ChunkRange
			(
				umint(0)
				, _DataLen
				, CActorDistributionManager::mc_HalfMaxMessageSize
				, [&](umint _Start, umint _Len)
				{
					fSend(_Start, _Len) > Results;
				}
			)
		;

		TCPromiseFuturePair<void> Promise;
		fg_AllDoneWrapped(Results).f_OnResultSet(fg_Move(Promise.m_Promise).f_ReceiveAnyUnwrap());

		return fg_Move(Promise.m_Future);
	}

	TCFuture<void> CCommandLineControl::f_StdOutBinary(CSecureByteVector const &_Output) const
	{
		return fsp_SendBinary(*this, _Output.f_GetArray(), _Output.f_GetLen(), false);
	}

	TCFuture<void> CCommandLineControl::f_StdOutBinary(CByteVector const &_Output) const
	{
		return fsp_SendBinary(*this, _Output.f_GetArray(), _Output.f_GetLen(), false);
	}

	TCFuture<void> CCommandLineControl::f_StdErrBinary(CSecureByteVector const &_Output) const
	{
		return fsp_SendBinary(*this, _Output.f_GetArray(), _Output.f_GetLen(), true);
	}

	TCFuture<void> CCommandLineControl::f_StdErrBinary(CByteVector const &_Output) const
	{
		return fsp_SendBinary(*this, _Output.f_GetArray(), _Output.f_GetLen(), true);
	}

	TCFuture<void> CCommandLineControl::f_StdErr(CStrIO const &_Output) const
	{
		if (!m_ControlActor)
			return g_Void;

		umint OutputLen = _Output.f_GetLen();
		if (OutputLen <= CActorDistributionManager::mc_HalfMaxMessageSize)
			return m_ControlActor.f_CallActor(&ICCommandLineControl::f_StdErr)(_Output);

		TCFutureVector<void> Results;
		NMisc::fg_ChunkRange
			(
				umint(0)
				, OutputLen
				, CActorDistributionManager::mc_HalfMaxMessageSize
				, [&](umint _Start, umint _Len)
				{
					m_ControlActor.f_CallActor(&ICCommandLineControl::f_StdErr)(_Output.f_Extract(_Start, _Len)) > Results;
				}
			)
		;

		TCPromiseFuturePair<void> Promise;
		fg_AllDoneWrapped(Results).f_OnResultSet(fg_Move(Promise.m_Promise).f_ReceiveAnyUnwrap());
		return fg_Move(Promise.m_Future);
	}

	CTableRenderHelper CCommandLineControl::f_TableRenderer() const
	{
		return CTableRenderHelper
			(
				[this](CStr const &_Output)
				{
					*this += _Output;
				}
				, CTableRenderHelper::EOption_Rounded
				, m_AnsiFlags
				, m_CommandLineWidth
			)
		;
	}

	CAnsiEncoding CCommandLineControl::f_AnsiEncoding() const
	{
		return CAnsiEncoding(m_AnsiFlags);
	}

	auto CCommandLineControl::f_RegisterForStdInBinary(ICCommandLineControl::FOnBinaryInput &&_fOnBinaryInput, EStdInReaderFlag _Flags) const -> TCFuture<TCActorSubscriptionWithID<>>
	{
		if (!m_ControlActor)
			return DMibErrorInstance("No control actor");
		return m_ControlActor.f_CallActor(&ICCommandLineControl::f_RegisterForStdInBinary)(fg_Move(_fOnBinaryInput), _Flags);
	}

	auto CCommandLineControl::f_RegisterForCancellation(ICCommandLineControl::FOnCancel &&_fOnCancel) const -> TCFuture<TCActorSubscriptionWithID<>>
	{
		if (!m_ControlActor)
			return DMibErrorInstance("No control actor");
		return m_ControlActor.f_CallActor(&ICCommandLineControl::f_RegisterForCancellation)(fg_Move(_fOnCancel));
	}

	bool CCommandLineControl::f_SupportsScreenChange() const
	{
		if (!m_ControlActor)
			return false;

		return m_ControlActor->f_InterfaceVersion() >= ICCommandLineControl::EProtocolVersion_SupportScreenChange;
	}

	// Local sessions share the time subsystem; only remote sessions need a captured clock offset. Call this on the main thread
	// with SIGALRM not blocked: on Linux it reads the terminal's login record, see NSys::fg_ConsoleTerminalLoginIsRemote.
	CCommandLineClientInfo CCommandLineClientInfo::fs_CollectLocal(bool _bRemoteApp)
	{
		CSystem &System = *fg_GetSys();

		bool bSSHSession = fg_IsSSHSession();

		CCommandLineClientInfo Info;
		Info.m_Platform = bSSHSession ? EClientPlatform::mc_Unknown : fg_GetLocalClientPlatform();
		Info.m_PlatformFamily = DMibStringize(DPlatformFamily);
		Info.m_Terminal = System.f_GetEnvironmentVariable("TERM");
		Info.m_TerminalProgram = System.f_GetEnvironmentVariable("TERM_PROGRAM");
		Info.m_TerminalProgramVersion = System.f_GetEnvironmentVariable("TERM_PROGRAM_VERSION");
		Info.m_ColorTerm = System.f_GetEnvironmentVariable("COLORTERM");
		Info.m_Locale = System.f_GetEnvironmentVariable("LC_ALL");

		if (Info.m_Locale.f_IsEmpty())
			Info.m_Locale = System.f_GetEnvironmentVariable("LANG");

		if (_bRemoteApp)
		{
			NTime::CTimeSpan UTCOffset;

			NTime::CSystem_Time::fs_TimeGetUTCOffset(&UTCOffset);
			Info.m_UTCOffsetSeconds = int32(UTCOffset.f_GetSeconds());
		}

		Info.m_bClipboardSupported = !bSSHSession && NSys::fg_Clipboard_Supported();

		return Info;
	}

	// The platform at the user's seat; unknown in an SSH session. Falls back to the local platform for peers that do not
	// report client info.
	EClientPlatform CCommandLineControl::f_GetClientPlatform() const
	{
		if (!m_ClientInfo)
			return fg_GetLocalClientPlatform();

		return m_ClientInfo->m_Platform;
	}

	bool CCommandLineControl::f_SupportsClipboard() const
	{
		if (!m_ControlActor)
			return false;

		if (m_ControlActor->f_InterfaceVersion() < ICCommandLineControl::EProtocolVersion_SupportClipboard)
			return false;

		return m_ClientInfo && m_ClientInfo->m_bClipboardSupported;
	}

	TCFuture<void> CCommandLineControl::f_Clipboard_SetText(CStrIO const &_Text) const
	{
		if (!f_SupportsClipboard())
			return DMibErrorInstance("Command line peer does not support clipboard access");
		return m_ControlActor.f_CallActor(&ICCommandLineControl::f_Clipboard_SetText)(_Text);
	}

	// This checks the negotiated protocol. A command without a request handler still returns an error from f_Request.
	bool CCommandLineControl::f_SupportsRequest() const
	{
		if (!m_ControlActor)
			return false;

		return m_ControlActor->f_InterfaceVersion() >= ICCommandLineControl::EProtocolVersion_SupportRequest;
	}

	TCFuture<NEncoding::CEJsonSorted> CCommandLineControl::f_Request(NEncoding::CEJsonSorted &&_Request) const
	{
		if (!f_SupportsRequest())
			return DMibErrorInstance("Command line peer does not support requests");
		return m_ControlActor.f_CallActor(&ICCommandLineControl::f_Request)(fg_Move(_Request));
	}

	TCFuture<CStrIO> CCommandLineControl::f_Clipboard_GetText() const
	{
		if (!f_SupportsClipboard())
			return DMibErrorInstance("Command line peer does not support clipboard access");
		return m_ControlActor.f_CallActor(&ICCommandLineControl::f_Clipboard_GetText)();
	}

	// Local sessions require a live stdin registration before subscribing; releasing all readers pauses resize delivery.
	auto CCommandLineControl::f_RegisterForScreenChange(ICCommandLineControl::FOnScreenChange &&_fOnScreenChange) const -> TCFuture<TCActorSubscriptionWithID<>>
	{
		TCPromise<TCActorSubscriptionWithID<>> Promise;
		if (!m_ControlActor)
			return Promise <<= DMibErrorInstance("No control actor");
		if (!f_SupportsScreenChange())
			return Promise <<= DMibErrorInstance("Command line peer does not support screen change notifications");
		return Promise <<= m_ControlActor.f_CallActor(&ICCommandLineControl::f_RegisterForScreenChange)(fg_Move(_fOnScreenChange));
	}

	auto CCommandLineControl::f_RegisterForStdIn(ICCommandLineControl::FOnInput &&_fOnInput, EStdInReaderFlag _Flags) const -> TCFuture<TCActorSubscriptionWithID<>>
	{
		if (!m_ControlActor)
			return DMibErrorInstance("No control actor");
		return m_ControlActor.f_CallActor(&ICCommandLineControl::f_RegisterForStdIn)(fg_Move(_fOnInput), _Flags);
	}

	TCFuture<CIOByteVector> CCommandLineControl::f_ReadBinary() const
	{
		if (!m_ControlActor)
			return DMibErrorInstance("No control actor");
		return m_ControlActor.f_CallActor(&ICCommandLineControl::f_ReadBinary)();
	}

	TCFuture<CStrIO> CCommandLineControl::f_ReadLine() const
	{
		if (!m_ControlActor)
			return DMibErrorInstance("No control actor");
		return m_ControlActor.f_CallActor(&ICCommandLineControl::f_ReadLine)();
	}

	TCFuture<CStrIO> CCommandLineControl::f_ReadPrompt(CStdInReaderPromptParams const &_Params) const
	{
		if (!m_ControlActor)
			return DMibErrorInstance("No control actor");
		return m_ControlActor.f_CallActor(&ICCommandLineControl::f_ReadPrompt)(_Params);
	}

	NConcurrency::TCFuture<ICCommandLineControl::CU2FRegister::CResult> CCommandLineControl::f_U2F_Register(ICCommandLineControl::CU2FRegister &&_Register)
	{
		if (!m_ControlActor)
			return DMibErrorInstance("No control actor");
		return m_ControlActor.f_CallActor(&ICCommandLineControl::f_U2F_Register)(fg_Move(_Register));
	}

	NConcurrency::TCFuture<ICCommandLineControl::CU2FAuthenticate::CResult> CCommandLineControl::f_U2F_Authenticate(ICCommandLineControl::CU2FAuthenticate &&_Authenticate)
	{
		if (!m_ControlActor)
			return DMibErrorInstance("No control actor");
		return m_ControlActor.f_CallActor(&ICCommandLineControl::f_U2F_Authenticate)(fg_Move(_Authenticate));
	}

	TCFuture<void> CCommandLineControl::f_AbortReads() const
	{
		if (!m_ControlActor)
			return DMibErrorInstance("No control actor");
		return m_ControlActor.f_CallActor(&ICCommandLineControl::f_AbortReads)();
	}

	uint32 CCommandLineControl::f_AddAsyncResult(CAsyncResult const &_Result) const
	{
		if (!_Result)
		{
			(void)f_StdErr(fg_Format<CStrIO>("{}\n", _Result.f_GetExceptionStr()));
			return 1;
		}
		return 0;
	}

	void CCommandLineControl::operator += (ch8 const *_pStdOut) const
	{
		f_StdOut(_pStdOut).f_DiscardResult();
	}

	void CCommandLineControl::operator %= (ch8 const *_pStdErr) const
	{
		f_StdErr(_pStdErr).f_DiscardResult();
	}

	void CCommandLineControl::operator += (CStr const &_StdOut) const
	{
		f_StdOut(_StdOut).f_DiscardResult();
	}

	void CCommandLineControl::operator %= (CStr const &_StdErr) const
	{
		f_StdErr(_StdErr).f_DiscardResult();
	}

	void CCommandLineControl::operator += (CStrSecure const &_StdOut) const
	{
		f_StdOut(_StdOut).f_DiscardResult();
	}

	void CCommandLineControl::operator %= (CStrSecure const &_StdErr) const
	{
		f_StdErr(_StdErr).f_DiscardResult();
	}

	void CCommandLineControl::operator += (CStr::CFormat const &_StdOut) const
	{
		f_StdOut(CStr(_StdOut)).f_DiscardResult();
	}

	void CCommandLineControl::operator %= (CStr::CFormat const &_StdErr) const
	{
		f_StdErr(CStr(_StdErr)).f_DiscardResult();
	}

	void CCommandLineControl::operator += (CStrSecure::CFormat const &_StdOut) const
	{
		f_StdOut(CStrSecure(_StdOut)).f_DiscardResult();
	}

	void CCommandLineControl::operator %= (CStrSecure::CFormat const &_StdErr) const
	{
		f_StdErr(CStrSecure(_StdErr)).f_DiscardResult();
	}

	void CCommandLineControl::operator += (CByteVector const &_StdOut) const
	{
		f_StdOutBinary(_StdOut).f_DiscardResult();
	}

	void CCommandLineControl::operator += (CSecureByteVector const &_StdOut) const
	{
		f_StdOutBinary(_StdOut).f_DiscardResult();
	}

	void CCommandLineControl::operator %= (CByteVector const &_StdErr) const
	{
		f_StdErrBinary(_StdErr).f_DiscardResult();
	}

	void CCommandLineControl::operator %= (CSecureByteVector const &_StdErr) const
	{
		f_StdErrBinary(_StdErr).f_DiscardResult();
	}
}
