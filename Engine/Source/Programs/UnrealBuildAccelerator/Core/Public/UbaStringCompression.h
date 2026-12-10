// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UbaBase.h"
#include "UbaDefinitions.h"

#if UBA_USE_CUSTOM_STRING_COMPRESSION
namespace uba
{
	// Two passes of a small byte-oriented LZ codec for long strings in freestanding clients.
	// A u32 prefix gives the intermediate byte count; zero stores a single LZ pass.
	// Tokens: 0xxxxxxx = 1..128 literals; 1xxxxxxx = 3..130 bytes copied from
	// a following backward distance. Its low 7 bits are in the first byte; bit 7
	// signals a second byte containing the high 8 bits (maximum distance 32767).
	// Zero reuses the previous match distance. Copies may overlap.
	// Compression returns zero on failure. Temporary intermediate mappings are
	// bounded by the input-size limit and released before returning.
	u32 CompressString(const u8* source, u32 sourceSize, u8* dest, u32 capacity);
	bool DecompressString(const u8* source, u32 sourceSize, u8* dest, u32 destSize);

	constexpr u8 SimpleStringCompressionFlag = 0x80;
	constexpr u32 MaxSimpleStringBytes = 16 * 1024 * 1024;
}
#endif
