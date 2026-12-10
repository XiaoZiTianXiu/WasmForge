// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AsyncFunctionResult/AsyncFunctionResult.h"
#include "ToolsetRegistry/ToolsetImage.h"

#include "CaptureManagerFrameReadAsyncResult.generated.h"

/** One decoded camera frame and the source identity needed to compare it with other frames. */
USTRUCT(BlueprintType)
struct FCaptureManagerFrameReadValue
{
	GENERATED_BODY()

	/** Zero-based camera index in UFootageCaptureData::ImageSequences. Default: INDEX_NONE. */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Inspection")
	int32 CameraIndex = INDEX_NONE;

	/**
	 * Camera label for CameraIndex, identical to the CameraName InspectFootageCapture reports for that image
	 * sequence. This is the camera name recorded on the image sequence at ingest, otherwise "Camera <index>".
	 * Default: empty.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Inspection")
	FString CameraName;

	/** Zero-based position in the numerically sorted image-file list. This is not the filename suffix. Default: INDEX_NONE. */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Inspection")
	int32 FrameIndex = INDEX_NONE;

	/** Source image filename, without its directory. Default: empty. */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Inspection")
	FString SourceFileName;

	/** Width of the returned image after any downscale. Default: 0. */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Inspection")
	int32 Width = 0;

	/** Height of the returned image after any downscale. Default: 0. */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Inspection")
	int32 Height = 0;

	/** PNG-encoded visual evidence for the requested camera frame. */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Inspection")
	FToolsetImage Image;
};

/** Same-call async result for reading one image-sequence camera frame. */
UCLASS(BlueprintType)
class UCaptureManagerFrameReadAsyncResult : public UAsyncFunctionResult
{
	GENERATED_BODY()

public:
	/** Completed frame image and its camera, frame, filename, and output-dimension metadata. */
	UPROPERTY(BlueprintReadOnly, Category = "CaptureManager|Inspection")
	FCaptureManagerFrameReadValue Value;

	/** Completes the call successfully with the fully populated frame payload. */
	bool SetValue(FCaptureManagerFrameReadValue&& InValue);
};
