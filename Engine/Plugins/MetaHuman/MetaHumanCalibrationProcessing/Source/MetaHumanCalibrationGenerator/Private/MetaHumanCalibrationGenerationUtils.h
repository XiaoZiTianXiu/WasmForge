// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Templates/ValueOrError.h"

#include "MetaHumanAreaOfInterest.h"
#include "MetaHumanCalibrationGenerationTypes.h"

class FJsonObject;
class UFootageCaptureData;
class UMetaHumanCalibrationGeneratorConfig;
class UMetaHumanCalibrationGeneratorOptions;
struct FMetaHumanCalibrationGeneratorError;

/**
 * Validation, error classification and struct conversion behind UMetaHumanCalibrationGenerator::GenerateCalibration
 * and UMetaHumanCalibrationAutoFrameSelector::ProposeCalibrationFrames. Failures are "[Label] message" strings: the
 * label tells a caller (often an AI agent) what kind of fault it is, the message what to do about it.
 */
namespace UE::MetaHuman::CalibrationGeneration
{

namespace ErrorLabel
{
	inline const TCHAR* InvalidCaptureData = TEXT("InvalidCaptureData");
	inline const TCHAR* ZeroOrBadFrameRate = TEXT("ZeroOrBadFrameRate");
	inline const TCHAR* InvalidBoardConfig = TEXT("InvalidBoardConfig");
	inline const TCHAR* InvalidOptions = TEXT("InvalidOptions");
	inline const TCHAR* InvalidOutputPath = TEXT("InvalidOutputPath");
	inline const TCHAR* InvalidFilePath = TEXT("InvalidFilePath");
	inline const TCHAR* FileError = TEXT("FileError");
	inline const TCHAR* NoMatchingFrames = TEXT("NoMatchingFrames");
	inline const TCHAR* FrameResolutionFailed = TEXT("FrameResolutionFailed");
	inline const TCHAR* ChessboardNotFound = TEXT("ChessboardNotFound");
	inline const TCHAR* SolverError = TEXT("SolverError");
	inline const TCHAR* AssetCreationFailed = TEXT("AssetCreationFailed");
	inline const TCHAR* Canceled = TEXT("Canceled");
}

/** Minimum number of frames with a detected board that a stereo solve needs. */
inline constexpr int32 MinimumCalibrationFrames = 3;

FString FormatError(const TCHAR* InLabel, const FString& InMessage);

/** The message without its leading "[Label] ", for showing to a person. */
FString StripErrorLabel(const FString& InError);

/** Checks the board's square counts, square size and asymmetry. Returns the labelled error, or an unset optional when it is valid. */
TOptional<FString> ValidateBoardConfig(const FMetaHumanCalibrationBoardConfig& InBoardConfig);

/** Checks MaximumEdgeBlurPercent is greater than 0 and no greater than 100. Returns the labelled error, or an unset optional when it is valid. */
TOptional<FString> ValidateMaximumEdgeBlurPercent(float InMaximumEdgeBlurPercent);

/**
 * Checks the board and the frame selection options (search regions, edge blur), without touching the capture.
 * Returns the labelled error, or an unset optional when they are valid.
 */
TOptional<FString> ValidateCommonArguments(const FMetaHumanCalibrationBoardConfig& InBoardConfig,
										   const FMetaHumanCalibrationFrameSelectionParams& InOptions);

/**
 * Checks the options only GenerateCalibration uses (SelectedFrames count, AssetName, PackagePath), without touching
 * the capture. ProposeCalibrationFrames does not call this, so leftovers in those fields never fail it.
 */
TOptional<FString> ValidateGenerateArguments(const FMetaHumanCalibrationGenerateParams& InOptions);

/** What ValidateCapture learned about the capture, reused to build the generator options. */
struct FCaptureInfo
{
	FIntVector2 CameraASize = FIntVector2(0, 0);
	FIntVector2 CameraBSize = FIntVector2(0, 0);

