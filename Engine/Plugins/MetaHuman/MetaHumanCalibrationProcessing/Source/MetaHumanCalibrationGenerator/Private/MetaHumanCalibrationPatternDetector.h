// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"

#include "Containers/Map.h"
#include "Misc/Optional.h"

#include "MetaHumanStereoCalibrator.h"

#include "Async/StopToken.h"

class FMetaHumanCalibrationPatternDetector
{
private:

	struct FPrivateToken {};

public:

	using FDetectedFrame = TMap<FString, TArray<FVector2D>>;
	using FDetectedFrames = TMap<int32, FDetectedFrame>;

	struct FPatternInfo
	{
		int32 Width;
		int32 Height;
		float SquareSize;
	};

	struct FCameraInfo
	{
		FString Name;
		FIntVector2 Dimensions;
	};

	struct FSharpnessCriterion
	{
		float MaximumEdgeBlurRatio = 0.f;
		TOptional<float> LegacyAbsolutePixelThreshold;
	};

	/** Why a frame did or did not yield a usable board. */
	enum class EOutcome : uint8
	{
		Detected,
		NotFound,
		TooBlurry,
		ImageUnreadable
	};

	/** One camera's part of a frame's diagnosis. */
	struct FCameraDiagnosis
	{
		bool bFound = false;
		/** Corners in full-resolution pixels; empty when the board was not found. */
		TArray<FVector2D> Corners;
		/** Edge blur over the median square pitch, the ratio FSharpnessCriterion::MaximumEdgeBlurRatio limits; unset when not found. */
		TOptional<double> EdgeBlurRatio;
		bool bImageReadable = true;
	};

	struct FFrameDiagnosis
	{
		EOutcome Outcome = EOutcome::NotFound;
		FCameraDiagnosis First;
		FCameraDiagnosis Second;
	};

	DECLARE_DELEGATE_OneParam(FProgressReporter, double);

	using FFramePaths = TPair<FString, FString>;
	DECLARE_DELEGATE_RetVal_TwoParams(TOptional<FFramePaths>, FOnFailureFrameProvider, const FFramePaths&, int32);

	static TUniquePtr<FMetaHumanCalibrationPatternDetector> CreateFromExistingCalibrator(
		TSharedPtr<UE::Wrappers::FMetaHumanStereoCalibrator> InStereoCalibrator,
		const FPatternInfo& InPatternInfo);
	static TUniquePtr<FMetaHumanCalibrationPatternDetector> CreateFromNew(const FPatternInfo& InBoardInfo, const TArray<FCameraInfo>& InCameras, float InScale);

	FMetaHumanCalibrationPatternDetector(
		FPrivateToken,
		TSharedPtr<UE::Wrappers::FMetaHumanStereoCalibrator> InStereoCalibrator,
		const FPatternInfo& InPatternInfo,
		TOptional<float> InScale = {});

	void SetOnProgressReporter(FProgressReporter InProgressReporter);
	void SetMaximumNumberOfThreads(int32 InMaximumNumberOfThreads);
	void SetStopToken(UE::CaptureManager::FStopToken InStopToken);

	FDetectedFrames DetectPatterns(const TPair<FString, FString>& InCameraNames,
								   const TPair<TArray<FString>, TArray<FString>>& InFilteredFrames,
								   const FSharpnessCriterion& InSharpnessCriterion,
								   FOnFailureFrameProvider InOnFailureFrameProvider = nullptr);

	TOptional<FDetectedFrame> DetectPattern(const TPair<FString, FString>& InCameraNames,
											const TPair<FString, FString>& InFramePath,
											const FSharpnessCriterion& InSharpnessCriterion);

	/** DetectPattern, also reporting why a frame was rejected, each camera's corners and its edge blur. Safe to call from several threads at once. */
	FFrameDiagnosis DiagnosePattern(const TPair<FString, FString>& InCameraNames,
									const TPair<FString, FString>& InFramePath,
									const FSharpnessCriterion& InSharpnessCriterion);

private:

	TSharedPtr<UE::Wrappers::FMetaHumanStereoCalibrator> StereoCalibrator;
	TOptional<float> Scale;
	int32 PatternWidth = 0;
	int32 PatternHeight = 0;

	FProgressReporter ProgressReporter;
	int32 MaximumNumberOfThreads = 4;
	TOptional<UE::CaptureManager::FStopToken> StopToken;
};