// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

// Shared mapping of an NPS score button's position onto an 11-stop emoji/color curve, so both the
// score widget and the back-button "score chip" render a clicked score identically. Mapping by
// normalized position (not literal value) keeps endpoints + a centered middle for shorter scales.
namespace SurveyScoreCurve
{
	inline int32 IndexForPosition(int32 Index, int32 Count)
	{
		if (Count <= 1)
		{
			return 5; // single value -> middle of the curve
		}
		const float T = static_cast<float>(Index) / static_cast<float>(Count - 1);
		return FMath::Clamp(FMath::RoundToInt(T * 10.0f), 0, 10);
	}

	inline FLinearColor Color(int32 CurveIndex)
	{
		// Red -> orange -> yellow -> green (salvaged/extended from the prior widget's hand-tuned ramp).
		static const FLinearColor Colors[11] =
		{
			{ 0.678f, 0.180f, 0.180f, 1.0f }, { 0.678f, 0.239f, 0.239f, 1.0f }, { 0.678f, 0.356f, 0.239f, 1.0f },
			{ 0.678f, 0.478f, 0.239f, 1.0f }, { 0.678f, 0.612f, 0.239f, 1.0f }, { 0.749f, 0.694f, 0.369f, 1.0f },
			{ 0.667f, 0.722f, 0.373f, 1.0f }, { 0.565f, 0.698f, 0.251f, 1.0f }, { 0.565f, 0.698f, 0.251f, 1.0f },
			{ 0.408f, 0.698f, 0.251f, 1.0f }, { 0.251f, 0.698f, 0.282f, 1.0f },
		};
		return Colors[FMath::Clamp(CurveIndex, 0, 10)];
	}

	inline FText Emoji(int32 CurveIndex)
	{
		// Unicode emoji - requires an emoji-capable font (e.g. Segoe UI Emoji on Windows).
		static const TCHAR* Faces[11] =
		{
			TEXT("\U0001F620"), TEXT("\U0001F61E"), TEXT("\U0001F615"), TEXT("\U0001F61F"), TEXT("\U0001F610"),
			TEXT("\U0001F642"), TEXT("\U0001F642"), TEXT("\U0001F60A"), TEXT("\U0001F60A"), TEXT("\U0001F603"),
			TEXT("\U0001F604"),
		};
		return FText::FromString(Faces[FMath::Clamp(CurveIndex, 0, 10)]);
	}
}
