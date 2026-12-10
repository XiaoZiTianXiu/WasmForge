// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CaptureManagerExtractionConfig.h"
#include "CaptureManagerTakeMetadata.h"

#define UE_API CAPTUREMETADATAEXTRACTION_API

namespace UE::CaptureManager
{

class FStopToken;

enum class EStereoVideoExtractionError : uint8
{
	VideoANotFound,
	VideoBNotFound,
	UnsupportedVideoFormatA,     // video A: not a supported video file or image sequence directory
	UnsupportedVideoFormatB,     // video B: not a supported video file or image sequence directory
	VideoTypeMismatch,           // video A is a file, video B is a folder, or vice versa
	AudioFileNotFound,
	CalibrationFileNotFound,
	CalibrationFormatUnrecognized, // calibration file provided but format could not be detected
	Canceled,
};

struct FStereoVideoDescriptor
{
	FString VideoPathA;              // video file (.mp4/.mov) or image sequence folder
	FString VideoPathB;              // same type as video A
	TArray<FString> AudioFilePaths;  // empty = no audio
	FString CalibrationFilePath;     // empty = no calibration; format auto-detected from JSON structure
	FString Slate;                   // empty = derived from video A stem/folder name
	int32 TakeNumber = 1;            // clamped to 1 if < 1
};

// Media probing is best-effort; failure leaves optional metadata unset.
//
// A canceled extraction returns EStereoVideoExtractionError::Canceled rather than
// incomplete metadata. Pass nullptr to disable cancellation.
UE_API TValueOrError<FTakeMetadata, EStereoVideoExtractionError>
ExtractStereoVideoMetadata(FStereoVideoDescriptor InDescriptor, const FExtractionConfig& InConfig, const FStopToken* InStopToken = nullptr);

} // namespace UE::CaptureManager

#undef UE_API
