// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UbaBase.h"

namespace uba
{
	////////////////////////////////////////////////////////////////////////////////////////////////////

	enum FileHandle : u64 {};
	inline constexpr FileHandle InvalidFileHandle = (FileHandle)-1;

	inline constexpr u64 FileHandleFlagMask = 0x0000'0000'ffff'ffff;

	////////////////////////////////////////////////////////////////////////////////////////////////////

	#if PLATFORM_WINDOWS
	typedef void *HANDLE;
	inline HANDLE AsHANDLE(FileHandle fh) { return (HANDLE)(fh == InvalidFileHandle ? InvalidFileHandle : (fh & FileHandleFlagMask)); }

	// Linux file descriptor opened directly through UbaWine.dll.so when running under wine. Can't be passed to win32 functions
	inline constexpr u64 WineFdFlag = 0x0000'0002'0000'0000;
	inline bool IsWineFd(FileHandle fh) { return fh != InvalidFileHandle && (u64(fh) & WineFdFlag) != 0; }
	inline int AsWineFd(FileHandle fh) { return int(fh & FileHandleFlagMask); }
	inline FileHandle FromWineFd(int fd) { return FileHandle(WineFdFlag | u64(u32(fd))); }
	#else
	inline int AsFileDescriptor(FileHandle fh) { return fh == InvalidFileHandle ? (int)fh : (int)(fh & FileHandleFlagMask); }
	#endif

	////////////////////////////////////////////////////////////////////////////////////////////////////
}
