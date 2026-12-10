// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

namespace TerminalUtilities
{

/** Returns true for characters that the primary monospace font will render with correct cell-width advance. */
bool IsMonospaceSafe(uint32 Character);

/** Returns true for double-width codepoints (East Asian Wide/Fullwidth and emoji) that occupy two terminal cells. */
bool IsWideCodepoint(uint32 Codepoint);

/**
 * Resolve a font family name to an absolute .ttf/.ttc path in the system Fonts directory. Returns empty if not found.
 * NOTE: for a .ttc TrueType Collection only the path is returned, so downstream loading uses face 0. This is the
 * intended family for every collection we resolve (msyh/simsun/msjh/malgun/msgothic), but a font that exists only as
 * a non-zero face within a collection cannot be selected through this API.
 */
FString ResolveSystemFontPath(const FString& FontFamily);

/** Platform-appropriate monospace font fallback names, tried in order. */
TArrayView<const TCHAR* const> GetFallbackFontNames();

/** Platform-appropriate symbol font names (box drawing, arrows, math, etc.), tried in order. */
TArrayView<const TCHAR* const> GetSymbolFontNames();

/** Platform-appropriate emoji font names, tried in order. */
TArrayView<const TCHAR* const> GetEmojiFontNames();

/** Platform-appropriate CJK (Chinese/Japanese/Korean) font names, tried in order. */
TArrayView<const TCHAR* const> GetCJKFontNames();

/** Platform-appropriate Korean (Hangul) font names, tried in order. */
TArrayView<const TCHAR* const> GetKoreanFontNames();

/**
 * Broad-coverage font names used for the composite font's catch-all fallback typeface, tried in
 * order. Covers the scripts the range-based sub-typefaces do not enumerate (accented Latin,
 * Latin Extended-A/B, Greek, Cyrillic, ...).
 */
TArrayView<const TCHAR* const> GetCatchAllFontNames();

/** Engine-bundled monospace font path, used as final fallback when no system font is found. */
FString GetEngineFallbackFontPath();

/** Parse a hex color string (with or without leading '#') into a linear color. Returns white on invalid input. */
FLinearColor ParseHexColor(const FString& HexString);

} // namespace TerminalUtilities
