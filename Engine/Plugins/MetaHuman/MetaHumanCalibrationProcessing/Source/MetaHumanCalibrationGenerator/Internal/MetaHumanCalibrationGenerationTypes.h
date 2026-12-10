// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "CaptureCancellableAsyncResult.h"
#include "Templates/Function.h"
#include "UObject/SoftObjectPath.h"

#include "MetaHumanCalibrationGenerationTypes.generated.h"

/** Stages of a calibration run, reported through FMetaHumanCalibrationCallbacks::OnStageChanged. */
enum class EMetaHumanCalibrationStage : uint8
{
	DetectingPattern,
	Solving,
	CreatingAsset
};

/**
 * Optional caller-controlled progress and cancellation for the UI-free overloads of
 * UMetaHumanCalibrationAutoFrameSelector::Run and UMetaHumanCalibrationGenerator::Process. A default-constructed
 * value runs silently to completion. Presentation (dialogs, notifications) belongs to the caller, not to the
 * operation.
 *
 * OnInitialized is called at most once, before the first OnProgress, with the number of frames to examine.
 * See each overload for the thread its callbacks run on.
 */
struct FMetaHumanCalibrationCallbacks
{
	TFunction<void(EMetaHumanCalibrationStage)> OnStageChanged;
	TFunction<void(int32 /*TotalFrameCount*/)> OnInitialized;
	TFunction<void(int32 /*CompletedFrameCount*/)> OnProgress;
	TFunction<bool()> ShouldCancel;
};

/**
 * The physical chessboard used to record the calibration footage: the board's square counts plus the
 * size of one square in centimeters. REQUIRED - a wrong board makes the solve or detection fail, or
 * silently produce garbage. Do NOT guess; if the dimensions are unknown, ask the user.
 * Must be asymmetric with mixed parity: one dimension odd, one even (e.g. 11x16). Equal or same-parity
 * dimensions (e.g. 10x10, 11x9) fail.
 */
USTRUCT(BlueprintType)
struct FMetaHumanCalibrationBoardConfig
{
	GENERATED_BODY()

	/** Number of squares across the board's width. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MetaHuman|Calibration", meta = (ClampMin = "1", ClampMax = "50"))
	int32 BoardPatternWidth = 11;

	/** Number of squares across the board's height. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MetaHuman|Calibration", meta = (ClampMin = "1", ClampMax = "50"))
	int32 BoardPatternHeight = 16;

	/** Size of one chessboard square in centimeters. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MetaHuman|Calibration")
	float BoardSquareSizeCm = 0.75f;
};

/**
 * A rectangle of a camera's video to search for the chessboard, as fractions of the frame from 0 to 1
 * with (0,0) at the top-left - e.g. MinX 0.5, MaxX 1.0 searches only the right half. Leave at the default
 * full frame (0,0,1,1) unless clutter outside the board's area is causing bad detections.
 */
USTRUCT(BlueprintType)
struct FMetaHumanCalibrationRegionOfInterest
{
	GENERATED_BODY()

	/** Left edge, 0..1 fraction of frame width. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MetaHuman|Calibration", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float MinX = 0.0f;

	/** Top edge, 0..1 fraction of frame height. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MetaHuman|Calibration", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float MinY = 0.0f;

	/** Right edge, 0..1 (must be > MinX). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MetaHuman|Calibration", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float MaxX = 1.0f;

	/** Bottom edge, 0..1 (must be > MinY). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MetaHuman|Calibration", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float MaxY = 1.0f;
};

/**
 * How frames are selected automatically: by ProposeCalibrationFrames, and by GenerateCalibration when SelectedFrames is
 * empty. Pass {} and omitted fields keep the defaults documented below; do not replace omitted numeric fields with zero.
 */
USTRUCT(BlueprintType)
struct FMetaHumanCalibrationFrameSelectionParams
{
	GENERATED_BODY()

	/** Maximum allowed edge blur as a percentage of one chessboard square's width on screen; higher admits more frames.
	 *  Default: 8.0. Must be greater than 0 and no greater than 100. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MetaHuman|Calibration")
	float MaximumEdgeBlurPercent = 8.0f;

	/** Search region for camera A (the first video stream). Default: the full frame. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MetaHuman|Calibration")
	FMetaHumanCalibrationRegionOfInterest RegionCameraA;

	/** Search region for camera B (the second video stream). Default: the full frame. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MetaHuman|Calibration")
	FMetaHumanCalibrationRegionOfInterest RegionCameraB;
};

/**
 * Parameters for GenerateCalibration: the frame selection parameters, plus which frames to solve from and where the
 * calibration asset is created. Pass {} and omitted fields keep the defaults documented below; do not replace omitted
 * numeric fields with zero.
 */
USTRUCT(BlueprintType)
struct FMetaHumanCalibrationGenerateParams : public FMetaHumanCalibrationFrameSelectionParams
{
	GENERATED_BODY()

