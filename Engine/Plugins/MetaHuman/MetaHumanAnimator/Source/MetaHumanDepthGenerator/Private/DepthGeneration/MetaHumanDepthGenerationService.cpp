// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanDepthGenerationService.h"
#include "DepthGeneration/MetaHumanDepthGenerationAssets.h"

#include "ObjectTools.h"
#include "CaptureData.h"
#include "CameraCalibration.h"
#include "CaptureMetadata.h"
#include "ImgMediaSource.h"
#include "ImageSequenceUtils.h"
#include "TrackingPathUtils.h"
#include "FramePathResolver.h"
#include "LensFile.h"
#include "Models/SphericalLensModel.h"
#include "IAssetTools.h"
#include "AssetToolsModule.h"
#include "PackageTools.h"
#include "Features/IModularFeatures.h"
#include "MetaHumanFaceTrackerInterface.h"
#include "Pipeline/Pipeline.h"
#include "Nodes/ImageUtilNodes.h"
#include "Nodes/FaceTrackerNode.h"
#include "Nodes/AsyncNode.h"
#include "Utils/FrameOffsetCalculator.h"
#include "UObject/StrongObjectPtr.h"
#include "HAL/FileManager.h"
#include "Misc/PackagePath.h"
#include "Misc/Paths.h"
#include "Internationalization/Regex.h"
#include "Algo/MinElement.h"
#include "Async/Async.h"
#include "Async/Future.h"
#include "Containers/Ticker.h"

#define LOCTEXT_NAMESPACE "MetaHumanDepthGeneration"

DEFINE_LOG_CATEGORY_STATIC(LogMetaHumanDepthGenerationService, Log, All);

