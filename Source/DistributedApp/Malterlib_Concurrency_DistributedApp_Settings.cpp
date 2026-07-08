// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "Malterlib_Concurrency_DistributedApp.h"

#include <Mib/Cryptography/UUID>
#include <Mib/Cryptography/Hashes/SHA>
#include <Mib/Process/Platform>
#include <Mib/Concurrency/LocalHostIdentity>

namespace NMib::NConcurrency
{
	using namespace NEncoding;
	using namespace NFile;
	using namespace NStr;
	using namespace NContainer;
	using namespace NStorage;
	using namespace NNetwork;
	using namespace NCryptography;

	namespace
	{
		struct CDefaultSettingsDefault
		{
			CDistributedAppActor_SettingsProperties m_Properties{CDistributedAppActor_SettingsProperties::CDefaultInit{}};
		};
	}

	constinit NStorage::TCAggregate<CDefaultSettingsDefault> g_DefaultSettingsDefault = {DAggregateInit};

	CDistributedAppActor_SettingsProperties &CDistributedAppActor_Settings::fs_GetGlobalDefaultSettings()
	{
		return g_DefaultSettingsDefault->m_Properties;
	}

	CDistributedAppActor_SettingsProperties::CDistributedAppActor_SettingsProperties(CDefaultInit _Dummy)
	{
	}

	CDistributedAppActor_SettingsProperties::CDistributedAppActor_SettingsProperties()
	{
		*this = g_DefaultSettingsDefault->m_Properties;
	}

	namespace
	{
		CUniversallyUniqueIdentifier g_HostnameRootUUID("8ED61926-AC8A-4793-92C5-DE05547999E7", EUniversallyUniqueIdentifierFormat_Bare);
		constexpr ch8 const *gc_pLocalSocketHostnamePrefix = "UNIX(666):";
	}

	auto CDistributedAppActor_InterfaceSettings::fs_ParseEnvironmentOptions(CStr const &_Options) -> EOption
	{
		EOption OptionFlags = EOption_None;

		CStr Options = _Options;
		while (!Options.f_IsEmpty())
		{
			CStr Option = fg_GetStrSep(Options, ";");
			if (Option == "DelegateTrust")
				OptionFlags |= EOption_DelegateTrustToAppInterface;
		}

		return OptionFlags;
	}

	CDistributedAppActor_Settings::CDistributedAppActor_Settings()
		: CDistributedAppActor_SettingsProperties(fg_DistributedAppThreadLocal().m_DefaultSettings)
	{
	}

	CDistributedAppActor_Settings::CDistributedAppActor_Settings(NStr::CStr const &_AppName)
		: CDistributedAppActor_SettingsProperties(fg_DistributedAppThreadLocal().m_DefaultSettings)
	{
		if (fg_DistributedAppThreadLocal().m_bRemoteCommandLine)
			m_AppName = "{}.Remote"_f << _AppName;
		else
			m_AppName = _AppName;

		if (m_AuditCategory.f_IsEmpty())
			m_AuditCategory = _AppName;
#ifndef DPlatformFamily_Windows
		// Validate the longest variant, including .wsa, so the fallback name always fits.
		DMibRequire
			(
				fp_GetLocalSocketPath
				(
					fg_Format("/tmp/{}", g_HostnameRootUUID.f_GetAsString(EUniversallyUniqueIdentifierFormat_AlphaNum))
					, ELocalSocketFlag::mc_EnclaveSpecific | ELocalSocketFlag::mc_AuthenticatedUnix
					, m_Enclave
				)
				.f_GetLen()
				<= aint(NSys::NNetwork::fg_GetMaxUnixSocketNameLength())
			)
		;
#else
		if (!CFile::fs_GetDrive(m_RootDirectory).f_IsEmpty())
			m_RootDirectory = m_RootDirectory.f_Replace(CFile::fs_GetDrive(m_RootDirectory), CFile::fs_GetDrive(m_RootDirectory).f_LowerCase());
#endif
	}

