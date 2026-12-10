// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanCalibrationGeneratorOptions.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MetaHumanCalibrationGeneratorOptions)

float UMetaHumanCalibrationGeneratorOptions::GetMaximumEdgeBlurRatio() const
{
	return MaximumEdgeBlurPercent / 100.0f;
}

TValueOrError<void, FString> UMetaHumanCalibrationGeneratorOptions::CheckOptionsValidity() const
{
	if (PackagePath.Path.IsEmpty())
	{
		return MakeError(TEXT("Package path is empty"));
	}

	if (MaximumEdgeBlurPercent <= 0.0f || MaximumEdgeBlurPercent > 100)
	{
		return MakeError(TEXT("Maximum edge blur percent must be greater than 0 and lower than 100"));
	}

	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	if (SharpnessThreshold_DEPRECATED <= 0.0f)
	{
		return MakeError(TEXT("Sharpness threshold must be greater than zero"));
	}
	PRAGMA_ENABLE_DEPRECATION_WARNINGS

	return MakeValue();
}

TOptional<float> UMetaHumanCalibrationGeneratorOptions::GetLegacySharpnessThresholdPixels() const
{
	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	return SharpnessThreshold_DEPRECATED != DefaultSharpnessThreshold ? TOptional<float>(SharpnessThreshold_DEPRECATED) : TOptional<float>();
	PRAGMA_ENABLE_DEPRECATION_WARNINGS
}

void UMetaHumanCalibrationGeneratorOptions::SetSelectedFrames(TArray<int32> InSelectedFrames)
{
	SelectedFrames = MoveTemp(InSelectedFrames);
}

bool UMetaHumanCalibrationGeneratorOptions::IsSelectedFramesEmpty() const
{
	return SelectedFrames.IsEmpty();
}

PRAGMA_DISABLE_DEPRECATION_WARNINGS
float UMetaHumanCalibrationGeneratorOptions::GetSharpnessThreshold() const
{
	return SharpnessThreshold_DEPRECATED;
}

void UMetaHumanCalibrationGeneratorOptions::SetSharpnessThreshold(float InSharpnessThreshold)
{
	SharpnessThreshold_DEPRECATED = InSharpnessThreshold;
}
PRAGMA_ENABLE_DEPRECATION_WARNINGS