// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UbaBase.h"

namespace uba
{
	#if !PLATFORM_WINDOWS
	// Owner-side process-tree cleanup. Detours uses the separate Core watchdog helpers.
	class StringBufferBase;

	// Native waiting and cleanup on Linux need no helper executables. The watcher retains the forked
	// address space; opt in only during early executable startup. Embedded callers keep shell behavior.
	void SetupOrphanReaper(bool nativeWait = false); // Fork sidecar surviving host death; kills every descendant (cgroup.kill on Linux, ps-sid walk on macOS).
	void CancelProcessTree(int leaderPid); // Synchronous SIGKILL of leader + every descendant via kill(-pgid) + /proc walk by UBA_SESSION_PROCESS.
	void AppendOrphanReaperEnvironment(StringBufferBase& out); // Append this owner's UBA_SESSION_PROCESS entry.
	#if PLATFORM_LINUX
	void SetSubReaper(); // Adopt orphaned descendants so the owner can reap them.
	void AddProcessToOrphanReaper(int processId); // Best-effort attachment to the owner's cgroup.
	const char* GetOrphanReaperCgroup(); // Cgroup v2 path created by SetupOrphanReaper; empty when delegation unavailable.
	const char* GetOrphanReaperTag(); // This process's PID+nonce tag; empty before SetupOrphanReaper (including after fork).
	#endif
	#endif // !PLATFORM_WINDOWS
}
