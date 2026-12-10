// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Async/StopToken.h"
#include "CaptureManagerIngestBlueprintLibrary.h"
#include "Containers/UnrealString.h"
#include "IngestAssetCreator.h"
#include "Internationalization/Text.h"
#include "Misc/Optional.h"

class FTakeMetadata;
struct FCaptureManagerConversionParams;
class UFootageCaptureData;

namespace UE::CaptureManager
{

/**
 * Configuration for IngestFromMetadata sourced from editor settings by the caller.
 * Settings are read once at the call site (per-device Blueprint function) and passed in
 * rather than accessed internally.
 */
struct FIngestPipelineOptions
{
	FString WorkingDirectory;
	TOptional<FString> EncoderPath;          // set only when third-party encoder is enabled
	FString CustomAudioCommandArguments;     // empty = use built-in default
	FString CustomVideoCommandArguments;     // empty = use built-in default
	bool bAutoSaveAssets = true;

	/** Set by the entry point, not from settings: script and AI entry points must not open a modal dialog (they show a non-modal progress toast instead). */
	EIngestAssetCreationProgress AssetCreationProgress = EIngestAssetCreationProgress::Dialog;
};

/**
 * Shared ingest pipeline: working directory creation, conversion, intermediate-file parsing,
 * and game-thread asset creation. Called by every per-device Blueprint ingest function after
 * metadata extraction.
 *
 * @param InMetadata             Extracted take metadata (device-agnostic).
 * @param InTakeOriginDirectory  Absolute path to the directory that contains the source media files.
 * @param InParams               Conversion output format options.
 * @param InOptions              Pipeline configuration sourced from editor settings by the caller.
 * @param OutErrorMessage        Populated on failure.
 * @param InStopToken            Optional cooperative cancellation token forwarded to the converter.
 * @param InOnConversionProgress Optional media-conversion progress delegate, executed on worker
 *                               threads; see FCaptureManagerIngestConversionProgress.
 * @return                       The created asset, or nullptr on failure.
 */
UFootageCaptureData* IngestFromMetadata(
	const FTakeMetadata& InMetadata,
	const FString& InTakeOriginDirectory,
	const FCaptureManagerConversionParams& InParams,
	const FIngestPipelineOptions& InOptions,
	FText& OutErrorMessage,
	TOptional<FStopToken> InStopToken = {},
	FCaptureManagerIngestConversionProgress InOnConversionProgress = FCaptureManagerIngestConversionProgress()
);

} // namespace UE::CaptureManager