namespace UE::MetaHuman::DepthGeneration
{

namespace
{

constexpr int32 DepthSaveNodeCount = 4;
constexpr int32 MaxStandardHMCImageSize = 3145728; // Technoprops resolution = 1536 * 2048

FTimecode ConvertLatestTimecodeToTargetRate(const TArray<TObjectPtr<UImgMediaSource>>& InImageSequences, const FFrameRate& InTargetRate)
{
	FFrameNumber LatestStartAtOutput(MIN_int32);

	for (const TObjectPtr<UImgMediaSource>& Cam : InImageSequences)
	{
		const FFrameNumber FrameAtCamRate = Cam->StartTimecode.ToFrameNumber(Cam->FrameRateOverride);
		const FFrameTime FrameAtOutput = FFrameRate::TransformTime(FFrameTime(FrameAtCamRate), Cam->FrameRateOverride, InTargetRate);

		if (FrameAtOutput.FrameNumber > LatestStartAtOutput)
		{
			LatestStartAtOutput = FrameAtOutput.FrameNumber;
		}
	}

	const bool bUseDropFrame = FTimecode::IsDropFormatTimecodeSupported(InTargetRate) && FTimecode::UseDropFormatTimecode(InTargetRate);
	return FTimecode::FromFrameNumber(LatestStartAtOutput, InTargetRate, bUseDropFrame);
}

TValueOrError<TArray<int32>, FString> CalculateFrameOffset(const UFootageCaptureData* InFootageCaptureData)
{
	TArray<FString> DetectedFrameRates;

	TArray<DepthGenerator::FCameraTimecodeInfo> CameraTimecodeInfos;
	for (int32 CameraIndex = 0; CameraIndex < InFootageCaptureData->ImageSequences.Num(); ++CameraIndex)
	{
		UImgMediaSource* Camera = InFootageCaptureData->ImageSequences[CameraIndex];

		if (!Camera->FrameRateOverride.IsValid() || FMath::IsNearlyZero(Camera->FrameRateOverride.AsDecimal()))
		{
			FString Error = FString::Format(TEXT("Invalid frame rate detected for the camera {0}."), { Camera->GetName() });
			return MakeError(MoveTemp(Error));
		}

		DepthGenerator::FCameraTimecodeInfo TimecodeInfo;
		TimecodeInfo.Timecode = Camera->StartTimecode;
		TimecodeInfo.FrameRate = Camera->FrameRateOverride;

		FString FrameRate = Camera->FrameRateOverride.ToPrettyText().ToString();
		DetectedFrameRates.Add(FString::Format(TEXT("{0}: {1}"), { Camera->GetName(), FrameRate }));

		CameraTimecodeInfos.Add(MoveTemp(TimecodeInfo));
	}

	TArray<int32> Offsets = DepthGenerator::CalculateFrameOffset(CameraTimecodeInfos);
	if (Offsets.IsEmpty())
	{
		FString DetectedFrameRatesLog = FString::Join(DetectedFrameRates, TEXT(", "));

		FString Error = FString::Format(TEXT("Incompatible frame rates detected for the cameras - {0}"), { DetectedFrameRatesLog });
		return MakeError(MoveTemp(Error));
	}

	return MakeValue(MoveTemp(Offsets));
}

int32 GetResizeDepthFactor(EMetaHumanCaptureDepthResolutionType InDepthResolution)
{
	switch (InDepthResolution)
	{
		case EMetaHumanCaptureDepthResolutionType::Half:
			return 2;
		case EMetaHumanCaptureDepthResolutionType::Quarter:
			return 4;
		default:
			break;
	}
	return 1;
}

TOptional<FCameraCalibration> GetCalibrationForView(const TArray<FCameraCalibration>& InCameraCalibrations,
													TObjectPtr<UImgMediaSource> InView,
													int32 InViewIndex)
{
	check(InView);

	UPackage* Package = InView->GetPackage();
	check(Package);

	FMetaData& MetaData = Package->GetMetaData();

	FName CameraIdTag = GET_MEMBER_NAME_CHECKED(UCaptureMetadata, CameraId);
	if (MetaData.HasValue(InView, CameraIdTag))
	{
		FString CameraId = MetaData.GetValue(InView, CameraIdTag);

		const FCameraCalibration* Found =
			InCameraCalibrations.FindByPredicate([CameraId](const FCameraCalibration& InCameraCalibration)
		{
			return InCameraCalibration.CameraId == CameraId;
		});

		if (Found)
		{
			return *Found;
		}
	}

	if (InCameraCalibrations.IsValidIndex(InViewIndex))
	{
		return InCameraCalibrations[InViewIndex];
	}

	return {};
}

/**
 * Builds and runs the depth generation pipeline, writing the depth images to disk and returning the
 * calibration of the synthesised depth camera.
 *
 * Runs synchronously on the calling thread and reports progress through InCallbacks, which are invoked
 * on that same thread.
 */
TValueOrError<FCameraCalibration, FDepthGenerationError> RunGenerateDepthImagesPipeline(
	const UFootageCaptureData* InFootageCaptureData,
	const UCameraCalibration* InCameraCalibration,
	const FString& InDepthDirectory,
	const FDepthGenerationParameters& InParameters,
	const FDepthGenerationCallbacks& InCallbacks,
	int32& OutGeneratedFrameCount)
{
	using namespace UE::MetaHuman::Pipeline;

	// by default the number of depth generation nodes is 2; running 2 frames in parallel
	int32 DepthGenerateNodeCount = 2;

	FIntVector2 ImageDimensions;
	int32 NumImageFrames = 0;
	int32 View = 0;
	FString FullSequencePath = InFootageCaptureData->ImageSequences[View]->GetFullPath();

	if (FImageSequenceUtils::GetImageSequenceInfoFromAsset(InFootageCaptureData->ImageSequences[View], ImageDimensions, NumImageFrames))
	{
		UE_LOGF(LogMetaHumanDepthGenerationService, Display, "Detected image resolution %i x %i for first image found at %ls", ImageDimensions.X, ImageDimensions.Y, *FullSequencePath);
	}
	else
	{
		FString Message = FString::Printf(TEXT("Could not determine image resolution. Failed to load first image file found at %s."), *FullSequencePath);
		return MakeError(FDepthGenerationError{ EDepthGenerationErrorCode::PipelineFailed, MoveTemp(Message) });
	}

	const int32 ImageResolution = ImageDimensions.X * ImageDimensions.Y;
	if (ImageResolution > MaxStandardHMCImageSize)
	{
		// large images; perform stereo reconstruction one frame at a time otherwise can cause crash if run out of graphics memory
		DepthGenerateNodeCount = 1;
		UE_LOGF(LogMetaHumanDepthGenerationService, Warning, "Image resolution of %i is larger than the expected maximum size for the MetaHuman plugin (1536 x 2048). Image sequence ingest will be slow and may run out of graphics memory.", ImageResolution);
	}

	FPipeline Pipeline;

	TArray<TSharedPtr<FUEImageLoadNode>> Load;
	TSharedPtr<FAsyncNode<FDepthGenerateNode>> GenerateDepths = Pipeline.MakeNode<FAsyncNode<FDepthGenerateNode>>(DepthGenerateNodeCount, TEXT("GenerateDepths"));
	TSharedPtr<FDepthResizeNode> ResizeDepth;
	TSharedPtr<FDepthQuantizeNode> QuantizeDepth;
	TSharedPtr<FAsyncNode<FDepthSaveNode>> SaveDepths = Pipeline.MakeNode<FAsyncNode<FDepthSaveNode>>(DepthSaveNodeCount, TEXT("SaveDepths"));

	TArray<FCameraCalibration> CameraCalibrations;
	TArray<TPair<FString, FString>> StereoReconstructionPairs;

	InCameraCalibration->ConvertToTrackerNodeCameraModels(CameraCalibrations, StereoReconstructionPairs);

	TValueOrError<TArray<int32>, FString> OffsetsResult = CalculateFrameOffset(InFootageCaptureData);
	if (OffsetsResult.HasError())
	{
		FString Message = FString::Printf(TEXT("Could not determine alignment of image sequences: %s"), *OffsetsResult.GetError());
		return MakeError(FDepthGenerationError{ EDepthGenerationErrorCode::PipelineFailed, MoveTemp(Message) });
	}

	TArray<int32> Offsets = OffsetsResult.StealValue();

	int32 NumFrames = 0;
	for (int32 ViewIndex = 0; ViewIndex < InFootageCaptureData->ImageSequences.Num(); ViewIndex++)
	{
		FString LoadNodeName = FString::Format(TEXT("Load{0}"), { ViewIndex });
		TSharedPtr<FUEImageLoadNode> LoadNode = Pipeline.MakeNode<FUEImageLoadNode>(LoadNodeName);

		FString ImageFilePath;

		int32 FrameOffset = 0;

		TObjectPtr<UImgMediaSource> ImageSequence = InFootageCaptureData->ImageSequences[ViewIndex];
		FTrackingPathUtils::GetTrackingFilePathAndInfo(ImageSequence, ImageFilePath, FrameOffset, NumFrames);

		FrameOffset += Offsets[ViewIndex];

		FFrameNumberTransformer FrameNumberTransformer(FrameOffset);
		LoadNode->FramePathResolver = MakeUnique<FFramePathResolver>(ImageFilePath, MoveTemp(FrameNumberTransformer));

		Load.Add(MoveTemp(LoadNode));

		for (const TSharedPtr<FDepthGenerateNode>& GenerateDepth : GenerateDepths->GetNodes())
		{
			TOptional<FCameraCalibration> CameraCalibration = GetCalibrationForView(CameraCalibrations, ImageSequence, ViewIndex);

			if (!CameraCalibration.IsSet())
			{
				FString Message = FString::Printf(TEXT("Could not determine calibration for the camera %s."), *ImageSequence->GetName());
				return MakeError(FDepthGenerationError{ EDepthGenerationErrorCode::PipelineFailed, MoveTemp(Message) });
			}

			GenerateDepth->Calibrations.Add(MoveTemp(CameraCalibration.GetValue()));
		}
	}

	for (const TSharedPtr<FDepthGenerateNode>& GenerateDepth : GenerateDepths->GetNodes())
	{
		GenerateDepth->DistanceRange = TRange<float>(InParameters.MinDistance, InParameters.MaxDistance);
	}

	for (const TSharedPtr<FDepthSaveNode>& SaveDepthNode : SaveDepths->GetNodes())
	{
		SaveDepthNode->FilePath = InDepthDirectory / TEXT("%06d.exr");
		// Always start from 1 saved frames
		SaveDepthNode->FrameNumberOffset = 1;
		SaveDepthNode->bShouldCompressFiles = InParameters.bCompressDepthFiles;
	}

	Pipeline.MakeConnection(Load[0], GenerateDepths, 0, 0);
	Pipeline.MakeConnection(Load[1], GenerateDepths, 0, 1);

	TSharedPtr<FNode> PreviousNode = GenerateDepths;

	if (InParameters.DepthResolution != EMetaHumanCaptureDepthResolutionType::Full)
	{
		ResizeDepth = Pipeline.MakeNode<FDepthResizeNode>("Resize");
		ResizeDepth->Factor = GetResizeDepthFactor(InParameters.DepthResolution);

		Pipeline.MakeConnection(PreviousNode, ResizeDepth);
		PreviousNode = ResizeDepth;
	}

	if (InParameters.DepthPrecision != EMetaHumanCaptureDepthPrecisionType::Full)
	{
		QuantizeDepth = Pipeline.MakeNode<FDepthQuantizeNode>("Quantize");

		switch (InParameters.DepthPrecision)
		{
		case EMetaHumanCaptureDepthPrecisionType::Eightieth:
			QuantizeDepth->Factor = 80;
			break;

		default:
			check(false);
		}

		Pipeline.MakeConnection(PreviousNode, QuantizeDepth);
		PreviousNode = QuantizeDepth;
	}

	Pipeline.MakeConnection(PreviousNode, SaveDepths);

	/* 1 thread per camera for image save and load nodes + 2 internal nodes*/
	const int32 TheadsRequiredForParallelProcessing =
		DepthGenerateNodeCount +
		DepthSaveNodeCount +
		2 * InFootageCaptureData->ImageSequences.Num() + 2;

	const bool bShouldRunMultiThreaded = FTaskGraphInterface::Get().GetNumBackgroundThreads() >= TheadsRequiredForParallelProcessing;
	if (!bShouldRunMultiThreaded)
	{
		UE_LOGF(LogMetaHumanDepthGenerationService, Warning, "Not enough background threads available: required %i, available %i. The HMC ingest pipeline is going to run on a single thread",
			TheadsRequiredForParallelProcessing, FTaskGraphInterface::Get().GetNumBackgroundThreads());
	}

	int32 CompletedFrames = 0;

	FPipelineRunParameters PipelineRunParameters;
	if (bShouldRunMultiThreaded)
	{
		PipelineRunParameters.SetMode(EPipelineMode::PushSyncNodes);
	}
	else
	{
		PipelineRunParameters.SetMode(EPipelineMode::PushSync);
	}

	PipelineRunParameters.SetRestrictStartingToGameThread(false);

	FFrameComplete OnFrameComplete;
	OnFrameComplete.AddLambda([&CompletedFrames, &InCallbacks, &Pipeline, NumFrames](TSharedPtr<FPipelineData> InPipelineData)
	{
		++CompletedFrames;
		if (InCallbacks.OnProgress)
		{
			InCallbacks.OnProgress(CompletedFrames);
		}
		if (InCallbacks.ShouldCancel && InCallbacks.ShouldCancel())
		{
			Pipeline.Cancel();
		}
	});

	PipelineRunParameters.SetOnFrameComplete(OnFrameComplete);

	TSharedPtr<FPipelineData> PipelineOutput;
	FProcessComplete OnProcessComplete;
	OnProcessComplete.AddLambda([&PipelineOutput](TSharedPtr<FPipelineData> InPipelineData)
	{
		PipelineOutput = InPipelineData;
	});

	PipelineRunParameters.SetOnProcessComplete(OnProcessComplete);

	// Publish the workload before the first frame runs so callers can size progress reporting up front.
	if (InCallbacks.OnInitialized)
	{
		InCallbacks.OnInitialized(FDepthGenerationInitInfo{ NumFrames });
	}

	Pipeline.Run(PipelineRunParameters);

	if (!PipelineOutput.IsValid())
	{
		return MakeError(FDepthGenerationError{ EDepthGenerationErrorCode::PipelineFailed, TEXT("Depth generation pipeline did not return a result.") });
	}

	if (PipelineOutput->GetExitStatus() != EPipelineExitStatus::Ok)
	{
		FString ErrorMessage = PipelineOutput->GetErrorMessage();
		EDepthGenerationErrorCode ErrorCode = EDepthGenerationErrorCode::PipelineFailed;
		if (PipelineOutput->GetExitStatus() == EPipelineExitStatus::Aborted)
		{
			ErrorMessage = TEXT("Process aborted by the user");
			ErrorCode = EDepthGenerationErrorCode::Canceled;
		}

		FString Message = FString::Printf(TEXT("Pipeline error occurred: %s"), *ErrorMessage);
		return MakeError(FDepthGenerationError{ ErrorCode, MoveTemp(Message) });
	}

	static constexpr int32 DepthCalibrationIndex = 2;
	if (!GenerateDepths->GetNodes()[0]->Calibrations.IsValidIndex(DepthCalibrationIndex))
	{
		FString Message = TEXT("Node failed to provide calibration for the depth camera.");
		return MakeError(FDepthGenerationError{ EDepthGenerationErrorCode::PipelineFailed, MoveTemp(Message) });
	}

	FCameraCalibration DepthCameraCalibration = GenerateDepths->GetNodes()[0]->Calibrations[DepthCalibrationIndex];

	DepthCameraCalibration.CameraId = TEXT("Depth");
	DepthCameraCalibration.CameraType = FCameraCalibration::Depth;

	if (ResizeDepth.IsValid())
	{
		const float OrigImageSize = DepthCameraCalibration.ImageSize.X;

		DepthCameraCalibration.ImageSize /= ResizeDepth->Factor;
		DepthCameraCalibration.PrincipalPoint /= ResizeDepth->Factor;

		const float FocalScale = OrigImageSize / DepthCameraCalibration.ImageSize.X;

		DepthCameraCalibration.FocalLength /= FocalScale;

		if (DepthCameraCalibration.ImageSize.X < 640 || DepthCameraCalibration.ImageSize.Y < 360) // depth image is orientated on its side 
		{
			FText Warning = FText::Format(LOCTEXT("LowDepthResWarning", "Resized depth image has low resolution {0}x{1}"), DepthCameraCalibration.ImageSize.X, DepthCameraCalibration.ImageSize.Y);
			UE_LOGF(LogMetaHumanDepthGenerationService, Warning, "%ls", *Warning.ToString());
		}
	}

	DepthCameraCalibration.FocalLengthNormalized = FVector2D::Zero();
	DepthCameraCalibration.PrincipalPointNormalized = FVector2D::Zero();

	OutGeneratedFrameCount = CompletedFrames;

	return MakeValue(MoveTemp(DepthCameraCalibration));
}

/** Assets produced by the game-thread tail of a generation request. */
struct FDepthAssetCreation
{
	UImgMediaSource* DepthImageSequence = nullptr;
	UCameraCalibration* CameraCalibration = nullptr;
};

/**
 * Creates the depth assets and commits them to the capture data.
 *
 * Everything here touches the asset registry, package dirty state, or package saving, so it is game
 * thread only. Callers must reach it through CreateDepthAssetsOnGameThread rather than calling directly.
 */
TValueOrError<FDepthAssetCreation, FDepthGenerationError> CreateDepthAssets_GameThread(UFootageCaptureData* InCaptureData,
																					   UCameraCalibration* InReferenceCalibration,
																					   const FDepthGenerationParameters& InParameters,
																					   const FString& InDepthDirectory,
																					   FCameraCalibration InDepthCalibration)
{
	check(IsInGameThread());

	TArray<UObject*> ObjectsToDelete;
	
	ON_SCOPE_EXIT
	{
		if (!ObjectsToDelete.IsEmpty())
		{
			ObjectTools::ForceDeleteObjects(ObjectsToDelete, /* bShowConfirmation */ false);
		}
	};

	const FString UniqueAssetName = UE::MetaHuman::Private::CreateUniqueAssetName(InParameters.DepthAssetName, InParameters.PackagePath);
	IAssetTools& AssetTools = FModuleManager::GetModuleChecked<FAssetToolsModule>(TEXT("AssetTools")).Get();
	UImgMediaSource* DepthImageSequence = Cast<UImgMediaSource>(AssetTools.CreateAsset(UniqueAssetName, InParameters.PackagePath, UImgMediaSource::StaticClass(), nullptr));
	if (!DepthImageSequence)
	{
		return MakeError(FDepthGenerationError{ EDepthGenerationErrorCode::AssetCreationFailed, TEXT("Unable to create the depth image sequence asset.") });
	}

	DepthImageSequence->SetTokenizedSequencePath(InDepthDirectory);

	UImgMediaSource* FrameRateMin = *Algo::MinElement(InCaptureData->ImageSequences, [](const UImgMediaSource* InLeft, const UImgMediaSource* InRight)
	{
		return InLeft->FrameRateOverride.AsDecimal() < InRight->FrameRateOverride.AsDecimal();
	});

	DepthImageSequence->FrameRateOverride = FrameRateMin->FrameRateOverride;
	DepthImageSequence->StartTimecode = ConvertLatestTimecodeToTargetRate(InCaptureData->ImageSequences, FrameRateMin->FrameRateOverride);

	// Add MetaData
	if (UPackage* AssetPackage = DepthImageSequence->GetPackage())
	{
#if WITH_METADATA
		AssetPackage->GetMetaData().SetValue(DepthImageSequence, TEXT("CameraId"), *InDepthCalibration.CameraId);
#endif
	}

	TObjectPtr<UCameraCalibration> DuplicatedCalibration = UE::MetaHuman::Private::DuplicateReferenceAsset(InReferenceCalibration, InParameters.PackagePath);
	if (!IsValid(DuplicatedCalibration) || !UE::MetaHuman::Private::CreateCalibrationAsset(MoveTemp(InDepthCalibration), InParameters.PackagePath, DuplicatedCalibration))
	{
		// Cleanup
		ObjectsToDelete.Add(DepthImageSequence);

		if (IsValid(DuplicatedCalibration))
		{	
			ObjectsToDelete.Add(DuplicatedCalibration);
		}

		return MakeError(FDepthGenerationError{ EDepthGenerationErrorCode::AssetCreationFailed, TEXT("Unable to create the depth camera calibration asset.") });
	}

	// Commit to the capture data only now that every asset exists, so a failure above cannot leave the
	// capture data referencing a partially created set.
	InCaptureData->DepthSequences.Empty();
	InCaptureData->DepthSequences.Add(DepthImageSequence);
	InCaptureData->DepthSequences.Add(DepthImageSequence);
	InCaptureData->CameraCalibrations.Empty();
	InCaptureData->CameraCalibrations.Add(DuplicatedCalibration);
	InCaptureData->MarkPackageDirty();

	if (InParameters.bAutoSaveAssets)
	{
		UE::MetaHuman::Private::SaveDepthProcessCreatedAssets(InParameters.PackagePath);
	}

	return MakeValue(FDepthAssetCreation{ DepthImageSequence, DuplicatedCalibration });
}

/**
 * Runs the asset creation tail on the game thread, hopping across threads only when required.
 *
 * The strong object pointers are passed by value so the capture data and calibration stay alive for the
 * duration of a queued game thread task.
 */
TValueOrError<FDepthAssetCreation, FDepthGenerationError> CreateDepthAssetsOnGameThread(UFootageCaptureData* InCaptureData,
																						UCameraCalibration* InReferenceCalibration,
																						const FDepthGenerationParameters& InParameters,
																						const FString& InDepthDirectory,
																						FCameraCalibration InDepthCalibration)
{
	if (IsInGameThread())
	{
		return CreateDepthAssets_GameThread(InCaptureData,
											InReferenceCalibration,
											InParameters,
											InDepthDirectory,
											MoveTemp(InDepthCalibration));
	}

	struct FTickerContext
	{
		using FResult = TValueOrError<FDepthAssetCreation, FDepthGenerationError>;
		FSharedEventRef Event;
		TOptional<FResult> Result;
	};
	
	TSharedPtr<FTickerContext> TickerContext = MakeShared<FTickerContext>();

	FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateLambda([CaptureData = TStrongObjectPtr<UFootageCaptureData>(InCaptureData),
									  Calibration = TStrongObjectPtr<UCameraCalibration>(InReferenceCalibration),
									  Parameters = InParameters,
									  DepthDirectory = InDepthDirectory,
									  DepthCalibration = MoveTemp(InDepthCalibration),
									  TickerContext = TickerContext](float) mutable -> bool
	{
		ON_SCOPE_EXIT
		{
			TickerContext->Event->Trigger();
		};

		if (IsEngineExitRequested())
		{
			TickerContext->Result = MakeError(FDepthGenerationError{EDepthGenerationErrorCode::Canceled, TEXT("Depth media source creation was interrupted by engine shutdown.")});
			return false;
		}

		TickerContext->Result = CreateDepthAssets_GameThread(CaptureData.Get(), 
															 Calibration.Get(), 
															 Parameters, 
															 DepthDirectory, 
															 MoveTemp(DepthCalibration));

		return false;
	}));

