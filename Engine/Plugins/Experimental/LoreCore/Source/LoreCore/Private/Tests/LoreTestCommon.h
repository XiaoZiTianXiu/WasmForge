// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#if WITH_DEV_AUTOMATION_TESTS

/**
 * Fixtures shared by more than one LoreCore test file.
 *
 * A unity build merges every test file's anonymous namespace into one, so anything two of them
 * both want has to live here rather than being declared twice.
 */
namespace LoreTestCommon
{
	// ASCII is degenerate for exercising UTF-8 -- one character, one TCHAR and one byte all
	// coincide, so it cannot tell a byte count apart from a character count. This one is 19
	// characters and 36 bytes, mixing 1-, 2- and 3-byte sequences so the two are not even
	// proportional. Three scripts, so a conversion that only ever sees Latin text cannot pass
	// by accident.
	//
	// Universal character names rather than literal glyphs, so the expectations do not
	// depend on how this file happens to be encoded on disk. It spells "日本語/Ünïcødé/Русский":
	//
	//   日      本      語      /   Ü       n   ï       c   ø       d   é
	//   U+65E5  U+672C  U+8A9E  /   U+00DC  n   U+00EF  c   U+00F8  d   U+00E9
	//   3    +  3    +  3    +  1 + 2    +  1 + 2    +  1 + 2    +  1 + 2
	//
	//   /   Р       у       с       с       к       и       й
	//   /   U+0420  U+0443  U+0441  U+0441  U+043A  U+0438  U+0439
	// + 1 + 2    +  2    +  2    +  2    +  2    +  2    +  2       = 36 UTF-8 bytes.
	inline constexpr const TCHAR* MultiByteText =
		TEXT("\u65E5\u672C\u8A9E/\u00DCn\u00EFc\u00F8d\u00E9")
		TEXT("/\u0420\u0443\u0441\u0441\u043A\u0438\u0439");

	inline constexpr int32 MultiByteBytes = 36;
}

#endif // WITH_DEV_AUTOMATION_TESTS
