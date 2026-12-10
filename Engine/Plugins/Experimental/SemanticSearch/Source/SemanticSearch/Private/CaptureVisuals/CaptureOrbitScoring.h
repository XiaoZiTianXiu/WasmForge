// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Math/Color.h"

struct FCaptureVisualsCandidateScore
{
	float Score                = 0.f;
	bool  bAllBlack            = true;
	float WhiteRatio           = 0.f;
	float CoverageScore        = 0.f;
	float VisibilityScore      = 0.f;
	float DepthCVScore         = 0.f;
	float NormalDiversityScore = 0.f;
};

void NormalizeAndScore(TArray<FCaptureVisualsCandidateScore>& Candidates);

FCaptureVisualsCandidateScore ScoreView(
	const TArray<FColor>&       MaskPixels,
	int32 W, int32 H,
	int32 ExpectedRegions,
	const TArray<FLinearColor>& DepthPixels   = {},
	const TArray<FLinearColor>& NormalPixels  = {},
	float CamDistCm   = 0.f,
	int32 MaskThreshold = 30);

FCaptureVisualsCandidateScore ScoreView(
	const TArray<FLinearColor>& FloatMaskPixels,
	int32 W, int32 H,
	int32 NumPrims,
	const TArray<FLinearColor>& DepthPixels  = {},
	const TArray<FLinearColor>& NormalPixels = {},
	float CamDistCm = 0.f);
