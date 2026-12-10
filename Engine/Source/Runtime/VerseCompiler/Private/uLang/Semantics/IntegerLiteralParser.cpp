// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "uLang/Semantics/IntegerLiteralParser.h"

#include <cerrno>
#include <climits>
#include <cstdlib>

namespace uLang
{

SParsedIntegerLiteral ParseIntegerLiteralSourceText(const char* SourceText, bool bUseLegacyOctal)
{
	SParsedIntegerLiteral Result;

	// Determine base explicitly. strtoull with base=0 would auto-detect a leading '0' as
	// octal - which is exactly the legacy behavior we either want to opt in to or warn
	// about, depending on bUseLegacyOctal.
	int Base = 10;
	if (SourceText[0] == '0' && (SourceText[1] == 'x' || SourceText[1] == 'X'))
	{
		Base = 16;
	}

	char* StringEnd = nullptr;
	errno = 0;
	const unsigned long long CorrectMagnitude = ::strtoull(SourceText, &StringEnd, Base);
	const bool bCorrectOverflowed = (CorrectMagnitude == ULLONG_MAX) && (errno == ERANGE);

	if (!bUseLegacyOctal)
	{
		Result.Magnitude = static_cast<uint64_t>(CorrectMagnitude);
		Result.bOverflowed = bCorrectOverflowed;
		return Result;
	}

	// Legacy: reparse with base=0 so leading '0' means octal. If the legacy interpretation
	// differs from the version-correct one, set the flag - the analyzer turns this into the
	// deprecated-octal-literal warning at the use site.
	errno = 0;
	const unsigned long long LegacyMagnitude = ::strtoull(SourceText, &StringEnd, 0);
	const bool bLegacyOverflowed = (LegacyMagnitude == ULLONG_MAX) && (errno == ERANGE);

	Result.Magnitude = static_cast<uint64_t>(LegacyMagnitude);
	Result.bOverflowed = bLegacyOverflowed;
	Result.bLegacyOctalUsed = (LegacyMagnitude != CorrectMagnitude);
	return Result;
}

} // namespace uLang
