// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CaptureCancellableAsyncResult.h"
#include "MetaHumanAreaOfInterest.h"

#include "MetaHumanCalibrationDiagnosticsTypes.generated.h"

/**
 * Optional settings for DiagnoseCalibration. Pass {} and omitted fields keep the defaults documented below; do not
 * replace omitted numeric fields with zero.
 */
USTRUCT(BlueprintType)
struct FMetaHumanCalibrationDiagnosticsParams
{
	GENERATED_BODY()

	/**
	 * Pixel rectangle of camera A (the first video stream) to diagnose, within the image. A matched feature is kept only if
	 * it lies inside both cameras' areas, so this also removes points from camera B's results. Default: zero size, the
	 * full frame.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MetaHuman|Calibration Diagnostics")
	FMetaHumanAreaOfInterest AreaOfInterestCameraA;

	/**
	 * Pixel rectangle of camera B (the second video stream) to diagnose, within the image. A matched feature is kept only
	 * if it lies inside both cameras' areas, so this also removes points from camera A's results. Default: zero size, the
	 * full frame.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MetaHuman|Calibration Diagnostics")
	FMetaHumanAreaOfInterest AreaOfInterestCameraB;

	/** Largest error, in pixels, for a feature matched between the cameras to be kept. Default: 5.0. Must be greater than 0. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MetaHuman|Calibration Diagnostics")
	double FeatureMatchErrorThreshold = 5.0;

	/**
	 * Whether each frame also reports its own grid Cells. Default: false, which keeps the result small: each frame still
	 * reports its errors and scores, and the cells pooled over all frames are always reported.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MetaHuman|Calibration Diagnostics")
	bool bIncludeFrameCells = false;
};

/** Reprojection errors of a set of points: how far, in pixels, each feature reprojected through the calibration lands from where it was detected. */
USTRUCT(BlueprintType)
struct FMetaHumanCalibrationErrorStatistics
{
	GENERATED_BODY()

	/** Root mean square error, in pixels. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman|Calibration Diagnostics")
	double RMS = 0.0;

	/** Mean error, in pixels. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman|Calibration Diagnostics")
	double Mean = 0.0;

	/** Median error, in pixels. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman|Calibration Diagnostics")
	double Median = 0.0;

	/** 90th percentile error, in pixels. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman|Calibration Diagnostics")
	double P90 = 0.0;

	/** Number of points; the errors are all 0 when it is 0. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman|Calibration Diagnostics")
	int32 PointCount = 0;
};

/**
 * How good a calibration is for one camera, each from 0 (bad) to 1 (good), computed as UMetaHumanDiagnosticsBasedSelector
 * scores calibrations.
 */
USTRUCT(BlueprintType)
struct FMetaHumanCalibrationQualityScores
{
	GENERATED_BODY()

	/**
	 * From the errors: 40% median (1 at 1.0 px or less, 0 at 3.5 px or more), 30% RMS (1.2 to 3.7 px), 20% point count
	 * (1 at 550 points, scaled to the area of interest) and 10% P90 (1.4 to 4.0 px).
	 */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman|Calibration Diagnostics")
	double ErrorScore = 0.0;

	/** Fraction of the grid cells holding at least 10 points with a median error scoring 0.8 or more. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman|Calibration Diagnostics")
	double CoverageScore = 0.0;

	/** 80% ErrorScore plus 20% CoverageScore. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman|Calibration Diagnostics")
	double TotalScore = 0.0;
};

/** One camera's diagnostics, for one frame or for all of them. */
USTRUCT(BlueprintType)
struct FMetaHumanCalibrationCameraDiagnostics
{
	GENERATED_BODY()