	/** Name of the created Camera Calibration asset. Default: empty, which derives "CC_" plus the capture asset's name. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MetaHuman|Calibration")
	FString AssetName;

	/** Content Browser path ("/Game/...") where the Camera Calibration asset is created. Default: empty,
	 *  which uses the content folder of the input capture asset. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MetaHuman|Calibration")
	FString PackagePath;

	/** Frames to calibrate with, as frame indices shared by both cameras; pass at least 3. Use the frames the user
	 *  named, or the ones you kept from ProposeCalibrationFrames. Default: empty, which selects frames automatically
	 *  and uses them without review - leave it empty only when the user asks for a fully automatic run. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MetaHuman|Calibration")
	TArray<int32> SelectedFrames;

	/** Save the created calibration asset (with the lens files it creates) and the capture it was added to; nothing else
	 *  is saved. Default: true. If saving fails, the call still succeeds (the asset exists on the capture) and a warning
	 *  is logged; do not retry, save them from the editor. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MetaHuman|Calibration")
	bool bAutoSaveAssets = true;
};

/** Success payload for GenerateCalibration. */
USTRUCT(BlueprintType)
struct FMetaHumanCalibrateResult
{
	GENERATED_BODY()

	/** Reprojection error of the solve in pixels; lower is better. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman|Calibration")
	double RMSError = 0.0;

	/** Object path of the created UCameraCalibration asset. The name gets a "_1" style suffix if one already
	 *  existed, so read it from here rather than predicting it. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman|Calibration")
	FSoftObjectPath CalibrationAssetPath;

	/** The frames requested for the solve: the caller's SelectedFrames, or the automatically selected ones. Where the
	 *  board is not detected in one of them, the solver uses a nearby frame instead or leaves it out. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman|Calibration")
	TArray<int32> FrameIndices;
};

/** Success payload for ProposeCalibrationFrames. */
USTRUCT(BlueprintType)
struct FMetaHumanProposeFramesResult
{
	GENERATED_BODY()

	/**
	 * Candidate frames that show the chessboard clearly enough to calibrate with. They have already passed board
	 * detection in both cameras, the blur limit and the coverage check, so they need no further checks before
	 * GenerateCalibration.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman|Calibration")
	TArray<int32> FrameIndices;

	/** Convenience echo of FrameIndices.Num(). */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman|Calibration")
	int32 FrameCount = 0;
};

/** Whether a frame can be calibrated with, as the Calibration Generator's Select button decides. */
UENUM(BlueprintType)
enum class EMetaHumanCalibrationBoardDetectionStatus : uint8
{
	/** Both cameras see the whole board, sharp enough for MaximumEdgeBlurPercent. Usable for calibration. */
	Detected,
	/** At least one camera does not see the whole board. */
	NotFound,
	/** Both cameras see the board, but at least one exceeds MaximumEdgeBlurPercent. */
	TooBlurry
};

/** The chessboard as found on one frame by DetectCalibrationBoard. */
USTRUCT(BlueprintType)
struct FMetaHumanCalibrationFrameDetection
{
	GENERATED_BODY()

	/** Frame index shared by both cameras, as passed in. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman|Calibration")
	int32 FrameIndex = 0;

	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman|Calibration")
	EMetaHumanCalibrationBoardDetectionStatus Status = EMetaHumanCalibrationBoardDetectionStatus::NotFound;

	/** Whether camera A (the first video stream) sees the whole board, however blurred. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman|Calibration")
	bool bFoundInCameraA = false;

	/** Whether camera B (the second video stream) sees the whole board, however blurred. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman|Calibration")
	bool bFoundInCameraB = false;

	/** Camera A's measured edge blur, in the units of MaximumEdgeBlurPercent; 0 when the board was not found. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman|Calibration")
	float EdgeBlurPercentCameraA = 0.0f;

	/** Camera B's measured edge blur, in the units of MaximumEdgeBlurPercent; 0 when the board was not found. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman|Calibration")
	float EdgeBlurPercentCameraB = 0.0f;

	/**
	 * Camera A's inner corners in pixels of its full-resolution image: (BoardPatternWidth - 1) x (BoardPatternHeight - 1)
	 * points, row by row. Empty when the board was not found.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman|Calibration")
	TArray<FVector2D> CornersCameraA;

	/** Camera B's inner corners, as CornersCameraA. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman|Calibration")
	TArray<FVector2D> CornersCameraB;
};

/** Success payload for DetectCalibrationBoard. */
USTRUCT(BlueprintType)
struct FMetaHumanDetectBoardResult
{
	GENERATED_BODY()

