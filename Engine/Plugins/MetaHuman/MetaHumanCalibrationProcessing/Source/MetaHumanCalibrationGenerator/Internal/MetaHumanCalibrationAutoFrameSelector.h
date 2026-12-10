// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CaptureData.h"
#include "Templates/ValueOrError.h"
#include "ToolsetCore/ToolsetProvider.h"

#include "MetaHumanCalibrationGenerator.h"
#include "MetaHumanCalibrationGeneratorConfig.h"
#include "MetaHumanCalibrationGeneratorOptions.h"
#include "MetaHumanCalibrationGenerationTypes.h"

#include "MetaHumanCalibrationAutoFrameSelector.generated.h"

#define UE_API METAHUMANCALIBRATIONGENERATOR_API

/**
 * Selects the frames of calibration-board footage that show the chessboard clearly enough to calibrate with.
 *
 * ProposeCalibrationFrames is the first step of a calibration whose frames the user has not named: propose frames,
 * prune them, then pass them to MetaHumanCalibrationGenerator.GenerateCalibration.
 */
UCLASS(MinimalAPI, BlueprintType, Blueprintable)
class UMetaHumanCalibrationAutoFrameSelector : public UObject, public IToolsetProvider
{
	GENERATED_BODY()

public:

	/**
	 * Selects frames for calibration, showing the editor's progress dialog with a Cancel button when called on the
	 * game thread. Returns an empty array on failure or cancel; the reason is logged.
	 */
	UFUNCTION(BlueprintCallable, Category = "MetaHuman | Calibration Frame Selector")
	UE_API TArray<int32> Run(const UFootageCaptureData* InCaptureData,
							 const UMetaHumanCalibrationGeneratorConfig* InConfig, 
							 const UMetaHumanCalibrationGeneratorOptions* InOptions);

	/**
	 * Selects frames for calibration without any UI. Blocks until selection finishes or InCallbacks.ShouldCancel
	 * returns true (error code Canceled). Callable from any thread; the callbacks run on the calling thread.
	 * The returned frames may be fewer than a solve needs; callers decide what is enough.
	 */
	UE_API TValueOrError<TArray<int32>, FMetaHumanCalibrationGeneratorError> Run(const UFootageCaptureData* InCaptureData,
																				 const UMetaHumanCalibrationGeneratorConfig* InConfig,
																				 const UMetaHumanCalibrationGeneratorOptions* InOptions,
																				 const FMetaHumanCalibrationCallbacks& InCallbacks);

	/**
	 * Run automatic frame selection over a capture and return the CANDIDATE frames that show the chessboard
	 * clearly enough to calibrate with, as a list of frame indices you can reason over and edit.
	 * Read-only: creates NO asset and does not calibrate. Call this before
	 * MetaHumanCalibrationGenerator.GenerateCalibration unless the user named the frames: drop any redundant or
	 * low-value frames from FrameIndices, then pass the frames you keep in GenerateCalibration's Params.SelectedFrames.
	 * The returned frames have already passed board detection in both cameras, the blur limit (MaximumEdgeBlurPercent)
	 * and the coverage check: pass them straight to GenerateCalibration, with no further checks such as
	 * DetectCalibrationBoard.
	 * The two cameras may differ in resolution, frame rate and start timecode; frame indices refer to the frames
	 * both cameras share once aligned by timecode.
	 * Failures carry a classified [Label]-prefixed reason in the result's Error string:
	 *   [InvalidCaptureData] [ZeroOrBadFrameRate] [FrameResolutionFailed] [NoMatchingFrames] Fix the capture asset, not this call.
	 *   [InvalidBoardConfig] [InvalidOptions] Fix the named argument.
	 *   [ChessboardNotFound] The footage cannot be calibrated as-is; follow the message's advice.
	 *   [Canceled] The user canceled. Do not retry unless asked.
	 *
	 * @param CaptureData    The stereo UFootageCaptureData asset to scan for candidate frames.
	 * @param BoardConfig    The real chessboard used to record the footage - see FMetaHumanCalibrationBoardConfig.
	 *                       REQUIRED; do NOT guess or pass an empty or symmetrical board.
	 * @param Params         Optional; see FMetaHumanCalibrationFrameSelectionParams for defaults.
	 * @return A pending async result. Read Error first: when empty, Value carries the candidate frame indices.
	 *         From Python, Cancel() and GetProgress() on the result stop the run and report its progress.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "MetaHuman|Calibration")
	static UE_API UMetaHumanProposeFramesAsyncResult* ProposeCalibrationFrames(
		UFootageCaptureData* CaptureData,
		FMetaHumanCalibrationBoardConfig BoardConfig,
		FMetaHumanCalibrationFrameSelectionParams Params = FMetaHumanCalibrationFrameSelectionParams());
};

#undef UE_API
