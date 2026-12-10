// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "uLang/Common/Common.h"
#include <cstdint>

namespace uLang
{
	/// Result of parsing a Verse integer literal's source text.
	struct SParsedIntegerLiteral
	{
		/// Unsigned magnitude. Sign handling is the caller's responsibility - Verse parses
		/// negative integer literals as unary `-` applied to a positive literal.
		uint64_t Magnitude = 0;

		/// True if the source overflowed uint64_t. The Magnitude field is unspecified in
		/// that case; callers should treat as an error.
		bool bOverflowed = false;

		/// True only when bUseLegacyOctal was set and the legacy-octal interpretation
		/// produced a different value than the modern (no-octal) interpretation - i.e. the
		/// literal had a leading '0' that would have parsed as octal under the old rules.
		/// Semantic-analyzer callers emit WarnSemantic_DeprecatedOctalLiteral when this is
		/// set; other callers can ignore it.
		bool bLegacyOctalUsed = false;
	};

	/// Pure parse of a Verse integer literal source string into a uint64_t magnitude.
	/// Handles the hex prefix (0x/0X) and the legacy-octal compatibility behavior; does not
	/// emit diagnostics. Mirrors the parsing logic used by SemanticAnalyzer's
	/// AnalyzeNumberLiteral so that out-of-band callers (e.g. attribute-value extraction
	/// during Deferred_ValidateAttributes, before the literal has been formally analyzed)
	/// agree with the analyzer on what the source text means.
	///
	/// @param SourceText      null-terminated source string from Vst::IntLiteral::GetSourceText()
	/// @param bUseLegacyOctal pass true when the enclosing package's _EffectiveVerseVersion
	///                        is below Verse::Version::NoOctalLiterals; false otherwise.
	VERSECOMPILER_API SParsedIntegerLiteral ParseIntegerLiteralSourceText(
		const char* SourceText,
		bool bUseLegacyOctal);
}
