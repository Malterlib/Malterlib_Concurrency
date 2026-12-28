// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

// These defaults must not be reachable from a precompiled header: the MalterlibMemoryManagerFlavor
// build property overrides them with per-file defines, which conflict with macros baked into a PCH

// Mode 3 checks at 65,536-entry boundaries. Pool workers keep the count across sleeps so
// short bursts contribute without requiring collection whenever the arena is reacquired.
// BlockLists and non-Malterlib managers select mode 0 for lazy collection inside long drains.
#ifndef DMibConfig_Concurrency_EagerArenaGC
#	if defined(DArchitecture_x64) || defined(DArchitecture_arm64) || defined(DArchitecture_arm64e)
#		define DMibConfig_Concurrency_EagerArenaGC 3
#	else
#		define DMibConfig_Concurrency_EagerArenaGC 1
#	endif
#endif

// Modes 0 and 3 leave the frees pending at a park to the background cleanup thread. Builds without
// that thread define this as 1 for every mode, since nothing else collects them while the worker sleeps.
#ifndef DMibConfig_Concurrency_ArenaGCBeforePark
#	if DMibConfig_Concurrency_EagerArenaGC && DMibConfig_Concurrency_EagerArenaGC != 3
#		define DMibConfig_Concurrency_ArenaGCBeforePark 1
#	else
#		define DMibConfig_Concurrency_ArenaGCBeforePark 0
#	endif
#endif

#ifndef DMibConfig_Concurrency_ArenaGCIntervalCycles
#	define DMibConfig_Concurrency_ArenaGCIntervalCycles (umint(1) << 22)
#endif

namespace NMib::NConcurrency
{
	inline constexpr umint gc_ArenaGCEntryInterval = 64 * 1024;
}
