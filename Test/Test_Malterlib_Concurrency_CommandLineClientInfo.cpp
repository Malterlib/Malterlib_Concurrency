// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <Mib/Concurrency/DistributedApp>
#include <Mib/Stream/Streams/Vector>
#include <Mib/Test/Exception>

namespace NMib::NConcurrency
{
	namespace
	{
		struct COptionalClientInfo
		{
			template <typename tf_CStream>
			void f_Stream(tf_CStream &_Stream);

			NStorage::TCOptional<CCommandLineClientInfo> m_ClientInfo;
		};

		template <typename tf_CStream>
		void COptionalClientInfo::f_Stream(tf_CStream &_Stream)
		{
			CCommandLineClientInfo::fs_StreamOptional(_Stream, m_ClientInfo);
		}
	}

	struct CCommandLineClientInfo_Tests : NTest::CTest
	{
		void f_DoTests();
	};

	void CCommandLineClientInfo_Tests::f_DoTests()
	{
		DMibTestSuite("UTCOffsetPresence")
		{
			DMibExpectFalse(CCommandLineClientInfo{}.m_UTCOffsetSeconds);
			DMibExpectFalse(CCommandLineClientInfo::fs_CollectLocal(false).m_UTCOffsetSeconds);
			DMibExpectTrue(CCommandLineClientInfo::fs_CollectLocal(true).m_UTCOffsetSeconds);

			auto fCheck = [](NStr::CStr const &_Case, NStorage::TCOptional<int32> const &_Offset)
				{
					DMibTestPath(_Case);

					for (uint32 Version : {uint32(ICCommandLine::EProtocolVersion_SupportClientInfo), uint32(ICCommandLine::EProtocolVersion_SupportOptionalUTCOffset)})
					{
						DMibTestPath(NStr::fg_Format("{}", Version));

						CCommandLineClientInfo Info;
						Info.m_UTCOffsetSeconds = _Offset;
						Info.m_bClipboardSupported = true;
						NStream::TCBinaryStreamMemory<> Stream;
						NStream::CScopeBinaryStreamVersion StreamVersion(Stream, Version);
						Stream << Info;
						Stream.f_SetPosition(0);

						CCommandLineClientInfo Result;
						Result.m_UTCOffsetSeconds = int32(123);
						Stream >> Result;

						bool bExpectedSet = bool(_Offset) || Version < ICCommandLine::EProtocolVersion_SupportOptionalUTCOffset;
						DMibExpect(bool(Result.m_UTCOffsetSeconds), ==, bExpectedSet);
						if (Result.m_UTCOffsetSeconds)
							DMibExpect(*Result.m_UTCOffsetSeconds, ==, _Offset.f_Get(int32(0)));
						DMibExpectTrue(Result.m_bClipboardSupported);
						DMibExpect(Stream.f_GetPosition(), ==, Stream.f_GetLength());
					}
				}
			;

			fCheck("Unset", {});
			fCheck("UTC", int32(0));
			fCheck("East", int32(19800));
			fCheck("West", int32(-18000));
		};

		DMibTestSuite("ClientPlatform")
		{
			DMibTestCategory("NoClientInfo")
			{
				CCommandLineControl Control;

				DMibExpect(Control.f_GetClientPlatform(), ==, fg_GetLocalClientPlatform());
			};

			DMibTestCategory("UnknownSeat")
			{
				CCommandLineControl Control;
				Control.m_ClientInfo = CCommandLineClientInfo{};
				Control.m_ClientInfo->m_PlatformFamily = DMibStringize(DPlatformFamily);

				DMibExpect(Control.f_GetClientPlatform(), ==, EClientPlatform::mc_Unknown);
			};

			DMibTestCategory("KnownSeat")
			{
				CCommandLineControl Control;
				Control.m_ClientInfo = CCommandLineClientInfo{};
				Control.m_ClientInfo->m_PlatformFamily = DMibStringize(DPlatformFamily);
				Control.m_ClientInfo->m_Platform = EClientPlatform::mc_Linux;

				DMibExpect(Control.f_GetClientPlatform(), ==, EClientPlatform::mc_Linux);
			};
		};

		DMibTestSuite("OptionalStream")
		{
			auto fRoundTrip = [](uint32 _Version, NStorage::TCOptional<CCommandLineClientInfo> &&_ClientInfo)
				{
					COptionalClientInfo Sent{fg_Move(_ClientInfo)};
					NStream::TCBinaryStreamMemory<> Stream;
					NStream::CScopeBinaryStreamVersion StreamVersion(Stream, _Version);

					Stream << Sent;
					Stream.f_SetPosition(0);

					COptionalClientInfo Received{CCommandLineClientInfo{}};
					Received.m_ClientInfo->m_PlatformFamily = "Stale";

					Stream >> Received;

					DMibExpect(Stream.f_GetPosition(), ==, Stream.f_GetLength());

					return fg_Move(Received.m_ClientInfo);
				}
			;

			constexpr uint32 c_ClientInfoVersion = ICCommandLine::EProtocolVersion_SupportClientInfo;

			DMibTestCategory("Unset")
			{
				auto Result = fRoundTrip(c_ClientInfoVersion, {});

				DMibExpectFalse(bool(Result));
			};

			DMibTestCategory("Set")
			{
				auto Result = fRoundTrip(c_ClientInfoVersion, CCommandLineClientInfo::fs_CollectLocal(false));

				DMibAssertTrue(bool(Result));
				DMibExpect(Result->m_PlatformFamily, ==, DMibStringize(DPlatformFamily));
			};

			DMibTestCategory("UnknownSeat")
			{
				CCommandLineClientInfo ClientInfo;
				ClientInfo.m_PlatformFamily = DMibStringize(DPlatformFamily);
				ClientInfo.m_Platform = EClientPlatform::mc_Unknown;

				CCommandLineControl Control;
				Control.m_ClientInfo = fRoundTrip(c_ClientInfoVersion, fg_Move(ClientInfo));

				DMibAssertTrue(bool(Control.m_ClientInfo));
				DMibExpect(Control.f_GetClientPlatform(), ==, EClientPlatform::mc_Unknown);
			};

			DMibTestCategory("OlderPeer")
			{
				auto Result = fRoundTrip(ICCommandLine::EProtocolVersion_SupportGlyphSize, CCommandLineClientInfo::fs_CollectLocal(false));

				DMibExpectFalse(bool(Result));
			};
		};
	}

	DMibTestRegister(CCommandLineClientInfo_Tests, Malterlib::Concurrency);
}
