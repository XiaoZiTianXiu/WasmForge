// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"
#include "CaptureData.h"

#include "MetaHumanRobustFeatureMatcher.h"
#include "MetaHumanCalibrationDiagnosticsOptions.h"
#include "MetaHumanCalibrationDiagnosticsTypes.h"
#include "ToolsetCore/ToolsetProvider.h"

#include "UMetaHumanRobustFeatureMatcher.generated.h"

USTRUCT(BlueprintType, Blueprintable)
struct FCameraPoints
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MetaHuman | Calibration Diagnostics")
	TArray<FVector2D> Points;
};

USTRUCT(BlueprintType, Blueprintable)
struct FDetectedFeatures
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MetaHuman | Calibration Diagnostics")
	int32 FrameIndex = INDEX_NONE;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MetaHuman | Calibration Diagnostics")
	TArray<FVector> Points3d;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MetaHuman | Calibration Diagnostics")
	TArray<FCameraPoints> CameraPoints;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MetaHuman | Calibration Diagnostics")
	TArray<FCameraPoints> Points3dReprojected;

	bool IsValid() const;
};

/**
 * MetaHuman Calibration Diagnostics: how well a stereo Camera Calibration fits footage. Features are matched between
 * the two cameras, triangulated and reprojected through the calibration; the reprojection error is how far, in pixels,
 * each lands from where it was detected.
 *
 * DiagnoseCalibration runs this over chosen frames in one asynchronous call and returns the error statistics and
 * quality scores. Step by step (C++, Python, Blueprint): Init with the capture and options, then DetectFeatures and
 * GetFeatures per frame for the raw points.
 */
UCLASS(BlueprintType, Blueprintable)
class UMetaHumanRobustFeatureMatcher : public UObject, public IToolsetProvider
{
	GENERATED_BODY()
public:

	UMetaHumanRobustFeatureMatcher();

	/**
	 * Measure how well a stereo Camera Calibration fits footage, as the Calibration Diagnostics window does, on chosen
	 * frames. Changes nothing. Returns a 0 to 1 Score (higher is better; see its doc before comparing calibrations), the
	 * reprojection errors in pixels (RMS, mean, median, P90) for both cameras and for each, and each camera's errors per
	 * cell of an 8 x 8 grid to show where in the image the error comes from - for each frame and over all of them
	 * (per-frame cells only with Params.bIncludeFrameCells).
	 * Each frame carries a Status: a frame without features says whether none were matched, its images could not be read,
	 * or the matcher failed.
	 * Failures carry a classified [Label]-prefixed reason in the result's Error string:
	 *   [InvalidCaptureData] [NoMatchingFrames] Fix the capture asset, not this call; includes footage images that could
	 *                        not be read on every frame.
	 *   [InvalidCalibration] The calibration is missing or does not match the capture's cameras; pass the right one.
	 *   [InvalidOptions] Fix the named argument.
	 *   [NoFeaturesFound] No frame matched any features; try other frames, or check the calibration belongs to this capture.
	 *   [Canceled] The run was stopped; nothing was changed. Do not retry unless asked.
	 *
	 * @param CaptureData        The stereo UFootageCaptureData asset to diagnose.
	 * @param CameraCalibration  The UCameraCalibration to measure, for example the one GenerateCalibration created or one
	 *                           of the capture's CameraCalibrations. REQUIRED.
	 * @param FrameIndices       Frames to examine, as frame indices shared by both cameras (0 to the shared frame count - 1).
	 *                           At least one. Each frame takes a few seconds.
	 * @param Params             Optional; see FMetaHumanCalibrationDiagnosticsParams for defaults.
	 * @return A pending async result. Read Error first: when empty, Value carries the scores and errors.
	 *         From Python, Cancel() and GetProgress() on the result stop the run and report its progress.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "MetaHuman|Calibration Diagnostics")
	static UMetaHumanDiagnoseCalibrationAsyncResult* DiagnoseCalibration(
		UFootageCaptureData* CaptureData,
		UCameraCalibration* CameraCalibration,
		TArray<int32> FrameIndices,
		FMetaHumanCalibrationDiagnosticsParams Params = FMetaHumanCalibrationDiagnosticsParams());

	/**
	 * Prepares matching for a stereo capture. Reads the options now; later changes to them need another Init.
	 * Fails if an area of interest is inverted or not finite, there are more areas than cameras, or the two image
	 * sequences have the same camera ID. Any failure leaves the matcher
	 * uninitialized, even if an earlier Init succeeded.
	 */
	UFUNCTION(BlueprintCallable, Category = "MetaHuman | Calibration Diagnostics")
	bool Init(UFootageCaptureData* InCaptureData, UMetaHumanCalibrationDiagnosticsOptions* InOptions);

	UFUNCTION(BlueprintCallable, Category = "MetaHuman | Calibration Diagnostics")
	bool DetectFeatures(int64 InFrame);

	/**
	 * The features detected for InFrame. With areas of interest set at Init, only the points whose detected position lies
	 * inside every camera's area are returned; the arrays stay parallel, one entry per point.
	 */
	UFUNCTION(BlueprintCallable, Category = "MetaHuman | Calibration Diagnostics")
	FDetectedFeatures GetFeatures(int64 InFrame);

	UFUNCTION(BlueprintCallable, Category = "MetaHuman | Calibration Diagnostics")
	TArray<FString> GetImagePaths(const FString& InCameraName);

	UFUNCTION(BlueprintCallable, Category = "MetaHuman | Calibration Diagnostics")
	TArray<FString> GetCameraNames() const;

	UFUNCTION(BlueprintCallable, Category = "MetaHuman | Calibration Diagnostics")
	TArray<FIntVector2> GetImageSizes() const;

private:

	/** Why DetectFeatures did or did not detect features on a frame. */
	enum class EDetectResult : uint8
	{
		Detected,
		NotInitialized,
		FrameOutOfRange,
		ImageUnreadable,
		MatcherFailed
	};

	/** DetectFeatures with the reason; OutUnreadableImagePath is set for ImageUnreadable. */
	EDetectResult DetectFeaturesWithResult(int64 InFrame, FString* OutUnreadableImagePath = nullptr);

	TMap<FString, TArray<FString>> StereoPairImagePaths;
	TMap<FString, FIntVector2> StereoPairImageSizes;

	/** Area of interest per camera, in camera order; unset means the full frame. */
	TArray<TOptional<FBox2D>> AreasOfInterest;
	TSharedPtr<UE::Wrappers::FMetaHumanRobustFeatureMatcher> FeatureMatcher;
};