	/** Number of frames both cameras share once aligned by timecode. Valid frame indices are [0, this). */
	int32 SharedFrameCount = 0;
};

/**
 * Checks the capture: stereo, readable image sequences, valid frame rates, and at least one shared frame.
 * Different resolutions, frame rates and start timecodes are allowed; the generator aligns them.
 */
TValueOrError<FCaptureInfo, FString> ValidateCapture(const UFootageCaptureData* InCaptureData);

/** Checks that every selected frame index is within the frames both cameras share (FCaptureInfo::SharedFrameCount). InFieldName names the argument in the error. */
TOptional<FString> ValidateSelectedFrames(const TArray<int32>& InSelectedFrames, int32 InSharedFrameCount, const TCHAR* InFieldName = TEXT("SelectedFrames"));

/** InPackagePath without trailing slashes, the form validated and used. */
FString NormalizePackagePath(const FString& InPackagePath);

/** Checks a caller-supplied package path. Empty is valid (the capture's folder is used). */
TOptional<FString> ValidatePackagePath(const FString& InPackagePath);

/** Maps a generator error onto a labelled message. */
FString ClassifyGeneratorError(const FMetaHumanCalibrationGeneratorError& InError);

/** Converts a normalized region into the pixel area of interest the generator expects. */
FMetaHumanAreaOfInterest PixelizeRegion(const FMetaHumanCalibrationRegionOfInterest& InRegion, const FIntVector2& InImageSize);

/** The progress toast wording for GenerateCalibration / ProposeCalibrationFrames, for UCaptureCancellableAsyncResult::OpenProgressToast. */
FCaptureProgressNotifier::FFormatConfig MakeProgressToastFormat();

/**
 * Callbacks that report frame progress to InResult and to InToast (null-safe) and cancel when InResult asks. Each
 * OnInitialized starts a new stage at 0; reports from parallel workers never move progress back. InResult must outlive
 * the callbacks. Add OnStageChanged as needed.
 */
FMetaHumanCalibrationCallbacks MakeProgressCallbacks(UCaptureCancellableAsyncResult* InResult, const TSharedPtr<FCaptureProgressNotifier>& InToast);

/** Points the toast at a new stage, restarting its frame count. Any thread; null-safe. */
void SetProgressToastStage(const TSharedPtr<FCaptureProgressNotifier>& InToast, const FText& InTitle);

/** Logs InError when set, then settles the toast: success with InSuccessMessage when InError is empty, otherwise "<InTitle> failed: <reason>" or "<InTitle>: canceled". Any thread; null-safe. */
void FinishProgressToast(const TSharedPtr<FCaptureProgressNotifier>& InToast, const FString& InError, const FText& InSuccessMessage, const FText& InTitle);

/** Game thread only. */
UMetaHumanCalibrationGeneratorConfig* BuildGeneratorConfig(const FMetaHumanCalibrationBoardConfig& InBoardConfig);

/** Writes InConfig to InFilePath as JSON, the board config file format of the Calibration Generator's Config menu. Returns false if the file can't be written. */
bool WriteBoardConfigFile(const UMetaHumanCalibrationGeneratorConfig& InConfig, const FString& InFilePath);

/** Reads a board config file written by WriteBoardConfigFile, or the same JSON in UTF-8. Returns null if the file is missing or is not a JSON object. */
TSharedPtr<FJsonObject> ReadBoardConfigFile(const FString& InFilePath);

/**
 * Creates a config from a board config file's JSON. Fields the JSON lacks keep their defaults; returns null only if a
 * field has the wrong type. Game thread only.
 */
UMetaHumanCalibrationGeneratorConfig* BoardConfigFromJson(const TSharedRef<FJsonObject>& InJsonObject);

/** Options for frame selection only: the default asset name and folder, no selected frames. Game thread only. */
UMetaHumanCalibrationGeneratorOptions* BuildGeneratorOptions(const UFootageCaptureData* InCaptureData,
															  const FMetaHumanCalibrationFrameSelectionParams& InOptions,
															  const FCaptureInfo& InCaptureInfo);

/** Game thread only. */
UMetaHumanCalibrationGeneratorOptions* BuildGeneratorOptions(const UFootageCaptureData* InCaptureData,
															  const FMetaHumanCalibrationGenerateParams& InOptions,
															  const FCaptureInfo& InCaptureInfo);

} // namespace UE::MetaHuman::CalibrationGeneration
