// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "../Core/Public/UbaBase.h"

// Win32 values used by the linux side of UbaWine.dll.so, which can't include windows.h.
// UbaWineWindows.cpp checks every one of them against windows.h, so a typo fails the build
namespace uba::win32
{
	constexpr u32 FileAttributeReadOnly = 0x1;
	constexpr u32 FileAttributeHidden = 0x2;
	constexpr u32 FileAttributeSystem = 0x4;
	constexpr u32 FileAttributeDirectory = 0x10;
	constexpr u32 FileAttributeArchive = 0x20;
	constexpr u32 FileAttributeReparsePoint = 0x400;
	constexpr u32 FileAttributesMask = 0x0000ffff; // Attribute part of dwFlagsAndAttributes, flags are above

	constexpr u32 GenericRead = 0x80000000;
	constexpr u32 GenericWrite = 0x40000000;
	constexpr u32 AccessDelete = 0x00010000;
	constexpr u32 AccessSynchronize = 0x00100000;
	constexpr u32 FileReadAttributes = 0x80;
	constexpr u32 FileWriteAttributes = 0x100;

	constexpr u32 FileShareRead = 0x1;

	constexpr u32 CreateNew = 1;
	constexpr u32 CreateAlways = 2;
	constexpr u32 OpenExisting = 3;

	constexpr u32 FileFlagBackupSemantics = 0x02000000;
	constexpr u32 FileFlagSequentialScan = 0x08000000;
	constexpr u32 FileFlagRandomAccess = 0x10000000;
	constexpr u32 FileFlagNoBuffering = 0x20000000; // Only an optimization hint on windows, nothing to emulate

	constexpr u32 ErrorSuccess = 0;
	constexpr u32 ErrorFileNotFound = 2;
	constexpr u32 ErrorPathNotFound = 3;
	constexpr u32 ErrorTooManyOpenFiles = 4;
	constexpr u32 ErrorAccessDenied = 5;
	constexpr u32 ErrorInvalidHandle = 6;
	constexpr u32 ErrorGenFailure = 31;
	constexpr u32 ErrorFileExists = 80;
	constexpr u32 ErrorInvalidParameter = 87;
	constexpr u32 ErrorDiskFull = 112;
	constexpr u32 ErrorFileTooLarge = 223;
	constexpr u32 ErrorIoDevice = 1117;
}