	while (!TickerContext->Event->Wait(FTimespan::FromMilliseconds(100)))
	{
		if (IsEngineExitRequested())
		{
			FString Error = TEXT("Depth media source creation was interrupted by engine shutdown.");
			UE_LOGF(LogMetaHumanDepthGenerationService, Error, "%ls", *Error);

			return MakeError(FDepthGenerationError { EDepthGenerationErrorCode::Canceled, MoveTemp(Error) });
		}
	}

	check(TickerContext->Result.IsSet());
	return TickerContext->Result.GetValue();
}

} // namespace

TValueOrError<void, FDepthGenerationError> ValidateFootage(const UFootageCaptureData* InFootageCaptureData)
{
	if (!InFootageCaptureData || InFootageCaptureData->ImageSequences.Num() < 2)
	{
		return MakeError(FDepthGenerationError{ EDepthGenerationErrorCode::InvalidFootage, TEXT("Generating depth images requires two image sequences.") });
	}

	if (!IsValid(InFootageCaptureData->ImageSequences[0]) || !IsValid(InFootageCaptureData->ImageSequences[1]))
	{
		return MakeError(FDepthGenerationError{ EDepthGenerationErrorCode::InvalidFootage, TEXT("Image sequences in the footage capture data cannot be null.") });
	}

	return MakeValue();
}

