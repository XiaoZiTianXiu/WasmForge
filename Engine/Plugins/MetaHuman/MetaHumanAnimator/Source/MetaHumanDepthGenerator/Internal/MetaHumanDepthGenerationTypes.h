// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "MetaHumanCaptureSource.h"
#include "Templates/Function.h"

class UCameraCalibration;
class UImgMediaSource;

namespace UE::MetaHuman::DepthGeneration
{

/** Name of the directory used for generated depth images excluded from auto reimport. */
inline const FString GeneratedDepthDirectoryName = TEXT("GeneratedDepthData");

/** Reason a depth generation request could not be completed. */
enum class EDepthGenerationErrorCode : uint8
{
	DepthProcessingUnavailable,
	InvalidFootage,
	InvalidCalibration,
	InvalidParameters,
	PipelineFailed,
	Canceled,
	AssetCreationFailed
};

/** Classified failure, carrying a human-readable explanation for presentation by the caller. */
struct FDepthGenerationError
{
	EDepthGenerationErrorCode Code = EDepthGenerationErrorCode::InvalidParameters;
	FString Message;
};

/** All input needed by the UI-free generation service. */
struct FDepthGenerationParameters
{
	UCameraCalibration* ReferenceCameraCalibration = nullptr;
	FString PackagePath;
	FString DepthAssetName;
	FString ImageSequenceRootPath;
	float MinDistance = 10.0f;
	float MaxDistance = 25.0f;
	EMetaHumanCaptureDepthPrecisionType DepthPrecision = EMetaHumanCaptureDepthPrecisionType::Eightieth;
	EMetaHumanCaptureDepthResolutionType DepthResolution = EMetaHumanCaptureDepthResolutionType::Full;
	bool bExcludeDepthFilesFromImport = true;
	bool bCompressDepthFiles = true;
	bool bAutoSaveAssets = true;
};

/** Work descriptor published once the pipeline is built and the workload is known, before any frame runs. */
struct FDepthGenerationInitInfo
{
	/** Total frames the pipeline will process. Fixed for the remainder of the run. */
	int32 TotalFrameCount = 0;
};

/**
 * Optional caller-controlled progress and cancellation. Defaults to silent, non-canceling behavior.
 *
 * OnInitialized is called at most once, before the first OnProgress, and only if the pipeline was built
 * successfully. Callers that need the workload size up front - to open a progress dialog, for example -
 * must set up in OnInitialized rather than inferring it from the first progress tick.
 */
struct FDepthGenerationCallbacks
{
	TFunction<void(const FDepthGenerationInitInfo&)> OnInitialized;
	TFunction<void(int32 /*CompletedFrameCount*/)> OnProgress;
	TFunction<bool()> ShouldCancel;
};

/** Assets and paths produced by a successful generation request. */
struct FDepthGenerationResult
{
	UImgMediaSource* DepthImageSequence = nullptr;
	UCameraCalibration* CameraCalibration = nullptr;
	FString DepthDirectory;
	int32 GeneratedFrameCount = 0;
};

} // namespace UE::MetaHuman::DepthGeneration
