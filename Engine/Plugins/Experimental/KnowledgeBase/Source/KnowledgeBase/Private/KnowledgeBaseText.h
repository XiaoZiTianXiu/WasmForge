// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"

namespace UE::KnowledgeBase::Text
{
	// The surrogate rule below is only a rule for every platform while every platform stores UTF-16.
	static_assert(sizeof(TCHAR) == 2, "IsWordCharacter classifies astral characters through their surrogates");

	/**
	 * Returns true for a character that belongs inside an identifier, decided here rather than by
	 * FChar::IsAlnum, which goes through the C runtime and, off Windows in the default locale, calls every
	 * non-ASCII letter a separator. ASCII is classified exactly. Beyond it, whitespace and the Unicode blocks
	 * that hold punctuation and symbols separate, as do surrogates (emoji and everything else outside the
	 * base plane), and the rest is taken as a letter. This is the rule for a persisted id slug and for a path
	 * segment, where what matters is that every platform agrees; it is deliberately not a model of FTS5's
	 * tokenizer, which query text goes through directly.
	 */
	inline bool IsWordCharacter(const TCHAR Char)
	{
		if (Char < 128)
		{
			return (Char >= TEXT('a') && Char <= TEXT('z')) || (Char >= TEXT('A') && Char <= TEXT('Z')) || (Char >= TEXT('0') && Char <= TEXT('9'));
		}

		// Unicode spaces by code point rather than FChar::IsWhitespace, which is the C runtime again: NEL, no-break
		// space, Ogham space, the en-through-hair spaces, line and paragraph separators, narrow no-break,
		// medium mathematical, ideographic space and the byte order mark.
		const bool bSpace = Char == 0x0085 || Char == 0x00A0 || Char == 0x1680
			|| (Char >= 0x2000 && Char <= 0x200A) || Char == 0x2028 || Char == 0x2029
			|| Char == 0x202F || Char == 0x205F || Char == 0x3000 || Char == 0xFEFF;
		if (bSpace)
		{
			return false;
		}

		// Latin-1 holds a few letters and digits among its symbols: ordinal indicators, micro sign, superscript
		// digits and vulgar fractions stay word characters.
		const bool bLatin1Letter = Char == 0x00AA || Char == 0x00B5 || Char == 0x00BA
			|| Char == 0x00B2 || Char == 0x00B3 || Char == 0x00B9
			|| (Char >= 0x00BC && Char <= 0x00BE);

		const bool bSeparator =
			(Char >= 0x00A1 && Char <= 0x00BF && !bLatin1Letter) || Char == 0x00D7 || Char == 0x00F7   // Latin-1 punctuation and symbols, multiply, divide
			|| (Char >= 0x2000 && Char <= 0x2BFF)                                   // general punctuation (incl. zero-width and joiners) through misc symbols and arrows
			|| (Char >= 0xFE00 && Char <= 0xFE0F)                                   // variation selectors, which trail most emoji and are invisible
			|| (Char >= 0x0080 && Char <= 0x009F)                                   // C1 controls
			|| Char == 0x034F || Char == 0x061C || Char == 0x180E                   // invisible joiners and marks
			|| (Char >= 0xE000 && Char <= 0xF8FF)                                   // private use: no agreed meaning, so never a letter in a name or id
			|| (Char >= 0xFFF9 && Char <= 0xFFFF)                                   // interlinear annotation controls, specials, noncharacters
			|| (Char >= 0x2E00 && Char <= 0x2E7F)                                   // supplemental punctuation
			|| (Char >= 0x3000 && Char <= 0x303F)                                   // CJK symbols and punctuation
			|| (Char >= 0xD800 && Char <= 0xDFFF)                                   // surrogates: emoji and other astral characters
			|| (Char >= 0xFE30 && Char <= 0xFE4F)                                   // CJK compatibility forms
			|| (Char >= 0xFF01 && Char <= 0xFF0F) || (Char >= 0xFF1A && Char <= 0xFF20)   // fullwidth ASCII punctuation
			|| (Char >= 0xFF3B && Char <= 0xFF40) || (Char >= 0xFF5B && Char <= 0xFF65);
		return !bSeparator;
	}

	/** Returns the ASCII lower-case form of Char; non-ASCII is returned unchanged, since folding it depends on the locale. */
	inline TCHAR ToLowerAscii(const TCHAR Char)
	{
		return (Char >= TEXT('A') && Char <= TEXT('Z')) ? static_cast<TCHAR>(Char - TEXT('A') + TEXT('a')) : Char;
	}
}