	/** One entry per requested frame, in ascending frame order (a frame requested twice appears once). */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman|Calibration")
	TArray<FMetaHumanCalibrationFrameDetection> Frames;

	/** Number of Frames whose Status is Detected. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman|Calibration")
	int32 DetectedFrameCount = 0;

	/**
	 * Columns (X) and rows (Y) of the coverage grid laid over each camera's image: the Calibration Generator's
	 * Coverage Map setting, as its coverage overlay uses.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman|Calibration")
	FIntPoint CoverageGridSize = FIntPoint::ZeroValue;

	/**
	 * Corners of the Detected frames falling in each of camera A's grid cells, row by row (index = Y * columns + X).
	 * Cells are a whole number of pixels wide and high, so corners in a thin strip at the right and bottom edges of the
	 * image, or exactly on a cell boundary, fall in no cell.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman|Calibration")
	TArray<int32> CoverageCameraA;

	/** As CoverageCameraA, for camera B. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman|Calibration")
	TArray<int32> CoverageCameraB;

	/**
	 * Corners a grid cell needs to count as covered: the Calibration Generator's Number Of Points Threshold setting
	 * (default 50), at which its coverage overlay shows a cell fully green.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman|Calibration")
	int32 CoveredCellCornerCount = 0;

	/** Fraction (0 to 1) of camera A's grid cells holding at least CoveredCellCornerCount corners of the Detected frames. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman|Calibration")
	float CoveredFractionCameraA = 0.0f;

	/** As CoveredFractionCameraA, for camera B. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman|Calibration")
	float CoveredFractionCameraB = 0.0f;
};

//~ Lifecycle (root across the async gap, first-completion-wins), Cancel() and GetProgress() come from
//~ UCaptureCancellableAsyncResult. Kept as a plain comment so it stays out of the model-visible schema.
/**
 * Pending result of GenerateCalibration. Cancel() stops the run, which then settles with an Error beginning [Canceled];
 * a cancel that arrives while the calibration asset is being created is too late and has no effect. GetProgress() is
 * the fraction of the current stage, -1 until its frame count is known: automatic frame selection and chessboard
 * detection are separate stages, so progress restarts from 0 when detection begins.
 */
UCLASS(MinimalAPI)
class UMetaHumanCalibrateAsyncResult : public UCaptureCancellableAsyncResult
{
	GENERATED_BODY()

public:

	//~ The base class reflects the property literally named Value into the call's return on success.
	/** Success payload; unset on failure. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman|Calibration")
	FMetaHumanCalibrateResult Value;

	/** Completes successfully. Any thread. */
	bool SetValue(FMetaHumanCalibrateResult&& InValue);
};

/**
 * Pending result of ProposeCalibrationFrames. Cancel() stops the run, which then settles with an Error beginning
 * [Canceled]. GetProgress() is the fraction of frames examined, -1 until their count is known.
 */
UCLASS(MinimalAPI)
class UMetaHumanProposeFramesAsyncResult : public UCaptureCancellableAsyncResult
{
	GENERATED_BODY()

public:

	//~ The base class reflects the property literally named Value into the call's return on success.
	/** Success payload; unset on failure. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman|Calibration")
	FMetaHumanProposeFramesResult Value;

	/** Completes successfully. Any thread. */
	bool SetValue(FMetaHumanProposeFramesResult&& InValue);
};

/**
 * Pending result of DetectCalibrationBoard. Cancel() stops the run, which then settles with an Error beginning
 * [Canceled]. GetProgress() is the fraction of frames examined, -1 until their count is known.
 */
UCLASS(MinimalAPI)
class UMetaHumanDetectBoardAsyncResult : public UCaptureCancellableAsyncResult
{
	GENERATED_BODY()

public:

	//~ The base class reflects the property literally named Value into the call's return on success.
	/** Success payload; unset on failure. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman|Calibration")
	FMetaHumanDetectBoardResult Value;

	/** Completes successfully. Any thread. */
	bool SetValue(FMetaHumanDetectBoardResult&& InValue);
};