	NStr::CStr CDistributedAppActor_Settings::fp_GetLocalSocketPath(CStr const &_Prefix, ELocalSocketFlag _Flags, CStr const &_Enclave) const
	{
		// App names containing .wsa can collide across transports; compare without case for case-insensitive filesystems.
		DMibRequire(m_Enclave.f_IsEmpty() || CActorDistributionManager::fs_IsValidEnclave(m_Enclave));
		DMibRequire(!m_AppName.f_LowerCase().f_EndsWith(".wsa") && m_AppName.f_LowerCase().f_Find(".wsa.") < 0);

		CStr TransportSuffix = fg_IsSet(_Flags, ELocalSocketFlag::mc_AuthenticatedUnix) ? gc_Str<".wsa">.m_Str : CStr();
		if (!m_Enclave.f_IsEmpty() && fg_IsSet(_Flags, ELocalSocketFlag::mc_EnclaveSpecific))
			return fg_Format("{}/{}{}.{}.socket", _Prefix, m_AppName, TransportSuffix, _Enclave);
		else
			return fg_Format("{}/{}{}.socket", _Prefix, m_AppName, TransportSuffix);
	}

	// Hash the expanded path so identical relative paths to distinct roots get separate socket directories.
	NStr::CStr CDistributedAppActor_Settings::fp_GetExpandedRootDirectoryHash() const
	{
		return fg_GetHashedUuidString(CFile::fs_GetExpandedPath(m_RootDirectory), g_HostnameRootUUID, EUniversallyUniqueIdentifierFormat_AlphaNum);
	}

	// Returns this root's directory under MalterlibDistributedAppLocalSocketPrefix, or an empty path when the variable is unset or empty.
	// The app saves the base socket address. The client builds its hostname map from its own environment to reach the enclave socket.
	// The map must translate the saved base hostname to the app's resolved enclave hostname, so every process using the root, the app and
	// its command line clients alike, must run with the same MalterlibDistributedAppLocalSocketPrefix.
	NStr::CStr CDistributedAppActor_Settings::f_GetLocalSocketPrefixDirectory() const
	{
		CStr SocketPrefix = fg_GetSys()->f_GetEnvironmentVariable("MalterlibDistributedAppLocalSocketPrefix");
		if (SocketPrefix.f_IsEmpty())
			return {};

		return CFile::fs_GetExpandedPath(SocketPrefix / fp_GetExpandedRootDirectoryHash());
	}

	// Matches the base socket filename for _Flags without an enclave suffix. The directory must match the root by expanded path or filesystem identity,
	// or its name must match a known root hash, as with prefixed or fallback directories. Comparing directory identities can block.
	bool CDistributedAppActor_Settings::f_IsLocalSocketFileNameOfRoot(NStr::CStr const &_FileName, ELocalSocketFlag _Flags) const
	{
		if (CFile::fs_GetFile(_FileName) != CFile::fs_GetFile(fp_GetLocalSocketPath({}, _Flags & ~ELocalSocketFlag::mc_EnclaveSpecific, {})))
			return false;

		CStr RootDirectory = m_RootDirectory;
#ifdef DPlatformFamily_Windows
		RootDirectory = CFile::fs_GetExpandedPath(RootDirectory);
#endif
		// Expanding paths matches relative and absolute spellings of the same root. Directory identity also handles aliases through symbolic links, such as /tmp on macOS.
		CStr Directory = CFile::fs_GetPath(_FileName);
		if (CFile::fs_GetExpandedPath(Directory) == CFile::fs_GetExpandedPath(RootDirectory))
			return true;

		// Windows recognizes only the expanded root hash. Other platforms also recognize the configured root hash. A hash of another spelling is
		// indistinguishable from another root's hash, so startup uses the listen URL recorded in app state to identify these candidates.
		CStr DirectoryName = CFile::fs_GetFile(Directory);
		if (DirectoryName == fg_GetHashedUuidString(RootDirectory, g_HostnameRootUUID, EUniversallyUniqueIdentifierFormat_AlphaNum) || DirectoryName == fp_GetExpandedRootDirectoryHash())
			return true;

		// This root's hashed socket directories match above without a probe. A directory that temporary directory cleanup removes between the
		// existence check and the probe fails only this start, since the next start finds it gone.
		return CFile::fs_FileExists(Directory, EFileAttrib_Directory)
			&& CFile::fs_FileExists(RootDirectory, EFileAttrib_Directory)
			&& CFile::fs_GetUniqueIdentifier(Directory) == CFile::fs_GetUniqueIdentifier(RootDirectory)
		;
	}

