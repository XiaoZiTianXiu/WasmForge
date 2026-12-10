// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

namespace UE::GraphDsl
{
	// Shared default comment-box title size; non-default sizes use the fifth tag slot.
	inline constexpr int32 DefaultCommentFontSize = 18;

	// Parsed comment-box header. Dialects separately decide which forms it contains.
	struct FDslCommentHeader
	{
		FString Text;
		FLinearColor Color = FLinearColor::White;
		int32 FontSize = DefaultCommentFontSize;
		// 1-based source line; zero when unavailable.
		int32 Line = 0;
		// Distinguishes an explicit white tag from an untagged header with a domain default.
		bool bHasTag = false;
		// Leading semicolon count: ';' is depth 1 and ';;' is depth 2.
		int32 Depth = 1;
	};

	// Parses one complete decimal token. Named infinity and NaN spellings are rejected.
	GRAPHDSL_API bool ParseStrictTagNumber(const FString& Token, float& OutValue);

	/**
	 * Consumes a leading tag containing three to five numbers. For an invalid tag, OutLabel receives
	 * the original line while color and font size remain unchanged. The fifth slot rounds and clamps
	 * the font size to at least one.
	 */
	GRAPHDSL_API bool SplitCommentColorTag(const FString& Line, FLinearColor& OutColor, int32& OutFontSize, FString& OutLabel);

	// Parses one header without interpreting semicolon depth and records its source line.
	GRAPHDSL_API FDslCommentHeader MakeCommentHeader(const TArray<FString>& Lines, int32 Line);

	/** Splits consecutive comment lines into one header for each run of equal semicolon depth. Each
	 *  header parses its own color tag. */
	GRAPHDSL_API TArray<FDslCommentHeader> MakeCommentHeaders(const TArray<FString>& Lines, int32 Line);

	/** Encodes a box as trimmed own-line comments. Non-default size emits all five tag slots.
	 * Colors use %.4g, so high-precision values may change once before becoming text-stable. */
	GRAPHDSL_API TArray<FString> BuildCommentHeaderLines(const FString& CommentText, const FLinearColor& Color, int32 FontSize, const FLinearColor& DefaultColor, int32 Depth = 1);
}
