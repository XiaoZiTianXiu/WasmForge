// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CaptureManagerExtractionConfig.h"
#include "CaptureManagerTakeMetadata.h"

#define UE_API CAPTUREMETADATAEXTRACTION_API

namespace UE::CaptureManager
{

class FStopToken;

enum class EMonoVideoExtractionError : uint8
{
	VideoFileNotFound,
	UnsupportedVideoFormat,
	AudioFileNotFound,
	Canceled,
};

struct FMonoVideoDescriptor
{
	FString VideoFilePath;
	TArray<FString> AudioFilePaths; // empty = use embedded audio if present
	FString Slate;                  // empty = derived from video filename stem
	int32 TakeNumber = 1;           // clamped to 1 if < 1
};

// Media probing is best-effort; failure leaves optional metadata unset.
//
// A canceled extraction returns EMonoVideoExtractionError::Canceled rather than
// incomplete metadata. Pass nullptr to disable cancellation.
UE_API TValueOrError<FTakeMetadata, EMonoVideoExtractionError>
ExtractMonoVideoMetadata(FMonoVideoDescriptor InDescriptor, const FExtractionConfig& InConfig, const FStopToken* InStopToken = nullptr);

} // namespace UE::CaptureManager

#undef UE_API