	/** Errors of all the camera's points. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman|Calibration Diagnostics")
	FMetaHumanCalibrationErrorStatistics Errors;

	/** Quality scores; for all frames, the mean of the per-frame scores. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman|Calibration Diagnostics")
	FMetaHumanCalibrationQualityScores Scores;

	/**
	 * Errors per cell of a grid laid over the camera's area of interest, row by row (index = Y * columns + X); a cell
	 * without points has PointCount 0. Shows where in the image the error comes from. Always set over all frames; for
	 * one frame, empty unless Params.bIncludeFrameCells.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman|Calibration Diagnostics")
	TArray<FMetaHumanCalibrationErrorStatistics> Cells;
};

/** What happened on one frame. */
UENUM(BlueprintType)
enum class EMetaHumanCalibrationFrameStatus : uint8
{
	/** Features were matched between the cameras; the frame's errors and scores are filled in. */
	FeaturesFound,
	/** The images were read but no features were matched, or none lay inside the areas of interest. Try other frames. */
	NoFeatures,
	/** An image of this frame could not be read: the footage file is missing, unreadable or corrupt. Repair the capture. */
	ImageUnreadable,
	/** The feature matcher failed on this frame; the log has the reason. */
	MatcherFailed
};

/** Diagnostics of one frame. */
USTRUCT(BlueprintType)
struct FMetaHumanCalibrationFrameDiagnostics
{
	GENERATED_BODY()

	/** Frame index shared by both cameras, as passed in. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman|Calibration Diagnostics")
	int32 FrameIndex = 0;

	/** What happened on this frame; unless it is FeaturesFound, the rest is empty. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman|Calibration Diagnostics")
	EMetaHumanCalibrationFrameStatus Status = EMetaHumanCalibrationFrameStatus::NoFeatures;

	/** Errors of both cameras' points together, as the Calibration Diagnostics window's status bar shows them. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman|Calibration Diagnostics")
	FMetaHumanCalibrationErrorStatistics Errors;

	/** Camera A (the first video stream). */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman|Calibration Diagnostics")
	FMetaHumanCalibrationCameraDiagnostics CameraA;

	/** Camera B (the second video stream). */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman|Calibration Diagnostics")
	FMetaHumanCalibrationCameraDiagnostics CameraB;
};

/** Success payload for DiagnoseCalibration. */
USTRUCT(BlueprintType)
struct FMetaHumanDiagnoseCalibrationResult
{
	GENERATED_BODY()

	/**
	 * How well the calibration fits the footage, from 0 (bad) to 1 (good): the mean of the two cameras' TotalScore over
	 * the frames with features, computed as UMetaHumanDiagnosticsBasedSelector ranks calibrations. Frames without features
	 * are left out rather than scored 0, so when comparing calibrations on the same frames, prefer the higher Score only
	 * between results with similar FramesWithFeatures; a calibration that matches fewer frames is worse.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman|Calibration Diagnostics")
	double Score = 0.0;

	/** Errors of every point of every frame with features, both cameras together. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman|Calibration Diagnostics")
	FMetaHumanCalibrationErrorStatistics Errors;

	/** Camera A over every frame with features: its points pooled, the mean of its per-frame scores, its points pooled per cell. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman|Calibration Diagnostics")
	FMetaHumanCalibrationCameraDiagnostics CameraA;

	/** Camera B over every frame with features, as CameraA. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman|Calibration Diagnostics")
	FMetaHumanCalibrationCameraDiagnostics CameraB;

	/** Columns (X) and rows (Y) of the grid behind the Cells and the coverage score: 8 x 8. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman|Calibration Diagnostics")
	FIntPoint GridSize = FIntPoint::ZeroValue;

	/** One entry per requested frame, in ascending frame order (a frame requested twice appears once). */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman|Calibration Diagnostics")
	TArray<FMetaHumanCalibrationFrameDiagnostics> Frames;

	/** Number of Frames whose Status is FeaturesFound. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman|Calibration Diagnostics")
	int32 FramesWithFeatures = 0;
};

//~ Lifecycle (root across the async gap, first-completion-wins), Cancel() and GetProgress() come from
//~ UCaptureCancellableAsyncResult. Kept as a plain comment so it stays out of the model-visible schema.
/**
 * Pending result of DiagnoseCalibration. Cancel() stops the run, which then settles with an Error beginning
 * [Canceled]. GetProgress() is the fraction of frames examined, -1 until their count is known.
 */
UCLASS()
class UMetaHumanDiagnoseCalibrationAsyncResult : public UCaptureCancellableAsyncResult
{
	GENERATED_BODY()

public:

	//~ The base class reflects the property literally named Value into the call's return on success.
	/** Success payload; unset on failure. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman|Calibration Diagnostics")
	FMetaHumanDiagnoseCalibrationResult Value;

	/** Completes successfully. Any thread. */
	bool SetValue(FMetaHumanDiagnoseCalibrationResult&& InValue)
	{
		return MaybeBroadcastSuccessfulCompletion(MoveTemp(InValue), Value);
	}
};
