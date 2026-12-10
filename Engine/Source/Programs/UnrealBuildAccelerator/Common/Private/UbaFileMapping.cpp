// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UbaFileMapping.h"
#include "UbaBottleneck.h"
#include "UbaDefinitions.h"
#include "UbaEnvironment.h"
#include "UbaFileHandle.h"
#include "UbaLogger.h"
#include "UbaPlatform.h"
#include "UbaProcessStats.h"

#if !PLATFORM_WINDOWS
#include <dirent.h>
#include <signal.h> // kill() for reaping stale fd-transfer sockets in UbaFileMapping.inl
#include <sys/file.h>
#include <sys/socket.h> // fd-transfer socket in UbaFileMapping.inl
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#endif
#if PLATFORM_LINUX
#include "UbaLinuxRawSyscall.h" // RawSyscallDirect for the raw-syscall paths in UbaFileMapping.inl
#endif

////////////////////////////////////////////////////////////////////////////////////////////////////

namespace uba
{
	#if UBA_DEBUG_FILE_MAPPING
	Futex g_fileMappingsLock;
	struct DebugFileMapping { TString hint; Atomic<u64> viewCount = 0; };
	UnorderedMap<HANDLE, DebugFileMapping> g_fileMappings;
	UnorderedMap<const void*, HANDLE> g_viewMappings;
	#endif
}

////////////////////////////////////////////////////////////////////////////////////////////////////

#if PLATFORM_WINDOWS
#include "UbaFileMappingWin.inl"
#else
namespace uba
{
#include "UbaFileMapping.inl"
}
#endif

namespace uba
{
	void FileMapping_EnsureFdServer(Logger& logger)
	{
	#if PLATFORM_WINDOWS
		(void)logger; // Windows shares mapping handles via DuplicateHandle - no fd server needed
	#else
		if (!FmStartFdServer())
			logger.Warning(TC("Failed to start FileMapping fd server - readers may fail to attach mappings"));
	#endif
	}

	#if PLATFORM_LINUX
	FileMappingHandle FileMapping_TryOpenTrace(FileMappingHandle handle, u64& capacity)
	{
		capacity = 0;
		if (!IsMemfdHandle(handle) || !u32(handle.internal) || !u32((handle.internal & ~FileMappingMemfdFlag) >> 32))
		{
			errno = EINVAL;
			return {};
		}
		long result = FmFetchFdViaSocket(handle.internal);
		if (result < 0)
		{
			errno = int(-result);
			return {};
		}
		int fd = int(result);
		// Query the shared-memory allocation itself, not a filesystem path or DIRTABLE fallback. Trace capacity is chosen by the producing process.
		struct stat allocation;
		if (fstat(fd, &allocation) != 0)
		{
			int error = errno; close(fd); errno = error;
			return {};
		}
		if (allocation.st_size < 4 || u64(allocation.st_size) > UINT_MAX)
		{
			close(fd); errno = EINVAL;
			return {};
		}
		capacity = u64(allocation.st_size);
		handle.shmFd = fd;
		return handle;
	}
	#endif
}

////////////////////////////////////////////////////////////////////////////////////////////////////

namespace uba
{
	void FileMapping_CopyMem(void* dest, const void* source, u64 size)
	{
		auto& stats = KernelStats::GetCurrent();
		ExtendedTimerScope ts(stats.memoryCopy);
		stats.memoryCopy.bytes += size;
		memcpy(dest, source, size);
	}

	u8* FileMapping_MapWithRetry(Logger& logger, FileMappingHandle fileMappingObject, u32 desiredAccess, u64 offset, u64 bytesToMap, bool allowDiscard)
	{
		u8* mem = FileMapping_Map(logger, fileMappingObject, desiredAccess, offset, bytesToMap, allowDiscard);
		if (mem)
			return mem;
		#if PLATFORM_WINDOWS
		auto isExhaustion = [](u32 err) { return err == ERROR_NOT_ENOUGH_MEMORY || err == ERROR_COMMITMENT_LIMIT; };
		#else
		auto isExhaustion = [](u32 err) { return err == ENOMEM; };
		#endif
		if (!isExhaustion(GetLastError()))
			return nullptr;

		constexpr u32 maxWaitMs = 30 * 1000;
		u64 mapCount = 0, mapMax = 0;
		GetMemoryMapCounts(mapCount, mapMax);
		logger.Warning(TC("Failed to map view of size %llu, out of memory. Process has %llu memory mappings (vm.max_map_count %llu). Retrying for up to %u seconds"), bytesToMap, mapCount, mapMax, maxWaitMs / 1000);

		u32 sleepMs = 100;
		for (u32 waitedMs = 0; waitedMs < maxWaitMs; waitedMs += sleepMs, sleepMs = Min(sleepMs * 2, 2000u))
		{
			Sleep(sleepMs);
			mem = FileMapping_Map(logger, fileMappingObject, desiredAccess, offset, bytesToMap, allowDiscard);
			if (mem)
			{
				logger.Info(TC("Map view of size %llu succeeded after %u ms"), bytesToMap, waitedMs + sleepMs);
				return mem;
			}
			if (!isExhaustion(GetLastError()))
				return nullptr;
		}
		return nullptr; // still exhausted; caller logs with LastErrorToText
	}

	////////////////////////////////////////////////////////////////////////////////////////////////////

}