	// Matches a UNIX(666): host whose socket path passes f_IsLocalSocketFileNameOfRoot for _Flags. Command line setup generates base listen hosts
	// with this mode. Hosts with other modes belong to explicitly configured listens.
	bool CDistributedAppActor_Settings::f_IsLocalSocketHostnameOfRoot(NStr::CStr const &_Hostname, ELocalSocketFlag _Flags) const
	{
		if (!fs_IsLocalSocketHostname(_Hostname))
			return false;

		return f_IsLocalSocketFileNameOfRoot(_Hostname.f_Extract(fg_StrLen(gc_pLocalSocketHostnamePrefix)), _Flags);
	}

	// Checks the literal UNIX(666): hostname prefix without accessing the filesystem. A match says nothing about which root owns the socket path.
	bool CDistributedAppActor_Settings::fs_IsLocalSocketHostname(NStr::CStr const &_Hostname)
	{
		return _Hostname.f_StartsWith(gc_pLocalSocketHostnamePrefix);
	}

	NWeb::NHTTP::CUrl CDistributedAppActor_Settings::fs_GetLocalSocketURL(NStr::CStr const &_Hostname, ELocalSocketFlag _Flags)
	{
		// The root or prefix can contain characters that the URL parser treats as delimiters or escapes.
		CStr EncodedHostname = NWeb::NHTTP::CUrl::fs_PercentEncode(_Hostname, "[]%@");
		return NWeb::NHTTP::CUrl{fg_Format("{}://[{}]/", fg_IsSet(_Flags, ELocalSocketFlag::mc_AuthenticatedUnix) ? "wsa" : "wss", EncodedHostname)};
	}

	// For a host belonging to this root for _Flags, compare the full URL against the one generated for that host, which may be at an earlier socket path.
	// An explicitly configured listen with the same URL also matches, so startup removes it from an earlier socket path: explicit listens must not
	// use the command line socket URLs of the root.
	bool CDistributedAppActor_Settings::f_IsLocalSocketListenOfRoot(NWeb::NHTTP::CUrl const &_URL, ELocalSocketFlag _Flags) const
	{
		if (!f_IsLocalSocketHostnameOfRoot(_URL.f_GetHost(), _Flags))
			return false;

		return _URL == fs_GetLocalSocketURL(_URL.f_GetHost(), _Flags);
	}

	// Prepare the socket directory before listening. This can block and throws for links and non-directories at the target and at ancestors it creates.
	// On POSIX, it also throws if another user owns a directory, since the owner could replace socket entries. Existing ancestors are unchecked.
	// Untrusted users must be unable to replace the socket directory or any existing ancestor.
	void CDistributedAppActor_Settings::fs_PrepareLocalSocketDirectory(NStr::CStr const &_Directory)
	{
		if (_Directory.f_IsEmpty())
			return;

		auto fExists = [](CStr const &_Path)
			{
				return CFile::fs_FileExists(_Path, EFileAttrib_Directory | EFileAttrib_File | EFileAttrib_Link);
			}
		;

		// On POSIX, restrict each new ancestor before checking its children.
		TCVector<CStr> CreatedDirectories;
		for (CStr Directory = _Directory; !Directory.f_IsEmpty() && !fExists(Directory); Directory = CFile::fs_GetPath(Directory))
			CreatedDirectories.f_InsertFirst(Directory);

		// Other users get only search permission in the mode bits, so they can reach a known socket path but can't list the directory or add entries,
		// subject to inherited ACLs. Ancestors get this mode when created, since a later start that finds them existing doesn't revisit them.
		// A start stopped between creating an ancestor and setting its mode leaves the umask's mode, which on a standard umask lets others search it.
		// Windows ignores the mode.
		constexpr EFileAttrib c_DirectoryMode
			= NFile::EFileAttrib_UnixAttributesValid
			| NFile::EFileAttrib_UserExecute
			| NFile::EFileAttrib_UserRead
			| NFile::EFileAttrib_UserWrite
			| NFile::EFileAttrib_GroupExecute
			| NFile::EFileAttrib_EveryoneExecute
		;
		if (!CreatedDirectories.f_IsEmpty())
			CFile::fs_CreateDirectory(_Directory, c_DirectoryMode, c_DirectoryMode);
		else
			CreatedDirectories.f_Insert(_Directory);

#ifndef DPlatformFamily_Windows
		CStr User = NSys::fg_UserManagement_GetProcessEffectiveUserName();
#endif
		for (auto &Directory : CreatedDirectories)
		{
			EFileAttrib DirectoryAttributes = CFile::fs_GetAttributesOnLink(Directory);
			if ((DirectoryAttributes & EFileAttrib_Link) || !(DirectoryAttributes & EFileAttrib_Directory))
				DMibError("Local socket directory '{}' is not a directory"_f << Directory);

#ifndef DPlatformFamily_Windows
			// The file API reports owners by account name, which is unique to one user ID and resolves on a standard host.
			CStr Owner = CFile::fs_GetOwnerOnLink(Directory);
			if (Owner != User)
				DMibError("Local socket directory '{}' is owned by '{}' instead of '{}'"_f << Directory << Owner << User);

			// Setting the mode also clears an existing group write mode of the leaf.
			CFile::fs_SetAttributes(Directory, c_DirectoryMode);
#endif
		}
	}

