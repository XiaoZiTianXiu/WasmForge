// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Templates/ValueOrError.h"
#include "UObject/SoftObjectPath.h"

#include "CaptureProgressNotifier.h"
#include "MetaHumanDepthGenerationTypes.h"

class UCameraCalibration;
class UFootageCaptureData;
struct FMetaHumanDepthGenerationOptions;

/**
 * Validation, error classification, path derivation and saving behind UMetaHumanDepthGenerator::GenerateFootageDepth.
 * Failures are "[Label] message" strings: the label tells a caller (often an AI agent) what kind of fault it is, the
 * message what to do about it.
 */
namespace UE::MetaHuman::DepthGeneration
{

namespace ErrorLabel
{
	inline const TCHAR* InvalidCaptureData = TEXT("InvalidCaptureData");
	inline const TCHAR* NotStereoFootage = TEXT("NotStereoFootage");
	inline const TCHAR* FaceTrackerPluginMissing = TEXT("FaceTrackerPluginMissing");
	inline const TCHAR* CalibrationMissing = TEXT("CalibrationMissing");
	inline const TCHAR* CalibrationNotStereo = TEXT("CalibrationNotStereo");
	inline const TCHAR* DepthAlreadyExists = TEXT("DepthAlreadyExists");
	inline const TCHAR* InvalidOptions = TEXT("InvalidOptions");
	inline const TCHAR* InvalidOutputPath = TEXT("InvalidOutputPath");
	inline const TCHAR* GenerationInProgress = TEXT("GenerationInProgress");
	inline const TCHAR* PipelineFailed = TEXT("PipelineFailed");
	inline const TCHAR* AssetCreationFailed = TEXT("AssetCreationFailed");
	inline const TCHAR* Canceled = TEXT("Canceled");
}

/** Checks the distance range. The service admits a zero minimum and has no upper bound; this is stricter on purpose. */
TOptional<FString> ValidateDistanceRange(const FMetaHumanDepthGenerationOptions& InOptions);

/** Checks the form of the caller-supplied asset name, content folder and frame directory. Empty fields are valid (derived). */
TOptional<FString> ValidateOutputPaths(const FMetaHumanDepthGenerationOptions& InOptions);

/** Checks the capture: present, with two valid image sequences. */
TOptional<FString> ValidateCapture(const UFootageCaptureData* InCaptureData);

/**
 * The calibration depth is generated from: InCalibration when given, otherwise the capture's first calibration (as
 * the editor does). Fails when there is none, when InCalibration was given but is no longer valid, or when the
 * calibration describes fewer than two cameras. Game thread.
 */
TValueOrError<UCameraCalibration*, FString> ResolveCalibration(const UFootageCaptureData* InCaptureData, UCameraCalibration* InCalibration);

/** Fails when the capture already has depth and the caller did not approve replacing it. */
TOptional<FString> ValidateReplaceExistingDepth(const UFootageCaptureData* InCaptureData, bool bInReplaceExistingDepth);

/**
 * Builds the service request, deriving empty output fields the way the editor window does. Never asks the service
 * to save: the caller saves only what it created. Does not check the result against the project or the service; see
 * ValidateAssetFolder and ValidateAgainstService. Game thread.
 */
TValueOrError<FDepthGenerationParameters, FString> DeriveParameters(
	const UFootageCaptureData* InCaptureData,
	UCameraCalibration* InCalibration,
	const FMetaHumanDepthGenerationOptions& InOptions);

/**
 * Checks that new assets may be created in the content folder: under the project's /Game folder or the content folder
 * of an enabled project or engine plugin, and allowed by the project's writable-folder filter (which UEFN narrows).
 * Rejects /Engine, /Temp, /Memory and other mount points. Game thread.
 */
TOptional<FString> ValidateAssetFolder(const FString& InPackagePath);

/** Checks the request against the service, including that the depth processing plugin is enabled. */
TOptional<FString> ValidateAgainstService(const UFootageCaptureData* InCaptureData, const FDepthGenerationParameters& InParameters);

/** Maps a service error onto a labelled message, adding what to do about it where the service does not say. */
FString ClassifyError(const FDepthGenerationError& InError);

/** Marks generation as running on InCapturePath. False if it already is. Any thread. */
bool TryBeginGeneration(const FSoftObjectPath& InCapturePath);

/** Clears the mark taken by TryBeginGeneration. Any thread. */
void EndGeneration(const FSoftObjectPath& InCapturePath);

/** The [GenerationInProgress] error for a capture named InCaptureName. */
FString MakeGenerationInProgressError(const FString& InCaptureName);

/**
 * Saves the depth image sequence, the depth calibration with the depth lens file it created, and the capture; nothing
 * else. Any thread: resolves the objects and saves on the game thread, waiting for it. False if any is gone, saving
 * fails, or the engine exits first.
 */
bool SaveCreatedAssets(const FSoftObjectPath& InDepthImageSequence, const FSoftObjectPath& InDepthCalibration, const FSoftObjectPath& InCaptureData);

/** Frame-count wording for the progress toast. */
FCaptureProgressNotifier::FFormatConfig MakeProgressToastFormat();

} // namespace UE::MetaHuman::DepthGeneration
