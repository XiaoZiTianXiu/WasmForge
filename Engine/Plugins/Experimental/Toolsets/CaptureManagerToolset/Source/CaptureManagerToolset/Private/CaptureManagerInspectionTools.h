// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "ToolsetRegistry/ToolsetDefinition.h"

#include "CaptureManagerInspectionTypes.h"
#include "Results/CaptureManagerInspectionAsyncResult.h"

#include "CaptureManagerInspectionTools.generated.h"

class UFootageCaptureData;

/**
 * Read-only inspection tools for the Capture Manager chain: inspect a take before ingest, then inspect
 * the resulting FootageCaptureData asset after the selected ingest verb completes. No tool creates or
 * modifies assets.
 */
UCLASS(BlueprintType, Hidden)
class UCaptureManagerInspectionTools : public UToolsetDefinition
{
	GENERATED_BODY()

public:

	/**
	 * Inspects capture content on disk before ingest and reports its frame rate, timecode, and stream layout.
	 * Use after ScanForTakes when you need the values inside a take rather than just which files exist - for a
	 * .cptake entry ScanForTakes leaves the file arrays empty, and this tool reads the manifest instead.
	 * Accepts a video file (.mp4, .mov, .avi, .mkv, .webm), a .cptake file, a directory containing exactly one
	 * .cptake, a recognized take directory, or a take metadata JSON file. A directory holding more than one
	 * .cptake fails with AmbiguousArchive; pass the chosen archive path explicitly.
	 * A video file is inspected on its own as MonoVideo footage, ignoring every other file in its directory;
	 * Slate is then the file name and TakeNumber is 1, matching MonoVideo ingest defaults.
	 * Read-only: creates no assets, and is safe to call repeatedly on the same path.
	 *
	 * Frame rate and start timecode are mandatory - when either cannot be resolved for a video stream the
	 * result reports it as missing or invalid rather than substituting a value. Frame count, resolution,
	 * orientation, created at, and audio presence are optional; absent values use their native defaults.
	 * Frame rates that are implausible or look like an uninitialised default are flagged rather than
	 * accepted, and disagreements between cameras are reported as findings.
	 *
	 * This inspection reads from the file system, so unlike ScanForTakes it returns a pending result.
	 *
	 * @param TakePath    Absolute path to a video file, .cptake file, take directory, or take metadata JSON file.
	 * @return A pending result that returns Value with field-level Findings on successful inspection, or
	 *         completes with a classified call-level Error for path, archive, and route failures.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "CaptureManager|Inspection")
	static UCaptureManagerInspectionAsyncResult* InspectCapturedTake(const FString& TakePath);

	/**
	 * Inspects a FootageCaptureData asset that has already been ingested and reports its stream layout.
	 * Use after any ingest tool to confirm what actually landed in the asset, or on an existing asset when
	 * you need its image, depth, audio, and calibration references.
	 * Read-only: creates no assets, and nothing beyond the supplied asset is loaded.
	 * This is near-instant, so like IngestCalibrationFile it returns its result directly.
	 *
	 * Values that would require decoding the source media are not populated by this asset-graph inspection;
	 * they are not guessed from asset defaults. Check the findings for truncation.
	 *
	 * @param CaptureData    The ingested FootageCaptureData asset to inspect. Required - omitting it
	 *                       fails with InvalidCaptureData.
	 * @return The inspection result, including any error and a suggested next action.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "CaptureManager|Inspection")
	static FCaptureManagerFootageCaptureInspection InspectFootageCapture(UFootageCaptureData* CaptureData);

	/**
	 * Reads one decoded camera frame from an already-ingested FootageCaptureData asset for visual review.
	 * Use when asked to describe or inspect capture content (e.g., checking composition, verifying if a frame
	 * contains a full body vs. face only, or evaluating expressions to select a neutral frame).
	 *
	 * This returns a single still image, not continuous video or audio. To evaluate motion or select a neutral
	 * frame across a take, sample representative frame indices across the sequence via separate calls.
	 *
	 * @param CaptureData    The ingested FootageCaptureData asset. Required.
	 * @param CameraIndex    Zero-based camera index into the arbitrary-length CaptureData->ImageSequences
	 *                       array (e.g., 0 for mono, 0/1 for stereo, or higher for multi-camera rigs).
	 *                       Reads RGB image sequences only; depth sequences are not accessed by this tool.
	 * @param FrameIndex     Zero-based index into the image files on disk, sorted by filename frame number
	 *                       (0 is the first file). It is not a timecode or take frame number.
	 * @param MaxEdgePixels  Longest edge clamp for the returned image (128 to 2048, Default: 512). The default
	 *                       is sized for vision model inspection without excessive payload overhead.
	 * @return Pending result object. Value is present only on success, containing the decoded frame image and
	 *         its source identity. On failure, Value is not populated and the result completes with an error:
	 *         InvalidCaptureData, CameraIndexOutOfRange, and InvalidImageSequence fail immediately on game-thread
	 *         validation; SequenceDirectoryNotFound, NoImagesFound, FrameIndexOutOfRange, FileReadFailed,
	 *         UnsupportedImageFormat, ImageDecodeFailed, and ImageEncodeFailed are reported when the result
	 *         resolves asynchronously.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "CaptureManager|Inspection")
	static class UCaptureManagerFrameReadAsyncResult* ReadFootageCaptureFrame(
		UFootageCaptureData* CaptureData,
		int32 CameraIndex,
		int32 FrameIndex,
		int32 MaxEdgePixels = 512);
};