	// Clients can resolve the socket path without creating or changing the server's directory.
	NStr::CStr CDistributedAppActor_Settings::f_GetLocalSocketFileName(ELocalSocketFlag _Flags, NStr::CStr const &_Enclave) const
	{
		// Fallback directory selection belongs to this instance's m_Enclave; another instance needs its own settings.
		umint MaxLength = NSys::NNetwork::fg_GetMaxUnixSocketNameLength();
		CStr RootDirectory = m_RootDirectory;
#ifdef DPlatformFamily_Windows
		RootDirectory = CFile::fs_GetExpandedPath(RootDirectory);
#endif
		CStr ConfigHash = fg_GetHashedUuidString(RootDirectory, g_HostnameRootUUID, EUniversallyUniqueIdentifierFormat_AlphaNum);

		CStr PrefixDirectory = f_GetLocalSocketPrefixDirectory();

		// When a prefix is set, skip the environment's temporary directory because it can share the root's filesystem, which may lack socket support.
		if (!PrefixDirectory.f_IsEmpty())
		{
			if (fp_GetLocalSocketPath(PrefixDirectory, _Flags | ELocalSocketFlag::mc_EnclaveSpecific, m_Enclave).f_GetLen() <= aint(MaxLength))
				return fp_GetLocalSocketPath(PrefixDirectory, _Flags, _Enclave);

			ConfigHash = fp_GetExpandedRootDirectoryHash();
		}
		else
		{
			if (fp_GetLocalSocketPath(RootDirectory, _Flags | ELocalSocketFlag::mc_EnclaveSpecific, m_Enclave).f_GetLen() <= aint(MaxLength))
				return fp_GetLocalSocketPath(RootDirectory, _Flags, _Enclave);

			CStr TempDir = CFile::fs_GetRawTemporaryDirectory();
#ifdef DPlatformFamily_Windows
			TempDir = CFile::fs_GetExpandedPath(TempDir);
#endif
			CStr Prefix = TempDir / ConfigHash;
			if (fp_GetLocalSocketPath(Prefix, _Flags | ELocalSocketFlag::mc_EnclaveSpecific, m_Enclave).f_GetLen() <= aint(MaxLength))
				return fp_GetLocalSocketPath(Prefix, _Flags, _Enclave);
		}

		// As on master, Windows resolves the /tmp fallback on the current drive, so processes sharing a root that need it must start on the same drive.
		CStr Prefix = fg_Format("/tmp/{}", ConfigHash);
#ifdef DPlatformFamily_Windows
		Prefix = CFile::fs_GetExpandedPath(Prefix);
#endif
		DMibCheck(fp_GetLocalSocketPath(Prefix, _Flags | ELocalSocketFlag::mc_EnclaveSpecific, m_Enclave).f_GetLen() <= aint(MaxLength));

		return fp_GetLocalSocketPath(Prefix, _Flags, _Enclave);
	}

	NStr::CStr CDistributedAppActor_Settings::f_GetLocalSocketWildcard(ELocalSocketFlag _Flags) const
	{
		// Each transport needs a wildcard because .wsa can change its fallback directory.
		return f_GetLocalSocketFileName(_Flags, "*");
	}

