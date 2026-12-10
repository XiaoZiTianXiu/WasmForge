// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Containers/UnrealString.h"
#include "Misc/Crc.h"
#include "Misc/Paths.h"

namespace UE
{
	/**
	 * UE 5.9: a stable TCP port for a directory, so processes that use different data (a Zen data path, a project) get
	 * different ports and do not shut each other's servers down, while every process that uses the same directory agrees on
	 * the port without talking to the others. The path is made absolute and compared without case and with '/' separators;
	 * the port is MinPort + CRC32(path) % (MaxPort - MinPort + 1). Ranges in 5.9: Zen 8560-8999, MCP 8100-8499,
	 * Unreal Console 17000-17499.
	 */
	inline uint16 PortFromPath(const FString& Path, uint16 MinPort, uint16 MaxPort)
	{
		check(MinPort <= MaxPort);
		FString Normalized = FPaths::ConvertRelativePathToFull(Path);
		FPaths::NormalizeDirectoryName(Normalized);
		Normalized.ToLowerInline();
		const uint32 Hash = FCrc::StrCrc32(*Normalized);
		const uint32 Range = uint32(MaxPort) - uint32(MinPort) + 1u;
		return uint16(uint32(MinPort) + Hash % Range);
	}
}
