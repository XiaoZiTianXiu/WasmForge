// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UbaFileHandle.h"
#include "UbaStringBuffer.h"
#include "UbaSynchronization.h"
#include "UbaWineFileSystemAbi.h"

// Direct linux file system access for the windows build when running under wine (through UbaWine.dll.so).
// Only answers queries it can answer exactly like wine; anything else is a fallback (see each function) to the
// regular win32 path. Enabled with UBA_WINE_DIRECT_FS=1 for now.

namespace uba
{
	class Logger;

	bool WineFs_IsEnabled();
	void WineFs_SetEnabled(bool enabled); // Overrides the environment variable. Used by tests
	void WineFs_ClearEnabledOverride();

	// Requires an absolute path. flags is WineFsStatFlag_*. Returns WineFsResult_Success, WineFsResult_FileNotFound or
	// WineFsResult_PathNotFound (last error is set like wine would), or WineFsResult_Fallback if the regular win32 path must be used
	u32 WineFs_Stat(StringView fileName, WineFsStat& out, u32 flags = 0);

	// Volume serial number as wine reports it for files on stat.device. Looked up through wine once per device
	bool WineFs_GetVolumeSerial(u32& out, StringView fileName, const WineFsStat& stat);

	// Same parameters as CreateFileW. On success outHandle is a linux fd (IsWineFd) that only the uba file functions accept.
	// Returns the same results as WineFs_Stat. createFlags is WineFsCreateFlag_*
	u32 WineFs_CreateFile(FileHandle& outHandle, StringView fileName, u32 desiredAccess, u32 shareMode, u32 createDisposition, u32 flagsAndAttributes, u32 createFlags = 0);

	// Functions on handles from WineFs_CreateFile. Return a win32 error code, 0 for success
	u32 WineFs_Read(FileHandle handle, void* buffer, u32 size, u32& outRead);
	u32 WineFs_Write(FileHandle handle, const void* buffer, u32 size, u32& outWritten);
	u32 WineFs_Seek(FileHandle handle, u64 position);
	u32 WineFs_SetEndOfFile(FileHandle handle, u64 size);
	u32 WineFs_FStat(FileHandle handle, WineFsStat& out);
	u32 WineFs_SetLastWriteTime(FileHandle handle, u64 fileTime);
	u32 WineFs_Close(FileHandle handle);

	// Names a file created with WineFsCreateFlag_Unnamed, replacing any existing file. Returns a win32 error code (0 for success),
	// or WineFsLinkFallback if the target can only be replaced through wine
	inline constexpr u32 WineFsLinkFallback = ~0u;
	u32 WineFs_LinkUnnamed(FileHandle handle, StringView fileName);

	// MoveFileEx with MOVEFILE_REPLACE_EXISTING and DeleteFile. Return false if the regular win32 path must be used
	bool WineFs_MoveFile(StringView from, StringView to);
	bool WineFs_DeleteFile(StringView fileName);

	enum WineFsOp : u32
	{
		WineFsOp_Stat,
		WineFsOp_TraverseDir,
		WineFsOp_OpenRead, // CreateFileW without write access
		WineFsOp_OpenWrite, // CreateFileW with write access
		WineFsOp_FileAccessorWrite,
		WineFsOp_LinkUnnamed,
		WineFsOp_Move,
		WineFsOp_Delete,
		WineFsOp_Count
	};

	struct WineFsStats
	{
		Atomic<u64> direct; // Totals
		Atomic<u64> fallback;
		Atomic<u64> opDirect[WineFsOp_Count];
		Atomic<u64> opFallback[WineFsOp_Count][WineFsFallback_Count];
	};
	WineFsStats& WineFs_GetStats();
	void WineFs_RecordDirect(WineFsOp op);
	void WineFs_RecordFallback(WineFsOp op, u32 reason, StringView fileName);
	u32 WineFs_GetFallbackReason(); // Reason of the last fallback in UbaWine.dll.so on this thread

	#if PLATFORM_WINDOWS
	// Calls made inside the scope are not counted. Used where the caller counts the operation itself
	struct WineFsNoStatsScope
	{
		WineFsNoStatsScope();
		~WineFsNoStatsScope();
	};

	void WineFs_PrintSummary(Logger& logger);
	#else
	struct WineFsNoStatsScope
	{
		~WineFsNoStatsScope() {} // Non-trivial so scope variables don't warn as unused
	};

	inline void WineFs_PrintSummary(Logger& logger) {}
	#endif
}