TValueOrError<void, FDepthGenerationError> ValidateRequest(const UFootageCaptureData* InFootageCaptureData, const FDepthGenerationParameters& InParameters)
{
	TValueOrError<void, FDepthGenerationError> FootageResult = ValidateFootage(InFootageCaptureData);
	if (FootageResult.HasError())
	{
		return MakeError(FootageResult.StealError());
	}

	if (!IModularFeatures::Get().IsModularFeatureAvailable(IFaceTrackerNodeImplFactory::GetModularFeatureName()))
	{
		return MakeError(FDepthGenerationError{ EDepthGenerationErrorCode::DepthProcessingUnavailable, TEXT("Depth Processing is unavailable. Enable the MetaHuman Animator Depth Processing plugin.") });
	}

	if (InParameters.ImageSequenceRootPath.IsEmpty() || InParameters.PackagePath.IsEmpty() || InParameters.DepthAssetName.IsEmpty())
	{
		return MakeError(FDepthGenerationError{ EDepthGenerationErrorCode::InvalidParameters, TEXT("The depth output path, package path, and asset name are required.") });
	}

	if (InParameters.MinDistance < 0.0f || InParameters.MaxDistance <= InParameters.MinDistance)
	{
		return MakeError(FDepthGenerationError{ EDepthGenerationErrorCode::InvalidParameters, TEXT("The depth distance range is invalid.") });
	}

	return MakeValue();
}

