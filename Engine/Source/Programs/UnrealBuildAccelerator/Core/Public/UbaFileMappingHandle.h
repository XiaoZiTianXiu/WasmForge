// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UbaBase.h"

#if PLATFORM_WINDOWS
typedef void* HANDLE;
#endif

namespace uba
{
	////////////////////////////////////////////////////////////////////////////////////////////////////

	struct FileMappingHandle
	{
		FileMappingHandle() = default;
		bool operator==(const FileMappingHandle& o) const { return internal == o.internal; }
		bool IsValid() const { return internal != 0; }
		u64 ToU64() const { return internal; }
		static FileMappingHandle FromU64(u64 v) { return { v }; }

		FileMappingHandle(u64 v) { internal = v; }
		u64 internal = 0; // HANDLE on windows, tagged (creatorPid, mappingId) on posix

		int shmFd = -1; // Unused on windows
	};

	////////////////////////////////////////////////////////////////////////////////////////////////////

	#if PLATFORM_WINDOWS
	inline HANDLE AsHANDLE(FileMappingHandle h) { return (HANDLE)h.internal; }
	#else
	// Posix mapping handles are (creatorPid<<32)|mappingId plus this tag, so attach-side code can pick
	// the fd-socket fetch path per handle instead of trusting process-wide env (which can disagree with
	// the creator's mode, e.g. stale UBA_FILE_MAPPING_MEMFD in a container image). Fetch is the creator's
	// AF_UNIX socket "\0uba-fm-<creatorPid>" (abstract on Linux, /tmp file on mac) via SCM_RIGHTS.
	// mappingId is a monotonic per-creator id resolved through the creator's live-mapping registry —
	// never a raw fd number, so a stale handle is EBADF instead of aliasing a recycled fd.
	// Bit 63 is taken: SharedMemoryAllocator's external-mapping flag is added on top of ToU64().
	inline constexpr u64 FileMappingMemfdFlag = 1ull << 62;
	inline bool IsMemfdHandle(FileMappingHandle h) { return h.internal != ~0ull && (h.internal & FileMappingMemfdFlag) != 0; } // ~0ull = caller-owned-fd sentinel
	#endif

	////////////////////////////////////////////////////////////////////////////////////////////////////
}
