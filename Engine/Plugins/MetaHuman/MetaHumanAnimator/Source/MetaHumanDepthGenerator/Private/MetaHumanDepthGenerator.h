// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "ToolsetCore/ToolsetProvider.h"

#include "Widgets/MetaHumanGenerateDepthWindowOptions.h"
#include "MetaHumanDepthGeneratorTypes.h"

#include "CaptureData.h"
#include "CameraCalibration.h"

#include "MetaHumanDepthGenerator.generated.h"

class UMetaHumanGenerateDepthAsyncResult;

/**
 * Generates per-frame stereo depth for UFootageCaptureData assets.
 *
 * GenerateFootageDepth runs the whole generation in one asynchronous call that keeps the editor responsive, shows
 * progress and can be canceled. Process is the editor path: it blocks with a progress dialog and reports the outcome
 * in message boxes; the overload without options first asks for them in a dialog.
 */
UCLASS(BlueprintType, Blueprintable)
class UMetaHumanDepthGenerator : public UObject, public IToolsetProvider
{
	GENERATED_BODY()

public:

	bool Process(UFootageCaptureData* InFootageCaptureData);

	UFUNCTION(BlueprintCallable, Category = "MetaHuman | DepthGenerator")
	bool Process(UFootageCaptureData* InFootageCaptureData, UMetaHumanGenerateDepthWindowOptions* InOptions);

	/**
	 * Generate depth frames for a stereo capture and point the capture at the resulting depth assets. The capture
	 * must already contain two camera image sequences. Use when a downstream step reports that a capture has no
	 * depth. Wait for this call to resolve; it returns the created asset paths, frame directory and frame count.
	 * Each successful call CREATES a new, uniquely named depth image-sequence asset and a new depth calibration
	 * asset derived from the source calibration, then repoints the capture at both. Nothing is overwritten or
	 * removed; see bReplaceExistingDepth. Because names are made unique automatically, calling this a second time
	 * does NOT re-check or repair the first call - it writes a second full frame set to disk and creates a second
	 * asset. Never re-run to verify; read the paths from the previous call's result.
	 * Failures carry a classified [Label]-prefixed reason in the result's Error string:
	 *   [InvalidCaptureData] Pass the capture asset to generate depth for.
	 *   [NotStereoFootage] Fix the capture's camera views; do not retry unchanged.
	 *   [FaceTrackerPluginMissing] The depth processing plugin must be enabled first.
	 *   [CalibrationMissing] No calibration was passed and the capture has none; ask the user for one.
	 *   [CalibrationNotStereo] Ask the user for a calibration describing at least two cameras.
	 *   [InvalidOptions] [InvalidOutputPath] Fix the named argument. The depth asset's content folder must be a
	 *              writable project or plugin content folder.
	 *   [DepthAlreadyExists] Obtain approval before passing bReplaceExistingDepth=true.
	 *   [GenerationInProgress] Wait for the existing call; do not redispatch.
	 *   [Canceled] Stopped before completion; incomplete frames were cleaned up. Do not retry unless asked. A cancel
	 *              after the last frame is too late: the call then succeeds.
	 *   [PipelineFailed] The reconstruction failed on this input; an unchanged retry will fail.
	 *   [AssetCreationFailed] Fix the content folder permissions or source-control lock, then retry once.
	 * PipelineFailed and AssetCreationFailed may occur after frames are written: the frames are cleaned up, but a
	 * partially created asset may remain. On every failure the capture is left exactly as it was.
	 *
	 * @param CaptureData            REQUIRED stereo UFootageCaptureData asset. Do not guess if the user's intended
	 *                               capture is ambiguous. The two camera image sequences must have compatible frame
	 *                               rates; incompatible ones fail [PipelineFailed].
	 * @param CameraCalibration      Optional stereo calibration to generate from. Pass null (None) to use the capture's
	 *                               own calibration, as the editor does; pass one only when the user names it. It must
	 *                               describe at least two cameras. Cameras match by CameraId metadata where available,
	 *                               otherwise by position; a calibration whose camera order does not match the
	 *                               capture can produce wrong depth without an error. It is never assigned to the
	 *                               capture itself - a new depth calibration derived from it is.
	 * @param bReplaceExistingDepth  REQUIRED safety decision. Pass false unless the user explicitly approves
	 *                               superseding existing depth. When false and depth already exists, the call fails
	 *                               [DepthAlreadyExists] before writing anything. When true, only the capture's
	 *                               references change; superseded assets remain in the content browser.
	 * @param Options                Optional; pass {} for the documented defaults. See FMetaHumanDepthGenerationOptions.
	 * @return A pending async result. Read Error first: when empty, Value carries FMetaHumanDepthGenerationResult.
	 *         From Python, Cancel() and GetProgress() on the result stop the run and report its progress.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "MetaHuman|Depth")
	static UMetaHumanGenerateDepthAsyncResult* GenerateFootageDepth(
		UFootageCaptureData* CaptureData,
		UCameraCalibration* CameraCalibration,
		bool bReplaceExistingDepth,
		FMetaHumanDepthGenerationOptions Options = FMetaHumanDepthGenerationOptions());
};
