// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CaptureManagerExtractionConfig.h"
#include "CaptureManagerTakeMetadata.h"

#define UE_API CAPTUREMETADATAEXTRACTION_API

namespace UE::CaptureManager
{

class FStopToken;

enum class ELiveLinkFaceExtractionError : uint8
{
	DirectoryNotFound,
	MetadataFileNotFound,        // directory exists but contains no .cptake or legacy metadata
	MetadataFormatNotRecognized, // metadata file found but could not be parsed
	MultipleMetadataFilesFound,  // directory contains more than one .cptake file; legacy JSON is not multiplicity-checked
	Canceled,
};

// Extracts take metadata from a Live Link Face capture directory.
// Supports .cptake and legacy directory layouts.
//
// A canceled .cptake extraction returns ELiveLinkFaceExtractionError::Canceled
// rather than incomplete metadata. Legacy directory layouts are not cancelable.
// Pass nullptr to disable cancellation.
UE_API TValueOrError<FTakeMetadata, ELiveLinkFaceExtractionError>
ExtractLiveLinkFaceMetadata(const FString& InTakeDirectoryPath, const FExtractionConfig& InConfig, const FStopToken* InStopToken = nullptr);

} // namespace UE::CaptureManager

#undef UE_API
