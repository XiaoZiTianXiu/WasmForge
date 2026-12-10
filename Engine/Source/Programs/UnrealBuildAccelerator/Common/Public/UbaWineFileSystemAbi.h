// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UbaBase.h"
#include <stddef.h>

// Binary interface between UbaCommon (windows build running under wine) and the linux side of UbaWine.dll.so.
// UbaWine.dll.so is built and shipped separately, so only append to this and bump WineFsVersion on any change.
// All results describe the file the way wine reports it (FILETIME, FILE_ATTRIBUTE_*, file index), never posix values.

namespace uba
{
	inline constexpr u32 WineFsVersion = 2; // 2: wine fd mappings use the FileMapping_* exports, FileSystem_Map/Unmap/Grow removed

	// Results. Fallback means the call could not be answered exactly as wine would (path not in exact case,
	// symlink, unsupported path type etc) and the caller must use the regular win32 path instead
	inline constexpr u32 WineFsResult_Success = 0;
	inline constexpr u32 WineFsResult_Fallback = 1;
	inline constexpr u32 WineFsResult_End = 2;
	inline constexpr u32 WineFsResult_FileNotFound = 3; // Not found in any casing, same as ERROR_FILE_NOT_FOUND from wine
	inline constexpr u32 WineFsResult_PathNotFound = 4; // A parent directory is missing in any casing, same as ERROR_PATH_NOT_FOUND

	// Wine applies the "dot files are hidden" and "mount points are reparse points" rules only when querying by path
	// (GetFileAttributes, directory listings), not when querying a handle that was opened without FILE_FLAG_OPEN_REPARSE_POINT
	inline constexpr u32 WineFsStatFlag_Handle = 1;

	// Open files are linux file descriptors. Only opens and creates that can be done exactly like wine succeed; the rest
	// fall back. Opens without FILE_SHARE_READ fall back too since they rely on wineserver enforcing exclusive access,
	// unless the caller handles that itself (IgnoreShareMode). Share modes of handles opened through wine are not checked,
	// same as for native linux processes. I/O functions on a descriptor return a win32 error code (0 for success)
	inline constexpr u32 WineFsCreateFlag_IgnoreShareMode = 1;
	// Creates an unnamed file (O_TMPFILE) in the directory of the path, given its name by FileSystem_LinkUnnamed on success.
	// Nothing is left behind if it is never linked, same as delete on close. Only with CREATE_ALWAYS
	inline constexpr u32 WineFsCreateFlag_Unnamed = 2;

	// Why the last call on this thread fell back to wine (FileSystem_GetFallbackReason)
	enum WineFsFallbackReason : u32
	{
		WineFsFallback_None,
		WineFsFallback_PathForm, // Not an absolute drive path wine maps 1:1 (unc, relative, device, trailing dot or space, unmapped drive)
		WineFsFallback_NotFoundExact, // Not found in exact case and could not be resolved
		WineFsFallback_Symlink,
		WineFsFallback_SpecialFile, // Not a regular file or directory
		WineFsFallback_ShareMode, // Exclusive open, relies on wineserver share modes
		WineFsFallback_Flags, // Access or flags that need wine (overlapped, delete on close, write through etc)
		WineFsFallback_Disposition, // Create disposition not emulated, or CREATE_NEW on an existing file
		WineFsFallback_ProtectedTarget, // Overwrite or replace of a readonly, hidden, system or dot file
		WineFsFallback_CaseVariant, // Name could match several entries case insensitively, or needs unicode case folding
		WineFsFallback_MissingParent, // Parent directory not found in exact case
		WineFsFallback_Xattr, // Wine reparse point or too many xattrs
		WineFsFallback_Directory, // Directory opened without backup semantics, or for write
		WineFsFallback_Name, // Directory entry with a name wine would have to mangle
		WineFsFallback_Error, // Other linux error
		WineFsFallback_CrossDevice, // Rename across devices
		WineFsFallback_Unnamed, // File system without O_TMPFILE
		WineFsFallback_VolumeSerial, // Volume serial could not be looked up through wine (windows side)
		WineFsFallback_Count
	};

	struct WineFsStat
	{
		u64 lastWriteTime; // FILETIME
		u64 size; // 0 for directories
		u64 index; // Same as nFileIndex from GetFileInformationByHandle
		u64 device; // Used to look up the volume serial number, which wine does not derive from the device
		u32 attributes; // FILE_ATTRIBUTE_*
		u32 reserved;
	};

	struct WineFsDirEntry
	{
		u64 lastWriteTime;
		u64 size;
		u64 index;
		u32 attributes;
		u16 nameLen; // Characters, excluding terminator
		u16 entrySize; // Bytes to next entry
		// Followed by nameLen + 1 utf-16 characters
	};

	// Both sides are compiled by different compilers (msvc/clang for the pe side, gcc for the .so), so pin the layouts
	static_assert(sizeof(WineFsStat) == 40 && offsetof(WineFsStat, lastWriteTime) == 0 && offsetof(WineFsStat, size) == 8 && offsetof(WineFsStat, index) == 16
		&& offsetof(WineFsStat, device) == 24 && offsetof(WineFsStat, attributes) == 32 && offsetof(WineFsStat, reserved) == 36, "WineFsStat layout is abi");
	static_assert(sizeof(WineFsDirEntry) == 32 && offsetof(WineFsDirEntry, lastWriteTime) == 0 && offsetof(WineFsDirEntry, size) == 8 && offsetof(WineFsDirEntry, index) == 16
		&& offsetof(WineFsDirEntry, attributes) == 24 && offsetof(WineFsDirEntry, nameLen) == 28 && offsetof(WineFsDirEntry, entrySize) == 30, "WineFsDirEntry layout is abi");
}
