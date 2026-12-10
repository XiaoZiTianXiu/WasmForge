// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UbaFileMappingHandle.h"
#include "UbaFilePosix.h"
#include "UbaPlatform.h"
#if !PLATFORM_WINDOWS
#include <sys/mman.h> // PROT_READ/WRITE
#endif

namespace uba
{
	enum FileHandle : u64;
	class Logger;

#ifdef UBA_FM_STRING_TYPE
	using fmchar = UBA_FM_STRING_TYPE;
#else
	using fmchar = tchar;
#endif

	////////////////////////////////////////////////////////////////////////////////////////////////////

#if !PLATFORM_WINDOWS
	inline constexpr u32 FILE_MAP_WRITE = 0x0002;
	inline constexpr u32 FILE_MAP_READ = 0x0004;
	inline constexpr u32 FILE_MAP_ALL_ACCESS = FILE_MAP_WRITE | FILE_MAP_READ;
	inline constexpr u32 SEC_RESERVE = 0x04000000;
	inline constexpr u32 PAGE_READONLY = PROT_READ;
	inline constexpr u32 PAGE_READWRITE = PROT_READ | PROT_WRITE;
#endif

	// LazyCopyOnWrite: like CopyOnWrite but on Windows the view is mapped read-only so it does
	// not eagerly charge commit for the whole view. Pages are flipped to copy-on-write on the
	// first write fault by a vectored exception handler (see RegisterLazyCowRange in the detour),
	// so commit tracks only the pages the tool actually dirties. On POSIX it is identical to
	// CopyOnWrite (MAP_PRIVATE already commits lazily on write fault).
	enum MemoryMapType { MemoryMapType_ReadOnly, MemoryMapType_ReadWrite, MemoryMapType_CopyOnWrite, MemoryMapType_LazyCopyOnWrite };

	FileMappingHandle FileMapping_Create(Logger& logger, u32 flProtect, u64 maxSize, const fmchar* name, const fmchar* hint);
	FileMappingHandle FileMapping_CreateFromFile(Logger& logger, FileHandle file, u32 flProtect, u64 maxSize, const fmchar* hint);
	u8* FileMapping_Map(Logger& logger, FileMappingHandle fileMappingObject, u32 dwDesiredAccess, u64 offset, u64 dwNumberOfBytesToMap, bool allowDiscard = false);
	u8* FileMapping_MapWithRetry(Logger& logger, FileMappingHandle fileMappingObject, u32 dwDesiredAccess, u64 offset, u64 dwNumberOfBytesToMap, bool allowDiscard = false); // Waits out transient map exhaustion (ENOMEM at vm.max_map_count) instead of failing. Defined in UbaCommon only - not for detours/stub
	bool FileMapping_Commit(Logger& logger, void* address, u64 size, bool allowDiscard = false);
	bool FileMapping_Commit2(Logger& logger, FileMappingHandle fileMappingObject, u64 offset, void* address, u64 size, bool allowDiscard = false); // Commit that also reserves disk extents for the committed range on posix disk backing (UBA_FILE_MAPPING_DIR). New name instead of changed signature: the wine dll exports are resolved by name and ship before the windows binaries, so old Commit must keep its ABI
	bool FileMapping_Unmap(Logger& logger, const void* lpBaseAddress, u64 bytesToUnmap, const fmchar* hint, bool allowDiscard = false);
	bool FileMapping_Close(Logger& logger, FileMappingHandle h, const fmchar* hint);
	void* FileMapping_ReservePlaceholder(void* baseAddress, u64 capacity);
	void* FileMapping_MapPlaceholder(FileMappingHandle handle, MemoryMapType mapType, void* targetAddress, u64 targetOffset, u64 targetCapacity, u64 handleOffset, u64 size);
	bool FileMapping_UnmapPlaceholder(void* memory, u64 capacity, u64 mappedSize, u64* subMappings, u64 subMappingsCount);
	void FileMapping_CopyMem(void* dest, const void* source, u64 size);