TValueOrError<FDepthGenerationResult, FDepthGenerationError> GenerateDepth(UFootageCaptureData* InFootageCaptureData, const FDepthGenerationParameters& InParameters, const FDepthGenerationCallbacks& InCallbacks)
{
	using namespace UE::MetaHuman::Private;

	TStrongObjectPtr<UFootageCaptureData> FootageRoot(InFootageCaptureData);
	TStrongObjectPtr<UCameraCalibration> CalibrationRoot(InParameters.ReferenceCameraCalibration);

	TValueOrError<void, FDepthGenerationError> Validation = ValidateRequest(FootageRoot.Get(), InParameters);
	if (Validation.HasError())
	{
		return MakeError(Validation.StealError());
	}

	UCameraCalibration* ReferenceCalibration = CalibrationRoot.Get();
	if (!ReferenceCalibration && !FootageRoot->CameraCalibrations.IsEmpty())
	{
		ReferenceCalibration = FootageRoot->CameraCalibrations[0];
	}

	if (!ReferenceCalibration || !IsValid(ReferenceCalibration) || ReferenceCalibration->CameraCalibrations.Num() < 2)
	{
		return MakeError(FDepthGenerationError{ EDepthGenerationErrorCode::InvalidCalibration, TEXT("A valid stereo camera calibration is required.") });
	}

	const FString DepthRootDirectory = UE::MetaHuman::Private::CreateUniqueFolderName(InParameters.ImageSequenceRootPath);
	FString DepthDirectory = DepthRootDirectory;
	if (FPackagePath PackagePath = FPackagePath::FromLocalPath(InParameters.ImageSequenceRootPath);
		PackagePath.HasPackageName() && InParameters.bExcludeDepthFilesFromImport)
	{
		DepthDirectory /= GeneratedDepthDirectoryName;
	}

	int32 GeneratedFrameCount = 0;
	TValueOrError<FCameraCalibration, FDepthGenerationError> PipelineResult = RunGenerateDepthImagesPipeline(FootageRoot.Get(),
																											 ReferenceCalibration,
																											 DepthDirectory,
																											 InParameters,
																											 InCallbacks,
																											 GeneratedFrameCount);
	if (PipelineResult.HasError())
	{
		IFileManager::Get().DeleteDirectory(*DepthRootDirectory, false, true);
		return MakeError(PipelineResult.StealError());
	}

	TValueOrError<FDepthAssetCreation, FDepthGenerationError> AssetResult = CreateDepthAssetsOnGameThread(
		FootageRoot.Get(),
		ReferenceCalibration,
		InParameters,
		DepthDirectory,
		PipelineResult.StealValue());

	if (AssetResult.HasError())
	{
		IFileManager::Get().DeleteDirectory(*DepthRootDirectory, false, true);
		return MakeError(AssetResult.StealError());
	}

	const FDepthAssetCreation CreatedAssets = AssetResult.GetValue();

	return MakeValue(FDepthGenerationResult{ CreatedAssets.DepthImageSequence, CreatedAssets.CameraCalibration, DepthDirectory, GeneratedFrameCount });
}

} // namespace UE::MetaHuman::DepthGeneration

#undef LOCTEXT_NAMESPACE
