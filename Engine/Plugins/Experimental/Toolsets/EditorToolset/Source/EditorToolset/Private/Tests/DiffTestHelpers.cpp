// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DiffTestHelpers.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Internationalization/Regex.h"

namespace UE::EditorToolset::Testing
{
	FString NormalizeDiffForComparison(const FString& Diff)
	{
		TArray<FString> Lines;
		Diff.ParseIntoArray(Lines, TEXT("\n"), false);
		for (int32 Index = 0; Index + 2 < Lines.Num(); ++Index)
		{
			// Left and annotation rows of a triplet grow by the same increment per token; match
			// that when the left row's trailing token was '\r'.
			if (Lines[Index].StartsWith(TEXT("~ [")) && Lines[Index + 1].EndsWith(TEXT("\r")))
			{
				Lines[Index + 2].LeftChopInline(1);
			}
		}
		const FString WithoutCarriageReturns = FString::Join(Lines, TEXT("\n")).Replace(TEXT("\r"), TEXT(""));
		const FRegexPattern LineNumberPattern(TEXT("\\[[ 0-9]*\\|[ 0-9]*\\]"));
		FRegexMatcher Matcher(LineNumberPattern, WithoutCarriageReturns);
		FString Result;
		int32 LastEnd = 0;
		while (Matcher.FindNext())
		{
			Result += WithoutCarriageReturns.Mid(LastEnd, Matcher.GetMatchBeginning() - LastEnd);
			Result += TEXT("[ LINE | LINE ]");
			LastEnd = Matcher.GetMatchEnding();
		}
		Result += WithoutCarriageReturns.Mid(LastEnd);
		return Result;
	}
}

#endif // WITH_DEV_AUTOMATION_TESTS