	// Matches the temporary paths from fg_GetStagedUnixSocketPath that listeners bind before renaming them to the final paths matched by
	// f_GetLocalSocketWildcard. Pass mc_EnclaveSpecific in _Flags and use a nonempty m_Enclave.
	// Only the file name becomes a pattern because a POSIX directory name can contain a literal '*'.
	NStr::CStr CDistributedAppActor_Settings::f_GetStagedLocalSocketWildcard(ELocalSocketFlag _Flags) const
	{
		CStr Wildcard = f_GetLocalSocketWildcard(_Flags);
		CStr FileName = CFile::fs_GetFile(Wildcard);

		return CFile::fs_GetPath(Wildcard) / (FileName.f_Extract(0, FileName.f_FindChar('*')) + "*~*");
	}

	NStr::CStr CDistributedAppActor_Settings::f_GetLocalSocketHostname(ELocalSocketFlag _Flags) const
	{
		return fg_Format("{}{}", gc_pLocalSocketHostnamePrefix, f_GetLocalSocketFileName(_Flags, m_Enclave));
	}

	CDistributedAppActor_Settings &&CDistributedAppActor_Settings::f_RootDirectory(CStr const &_RootDirectory) &&
	{
		m_RootDirectory = _RootDirectory;
		return fg_Move(*this);
	}

	CDistributedAppActor_Settings &&CDistributedAppActor_Settings::f_SeparateDistributionManager(bool _bSeparateDistributionManager) &&
	{
		m_bSeparateDistributionManager = _bSeparateDistributionManager;
		return fg_Move(*this);
	}

	CDistributedAppActor_Settings &&CDistributedAppActor_Settings::f_KeySetting(NCryptography::CPublicKeySetting const &_KeySetting) &&
	{
		m_KeySetting = _KeySetting;
		return fg_Move(*this);
	}

	CDistributedAppActor_Settings &&CDistributedAppActor_Settings::f_MinimumCryptoStrength(NCryptography::ECryptoStrength _Strength) &&
	{
		m_MinimumCryptoStrength = _Strength;

		return fg_Move(*this);
	}

	CDistributedAppActor_Settings &&CDistributedAppActor_Settings::f_FriendlyName(CStr const &_FriendlyName) &&
	{
		m_FriendlyName = _FriendlyName;
		return fg_Move(*this);
	}

	CDistributedAppActor_Settings &&CDistributedAppActor_Settings::f_Enclave(CStr const &_Enclave) &&
	{
		m_Enclave = _Enclave;
		return fg_Move(*this);
	}

	CDistributedAppActor_Settings &&CDistributedAppActor_Settings::f_AuditCategory(NStr::CStr const &_Category) &&
	{
		m_AuditCategory = _Category;
		return fg_Move(*this);
	}

	CDistributedAppActor_Settings &&CDistributedAppActor_Settings::f_RunAsUser(NStr::CStr const &_User) &&
	{
		m_RunAsUser = _User;
		return fg_Move(*this);
	}

	CDistributedAppActor_Settings &&CDistributedAppActor_Settings::f_RunAsGroup(NStr::CStr const &_Group) &&
	{
		m_RunAsGroup = _Group;
		return fg_Move(*this);
	}

	CDistributedAppActor_Settings &&CDistributedAppActor_Settings::f_UpdateType(EDistributedAppUpdateType _UpdateType) &&
	{
		m_UpdateType = _UpdateType;
		return fg_Move(*this);
	}

	CDistributedAppActor_Settings &&CDistributedAppActor_Settings::f_InterfaceSettings(CDistributedAppActor_InterfaceSettings const &_InterfaceSettings) &&
	{
		m_InterfaceSettings = _InterfaceSettings;
		return fg_Move(*this);
	}

	CDistributedAppActor_Settings &&CDistributedAppActor_Settings::f_SupportUserAuthentication(bool _bSupportUserAuthentication) &&
	{
		m_bSupportUserAuthentication = _bSupportUserAuthentication;
		return fg_Move(*this);
	}

