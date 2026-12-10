// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SurveyTextSanitizer.h"

namespace UE::Survey::SurveyTextSanitizerHelpers::Private
{
	/**
	 * Zero-width and bidirectional-override format characters that should never survive into transported
	 * text. The bidi set is the "Trojan Source" group - it can reorder how a string renders without changing
	 * its logical content, which is misleading in a feedback dashboard. All are BMP code points, so direct
	 * equality works whether TCHAR is 16- or 32-bit.
	 */
	bool IsDisallowedFormatChar(const TCHAR Ch)
	{
		switch (Ch)
		{
		case 0x200B: // zero-width space
		case 0x200C: // zero-width non-joiner
		case 0x200D: // zero-width joiner
		case 0x2060: // word joiner
		case 0xFEFF: // zero-width no-break space / BOM
		case 0x200E: // left-to-right mark
		case 0x200F: // right-to-left mark
		case 0x061C: // arabic letter mark
		case 0x202A: // left-to-right embedding
		case 0x202B: // right-to-left embedding
		case 0x202C: // pop directional formatting
		case 0x202D: // left-to-right override
		case 0x202E: // right-to-left override
		case 0x2066: // left-to-right isolate
		case 0x2067: // right-to-left isolate
		case 0x2068: // first strong isolate
		case 0x2069: // pop directional isolate
			return true;
		default:
			return false;
		}
	}

	/** Control characters to drop. '\t' and '\n' are kept; '\r' is normalized to '\n' before this is called. */
	bool IsStrippedControlChar(const TCHAR Ch)
	{
		if (Ch == TEXT('\n') || Ch == TEXT('\t'))
		{
			return false;
		}
		// C0 controls (incl. NUL), DEL, and C1 controls.
		return (Ch < 0x20) || (Ch == 0x7F) || (Ch >= 0x80 && Ch <= 0x9F);
	}
}

FString SanitizeSurveyFreeText(const FString& In, const int32 MaxLength)
{
	using namespace UE::Survey::SurveyTextSanitizerHelpers::Private;

	FString Result;
	Result.Reserve(In.Len());

	bool bLastWasCarriageReturn = false;
	for (const TCHAR Ch : In)
	{
		// Normalize CR and CRLF to a single '\n'.
		if (Ch == TEXT('\r'))
		{
			Result.AppendChar(TEXT('\n'));
			bLastWasCarriageReturn = true;
			continue;
		}
		if (Ch == TEXT('\n') && bLastWasCarriageReturn)
		{
			bLastWasCarriageReturn = false;
			continue; // the '\n' for this CRLF was already emitted by the '\r'
		}
		bLastWasCarriageReturn = false;

		if (IsStrippedControlChar(Ch) || IsDisallowedFormatChar(Ch))
		{
			continue;
		}
		Result.AppendChar(Ch);
	}

	Result.TrimStartAndEndInline();

	if (MaxLength > 0 && Result.Len() > MaxLength)
	{
		Result = Result.Left(MaxLength);

		// Don't leave a dangling high surrogate from a clamped surrogate pair (UTF-16 TCHAR platforms).
		const TCHAR Last = Result[Result.Len() - 1];
		if (Last >= 0xD800 && Last <= 0xDBFF)
		{
			Result = Result.LeftChop(1);
		}
	}

	return Result;
}
