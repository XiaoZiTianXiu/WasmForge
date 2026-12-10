// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Math/Box2D.h"
#include "Misc/Optional.h"

#include "MetaHumanAreaOfInterest.h"
#include "MetaHumanCalibrationDiagnosticsTypes.h"
#include "UMetaHumanRobustFeatureMatcher.h"

class FMetaHumanCalibrationErrorCalculator;

namespace UE::MetaHuman::CalibrationDiagnostics
{

/** The [Label] prefixes of DiagnoseCalibration's errors, a contract with script and AI callers. */
namespace ErrorLabel
{
	inline constexpr const TCHAR* InvalidCaptureData = TEXT("InvalidCaptureData");
	inline constexpr const TCHAR* InvalidCalibration = TEXT("InvalidCalibration");
	inline constexpr const TCHAR* InvalidOptions = TEXT("InvalidOptions");
	inline constexpr const TCHAR* NoMatchingFrames = TEXT("NoMatchingFrames");
	inline constexpr const TCHAR* NoFeaturesFound = TEXT("NoFeaturesFound");
	inline constexpr const TCHAR* Canceled = TEXT("Canceled");
}

/**
 * The areas of interest as boxes, unset for a zero-size area (the full frame). Unset result, with the reason logged,
 * if an area has a non-finite coordinate, is inverted, or there are more areas than cameras.
 */
TOptional<TArray<TOptional<FBox2D>>> GetAreasOfInterest(const TArray<FMetaHumanAreaOfInterest>& InAreas);

/** Keeps the points whose detected position lies inside the area of every camera that has one, in all of InOutFeatures' arrays. */
void KeepPointsInAreasOfInterest(const TArray<TOptional<FBox2D>>& InAreas, FDetectedFeatures& InOutFeatures);

/** Columns and rows of the grid DiagnoseCalibration reports cells and coverage on, as UMetaHumanDiagnosticsBasedSelector scores. */
inline const FIntPoint DiagnosticsGridSize(8, 8);

/** A requested frame and what happened on it. */
using FFrameStatus = TPair<int32, EMetaHumanCalibrationFrameStatus>;

/**
 * DiagnoseCalibration's error when no frame has features, as label and message: [InvalidCaptureData] naming
 * InUnreadableImagePath if any frame's images could not be read, otherwise [NoFeaturesFound] with how many frames the
 * matcher failed on.
 */
TPair<const TCHAR*, FString> MakeNoFeaturesError(const TArray<FFrameStatus>& InFrameStatuses, const FString& InUnreadableImagePath);

/**
 * DiagnoseCalibration's result from a calculator updated with the features of the frames whose status is
 * FeaturesFound: per-frame and pooled errors per camera and per grid cell, plus FMetaHumanCalibrationErrorAnalysis's
 * scores. InFrameStatuses are all the requested frames, sorted, at least one with features. InGridSize is the
 * calculator's. Each frame's own Cells are filled only if bInIncludeFrameCells; the pooled Cells always are.
 */
FMetaHumanDiagnoseCalibrationResult MakeDiagnoseCalibrationResult(const FMetaHumanCalibrationErrorCalculator& InCalculator,
																  const TArray<FFrameStatus>& InFrameStatuses,
																  const FIntPoint& InGridSize,
																  bool bInIncludeFrameCells);

}