	CDistributedAppActor_Settings &&CDistributedAppActor_Settings::f_CanUseLocalListenAsPrimary(bool _bCanUseLocalListenAsPrimary) &&
	{
		m_bCanUseLocalListenAsPrimary = _bCanUseLocalListenAsPrimary;
		return fg_Move(*this);
	}

	CDistributedAppActor_Settings &&CDistributedAppActor_Settings::f_CommandLineBeforeAppStart(bool _bCommandLineBeforeAppStart) &&
	{
		m_bCommandLineBeforeAppStart = _bCommandLineBeforeAppStart;
		return fg_Move(*this);
	}

	CDistributedAppActor_Settings &&CDistributedAppActor_Settings::f_WaitForRemotes(bool _bWaitForRemotes) &&
	{
		m_bWaitForRemotes = _bWaitForRemotes;
		return fg_Move(*this);
	}

	CDistributedAppActor_Settings &&CDistributedAppActor_Settings::f_TimeoutForUnixSockets(bool _bTimeoutForUnixSockets) &&
	{
		m_bTimeoutForUnixSockets = _bTimeoutForUnixSockets;
		return fg_Move(*this);
	}

	CDistributedAppActor_Settings &&CDistributedAppActor_Settings::f_TLSForLocalSockets(bool _bTLSForLocalSockets) &&
	{
		m_bTLSForLocalSockets = _bTLSForLocalSockets;
		return fg_Move(*this);
	}

	CDistributedAppActor_Settings &&CDistributedAppActor_Settings::f_InProcessCommandLineOnly(bool _bInProcessCommandLineOnly) &&
	{
		m_bInProcessCommandLineOnly = _bInProcessCommandLineOnly;
		return fg_Move(*this);
	}

	CDistributedAppActor_Settings &&CDistributedAppActor_Settings::f_NotRunningMessage(NStr::CStr const &_Message) &&
	{
		m_NotRunningMessage = _Message;
		return fg_Move(*this);
	}

	CDistributedAppActor_Settings &&CDistributedAppActor_Settings::f_ReconnectDelay(fp64 _ReconnectDelay) &&
	{
		m_ReconnectDelay = _ReconnectDelay;
		return fg_Move(*this);
	}

	CDistributedAppActor_Settings &&CDistributedAppActor_Settings::f_HostTimeoutOnShutdown(fp64 _HostTimeoutOnShutdown) &&
	{
		m_HostTimeoutOnShutdown = _HostTimeoutOnShutdown;
		return fg_Move(*this);
	}

	CDistributedAppActor_Settings &&CDistributedAppActor_Settings::f_KillHostsTimeoutOnShutdown(fp64 _KillHostsTimeoutOnShutdown) &&
	{
		m_KillHostsTimeoutOnShutdown = _KillHostsTimeoutOnShutdown;
		return fg_Move(*this);
	}

	CDistributedAppActor_Settings &&CDistributedAppActor_Settings::f_MaxShutdownTime(fp64 _MaxShutdownTime) &&
	{
		m_MaxShutdownTime = _MaxShutdownTime;
		return fg_Move(*this);
	}

	CDistributedAppActor_Settings &&CDistributedAppActor_Settings::f_DefaultCommandLineFunctionalies(EDefaultCommandLineFunctionality _DefaultCommandLineFunctionality) &&
	{
		m_DefaultCommandLineFunctionality = _DefaultCommandLineFunctionality;
		return fg_Move(*this);
	}

	// May synchronously query the local identity when no friendly name is configured.
	NStr::CStr CDistributedAppActor_Settings::f_GetCompositeFriendlyName() const
	{
		if (!m_FriendlyName.f_IsEmpty())
			return fg_Format("{}/{}", m_FriendlyName, m_AppName);

		return f_GetCompositeFriendlyName(fg_GetLocalHostIdentityNow());
	}

	// Uses the supplied identity for an unconfigured friendly name; performs no lookup.
	NStr::CStr CDistributedAppActor_Settings::f_GetCompositeFriendlyName(CLocalHostIdentity const &_Identity) const
	{
		CStr FriendlyName = m_FriendlyName;
		if (FriendlyName.f_IsEmpty())
			FriendlyName = _Identity.f_UserAtComputer();

		return fg_Format("{}/{}", FriendlyName, m_AppName);
	}
}