	FileMappingHandle FileMapping_DuplicateFromHost(FileMappingHandle handle, const char* hint);
	u8* FileMapping_MapFromHost(FileMappingHandle handle, u64 size, u64 offset, bool writable, const char* hint);
	u8* FileMapping_MapFromHost2(FileMappingHandle handle, u64 size, u64 offset, MemoryMapType mapType, void* targetAddress, const char* hint);

	#if !PLATFORM_WINDOWS
	// Maps an fd already owned by this process without consuming it. Communication mappings retain
	// their fd so a post-fork child can map its new slot without an fd-socket exchange.
	u8* FileMapping_MapFromFd(int fd, u64 size, u64 offset, bool writable, const char* hint);
	#endif

	#if PLATFORM_LINUX
	// Discovery is racy: unlike an RPC-owned mapping, an advertised trace can disappear normally.
	// Return an invalid handle (and errno), never assert.
	FileMappingHandle FileMapping_TryOpenTrace(FileMappingHandle handle, u64& capacity);
	#endif

	// Pick the anonymous mapping backing (memfd/disk) once before any mapping is created, and start the
	// SCM_RIGHTS fd server other processes fetch mapping fds through (posix). outEnv is legacy, left empty.
	bool FileMapping_ResolveBacking(Logger& logger, const fmchar* preferredDir, u64 shmFloorBytes, char* outEnv = nullptr, int outEnvCap = 0);

	// Start just the SCM_RIGHTS fd server (posix; idempotent, no backing resolution). Call before publishing
	// a shareable mapping (e.g. the trace) so readers can fetch its fd immediately instead of racing the
	// server's later startup during storage init. No-op on Windows.
	void FileMapping_EnsureFdServer(Logger& logger);


	////////////////////////////////////////////////////////////////////////////////////////////////////

	#define UBA_FM_FUNCTIONS \
		UBA_FM_FUNC(Create) \
		UBA_FM_FUNC(CreateFromFile) \
		UBA_FM_FUNC(Map) \
		UBA_FM_FUNC(Commit2) \
		UBA_FM_FUNC(Unmap) \
		UBA_FM_FUNC(Close) \
		UBA_FM_FUNC(ReservePlaceholder) \
		UBA_FM_FUNC(MapPlaceholder) \
		UBA_FM_FUNC(UnmapPlaceholder) \
		UBA_FM_FUNC(DuplicateFromHost) \
		UBA_FM_FUNC(MapFromHost) \
		UBA_FM_FUNC(ResolveBacking) \

		//UBA_FM_FUNC(CopyMem)

	struct FileMappingBackend
	{
		#define UBA_FM_FUNC(func) decltype(FileMapping_##func)* func = FileMapping_##func;
		UBA_FM_FUNCTIONS
		#undef UBA_FM_FUNC

		#if PLATFORM_WINDOWS
		bool linuxBackend = false;
		#endif
	};

	#if PLATFORM_WINDOWS
	bool FileMapping_GetWineBackend(FileMappingBackend& out, Logger& logger, HMODULE wineDll);

	// Set when files can be opened as linux fds under wine (see IsWineFd). Mappings of those files are linux mmaps that can't
	// be shared with other processes. A mapping that is shared needs the file opened through wine
	struct WineFdMappingFunctions
	{
		const FileMappingBackend* backend = nullptr; // Linux FileMapping_* in UbaWine.dll.so, operating on the fd directly
		u8* (*map)(Logger& logger, int fd, u32 desiredAccess, u64 offset, u64 size) = nullptr; // backend->Map with MapViewOfFile semantics, tracks the view for tryUnmap
		bool (*tryUnmap)(Logger& logger, const void* address, u64 size) = nullptr; // Returns false if the address is not a view of a wine fd mapping
	};
	extern WineFdMappingFunctions g_wineFdMapping;

	inline constexpr u64 WineFdMappingFlag = 0x2000'0000'0000'0000;
	inline bool IsWineFdMapping(FileMappingHandle h) { return (h.internal & WineFdMappingFlag) != 0; }
	#endif

	////////////////////////////////////////////////////////////////////////////////////////////////////
}
