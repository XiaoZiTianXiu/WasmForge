// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanCalibrationGenerator.h"

#include "ImageSequenceUtils.h"
#include "ImgMediaSource.h"

#include "Async/Async.h"
#include "Async/Monitor.h"
#include "Async/ParallelFor.h"
#include "Async/HelperFunctions.h"
#include "Async/Future.h"
#include "AsyncFunctionResult/AsyncFunctionResultUtils.h"
#include "Containers/Ticker.h"

#include "IAssetTools.h"
#include "AssetToolsModule.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "FileHelpers.h"
#include "HAL/FileManager.h"
#include "Dom/JsonObject.h"
#include "JsonObjectConverter.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/Paths.h"

#include "Utils/MetaHumanCalibrationNotificationManager.h"
#include "Utils/MetaHumanCalibrationUtils.h"
#include "Utils/MetaHumanCalibrationFrameResolver.h"
#include "Utils/MetaHumanChessboardPointCounter.h"
#include "Settings/MetaHumanCalibrationGeneratorSettings.h"
#include "Algo/Unique.h"

#include <atomic>

#include "MetaHumanCalibrationPatternDetector.h"
#include "MetaHumanCalibrationAutoFrameSelector.h"
#include "MetaHumanCalibrationGenerationUtils.h"
#include "CaptureProgressNotifier.h"

#include "CameraCalibration.h"
#include "LensFile.h"
#include "Misc/ScopeExit.h"
#include "UObject/StrongObjectPtr.h"

#include "Metadata/MetadataHandler.h"
#include "CaptureMetadata.h"
#include "CameraCalibrationMetadata.h"

#include "MetaHumanStereoCalibrator.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MetaHumanCalibrationGenerator)

#define LOCTEXT_NAMESPACE "MetaHumanCalibrationGenerator"

DEFINE_LOG_CATEGORY_STATIC(LogMetaHumanCalibrationGenerator, Log, All);

namespace UE::MetaHuman::Private
{

static UCameraCalibration* CreateCameraCalibrationAsset(const FString& InTargetPackagePath, const FString& InDesiredAssetName)
{
	IAssetRegistry& AssetRegistry = FModuleManager::GetModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	IAssetTools& AssetTools = FModuleManager::GetModuleChecked<FAssetToolsModule>(TEXT("AssetTools")).Get();

	FString AssetName = InDesiredAssetName;
	FString ObjectPathToCheck = InTargetPackagePath / (AssetName + FString(TEXT(".")) + AssetName);
	FAssetData AssetData = AssetRegistry.GetAssetByObjectPath(FSoftObjectPath(ObjectPathToCheck));

	int32 Counter = 1;
	while (AssetData.IsValid())
	{
		AssetName = InDesiredAssetName + TEXT("_") + FString::FromInt(Counter++);
		ObjectPathToCheck = InTargetPackagePath / (AssetName + FString(TEXT(".")) + AssetName);
		AssetData = AssetRegistry.GetAssetByObjectPath(FSoftObjectPath(ObjectPathToCheck));
	}

	return Cast<UCameraCalibration>(AssetTools.CreateAsset(AssetName, InTargetPackagePath, UCameraCalibration::StaticClass(), nullptr));
}

static void SaveCalibrationProcessCreatedAssets(const FString& InAssetPath)
{
	IAssetTools& AssetTools = FModuleManager::GetModuleChecked<FAssetToolsModule>(TEXT("AssetTools")).Get();
	IAssetRegistry& AssetRegistry = FModuleManager::GetModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();

	TArray<FAssetData> AssetsData;
	AssetRegistry.GetAssetsByPath(FName{ *InAssetPath }, AssetsData, true, false);

	if (AssetsData.IsEmpty())
	{
		return;
	}

	TArray<UPackage*> Packages;
	for (const FAssetData& AssetData : AssetsData)
	{
		UPackage* Package = AssetData.GetAsset()->GetPackage();
		if (!Packages.Contains(Package))
		{
			Packages.Add(Package);
		}
	}

	UEditorLoadingAndSavingUtils::SavePackages(Packages, true);
}

/**
 * Saves the created calibration asset, the lens file assets it created alongside, and the capture it was added to;
 * nothing else. Game thread.
 */
static bool SaveCreatedCalibration_GameThread(const FSoftObjectPath& InCalibration, UFootageCaptureData* InCaptureData)
{
	check(IsInGameThread());

	const UCameraCalibration* Calibration = Cast<UCameraCalibration>(InCalibration.ResolveObject());
	if (!IsValid(Calibration) || !IsValid(InCaptureData))
	{
		return false;
	}

	TArray<UPackage*> Packages;
	Packages.Add(Calibration->GetPackage());

	for (const FExtendedLensFile& Camera : Calibration->CameraCalibrations)
	{
		if (IsValid(Camera.LensFile))
		{
			Packages.AddUnique(Camera.LensFile->GetPackage());
		}
	}

	Packages.AddUnique(InCaptureData->GetPackage());

	return UEditorLoadingAndSavingUtils::SavePackages(Packages, true);
}

/** SaveCreatedCalibration_GameThread from any thread, waiting for it. False if the engine exits first. */
static bool SaveCreatedCalibration(const FSoftObjectPath& InCalibration, UFootageCaptureData* InCaptureData)
{
	if (IsInGameThread())
	{
		return SaveCreatedCalibration_GameThread(InCalibration, InCaptureData);
	}

	// The caller keeps InCaptureData alive until this returns.
	TFuture<bool> Saved = Async(EAsyncExecution::TaskGraphMainThread, [InCalibration, InCaptureData]()
	{
		return SaveCreatedCalibration_GameThread(InCalibration, InCaptureData);
	});

	while (!Saved.WaitFor(FTimespan::FromMilliseconds(100)))
	{
		if (IsEngineExitRequested())
		{
			return false;
		}
	}

	return Saved.Get();
}

static TArray<FCameraCalibration> MatchImageSequenceWithCalibration(const TArray<UImgMediaSource*> InImageSequences,
																	const TArray<FCameraCalibration>& InCameraCalibrations)
{
	TArray<FCameraCalibration> MatchedCameraCalibrations;

	for (UImgMediaSource* ImgMediaSource : InImageSequences)
	{
		FString CameraName = UE::MetaHuman::Image::GetCameraId(ImgMediaSource);

		const FCameraCalibration* Match = InCameraCalibrations.FindByPredicate([CameraName](const FCameraCalibration& InCameraCalibration)
		{
			return CameraName == InCameraCalibration.CameraId;
		});

		check(Match);

		if (Match)
		{
			MatchedCameraCalibrations.Add(*Match);
		}
	}

	return MatchedCameraCalibrations;
}

static void AddMetadataInformation(const UMetaHumanCalibrationGenerator* InOwner,
								   const UMetaHumanCalibrationGeneratorOptions* InOptions,
								   const UFootageCaptureData* InCaptureData,
								   TObjectPtr<UCameraCalibration> OutCameraCalibration)
{
	UCameraCalibrationMetadata* Metadata = NewObject<UCameraCalibrationMetadata>();

	Metadata->ReprojectionRMSError = InOwner->GetLastRMSError();

	check(!InCaptureData->ImageSequences.IsEmpty());
	check(InCaptureData->ImageSequences[0]);

	TObjectPtr<UImgMediaSource> ImageMediaSource = InCaptureData->ImageSequences[0];

	Metadata->GenerationTimecode = ImageMediaSource->StartTimecode;
	Metadata->GenerationFrameRate = ImageMediaSource->FrameRateOverride;
	Metadata->SelectedFrames = InOptions->SelectedFrames;

	UE::SetMetadataObject<UCameraCalibrationMetadata>(OutCameraCalibration, Metadata);
}

/** Returns the created asset, or null if it could not be created. */
static UCameraCalibration* CreateCalibrationAsset_GameThread(const UMetaHumanCalibrationGenerator* InOwner,
											  const UMetaHumanCalibrationGeneratorOptions* InOptions,
											  TArray<FCameraCalibration> InCameraCalibrations,
											  TSharedPtr<FMetaHumanCalibrationNotificationManager> InNotificationManager,
											  UFootageCaptureData* OutCaptureData)
{
	TArray<FCameraCalibration> MatchedCalibrations =
		MatchImageSequenceWithCalibration(OutCaptureData->ImageSequences, InCameraCalibrations);

	TObjectPtr<UCameraCalibration> CalibrationAsset =
		UE::MetaHuman::Private::CreateCameraCalibrationAsset(InOptions->PackagePath.Path, InOptions->AssetName);

	if (!IsValid(CalibrationAsset))
	{
		return nullptr;
	}

	CalibrationAsset->CameraCalibrations.Reset();
	CalibrationAsset->StereoPairs.Reset();
	CalibrationAsset->ConvertFromTrackerNodeCameraModels(MatchedCalibrations, false);

	OutCaptureData->CameraCalibrations.Add(MoveTemp(CalibrationAsset));

	OutCaptureData->MarkPackageDirty();

	AddMetadataInformation(InOwner, InOptions, OutCaptureData, CalibrationAsset);

	if (InOptions->bAutoSaveAssets)
	{
		SaveCalibrationProcessCreatedAssets(InOptions->PackagePath.Path);
	}

	return CalibrationAsset;
}

/** Returns the created asset's path, or an empty path if it could not be created. Any thread. */
static FSoftObjectPath CreateCalibrationAssetOnGameThread(const UMetaHumanCalibrationGenerator* InOwner,
											   const UMetaHumanCalibrationGeneratorOptions* InOptions,
											   TArray<FCameraCalibration> InCameraCalibrations,
											   TSharedPtr<FMetaHumanCalibrationNotificationManager> InNotificationManager,
											   UFootageCaptureData* OutCaptureData)
{
	if (IsInGameThread())
	{
		return FSoftObjectPath(CreateCalibrationAsset_GameThread(InOwner, InOptions, MoveTemp(InCameraCalibrations), MoveTemp(InNotificationManager), OutCaptureData));
	}

	struct FTickerContext
	{
		FSharedEventRef Event;

		/** Written on the game thread before Event is triggered, read by the waiting thread after. */
		FSoftObjectPath CreatedAsset;
	};
	
	TSharedPtr<FTickerContext> TickerContext = MakeShared<FTickerContext>();

	FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateLambda([Owner = TStrongObjectPtr<const UMetaHumanCalibrationGenerator>(InOwner),
									  Options = TStrongObjectPtr<const UMetaHumanCalibrationGeneratorOptions>(InOptions),
									  CameraCalibrations = MoveTemp(InCameraCalibrations), 
									  NotificationManager = MoveTemp(InNotificationManager),
									  CaptureData = TStrongObjectPtr<UFootageCaptureData>(OutCaptureData), 
									  TickerContext = TickerContext](float) mutable -> bool
	{
		if (IsEngineExitRequested())
		{
			return false;
		}

		ON_SCOPE_EXIT
		{
			TickerContext->Event->Trigger();
		};

		TickerContext->CreatedAsset = FSoftObjectPath(CreateCalibrationAsset_GameThread(Owner.Get(), Options.Get(), MoveTemp(CameraCalibrations), MoveTemp(NotificationManager), CaptureData.Get()));

		return false;
	}));

	while (!TickerContext->Event->Wait(FTimespan::FromMilliseconds(100)))
	{
		if (IsEngineExitRequested())
		{
			UE_LOGF(LogMetaHumanCalibrationGenerator, Error, "Calibration asset creation was interrupted by engine shutdown.");
			return FSoftObjectPath();
		}
	}

	return TickerContext->CreatedAsset;
}

}

void FMetaHumanCalibrationGeneratorError::Reset()
{
	Code = EMetaHumanCalibrationGeneratorErrorCode::None;
	Message.Reset();
}

UMetaHumanCalibrationGenerator::UMetaHumanCalibrationGenerator()
	: StereoCalibrator(MakeShared<UE::Wrappers::FMetaHumanStereoCalibrator>())
{
}

bool UMetaHumanCalibrationGenerator::Init(const UMetaHumanCalibrationGeneratorConfig* InConfig)
{
	TValueOrError<void, FString> ConfigValidity = InConfig->CheckConfigValidity();

	if (ConfigValidity.HasError())
	{
		ErrorStruct.Code = EMetaHumanCalibrationGeneratorErrorCode::InvalidConfig;
		ErrorStruct.Message = FString::Printf(TEXT("Invalid config for stereo calibration process: %s"), *ConfigValidity.GetError());

		UE_LOGF(LogMetaHumanCalibrationGenerator, Error, "%ls", *ErrorStruct.Message);
		return false;
	}

	PatternWidth = InConfig->BoardPatternWidth - 1;
	PatternHeight = InConfig->BoardPatternHeight - 1;
	PatternSquareSize = InConfig->BoardSquareSize;

	bInitialized = StereoCalibrator->Init(PatternWidth, PatternHeight, PatternSquareSize);
	return bInitialized;
}

bool UMetaHumanCalibrationGenerator::ConfigureCameras(const UFootageCaptureData* InCaptureData)
{
	bCamerasConfigured = false;

	if (InCaptureData->ImageSequences.Num() < 2)
	{
		ErrorStruct.Code = EMetaHumanCalibrationGeneratorErrorCode::InvalidCaptureData;
		ErrorStruct.Message = FString::Printf(TEXT("Stereo calibration process expects 2 cameras, but found %d"), InCaptureData->ImageSequences.Num());

		UE_LOGF(LogMetaHumanCalibrationGenerator, Error, "%ls", *ErrorStruct.Message);
		return false;
	}

	const UImgMediaSource* FirstCameraImageSource = InCaptureData->ImageSequences[0];
	const UImgMediaSource* SecondCameraImageSource = InCaptureData->ImageSequences[1];

	if (!IsValid(FirstCameraImageSource) || !IsValid(SecondCameraImageSource))
	{
		ErrorStruct.Code = EMetaHumanCalibrationGeneratorErrorCode::InvalidCaptureData;
		ErrorStruct.Message = TEXT("No valid cameras found");

		UE_LOGF(LogMetaHumanCalibrationGenerator, Error, "%ls", *ErrorStruct.Message);
		return false;
	}

	FString FirstCameraName = UE::MetaHuman::Image::GetCameraId(FirstCameraImageSource);
	FString SecondCameraName = UE::MetaHuman::Image::GetCameraId(SecondCameraImageSource);

	FIntVector2 FirstCameraImageDimensions;
	int32 NumberOfImages = 0;
	const bool bHasFirstCameraInfo = FImageSequenceUtils::GetImageSequenceInfoFromAsset(FirstCameraImageSource, FirstCameraImageDimensions, NumberOfImages);

	FIntVector2 SecondCameraImageDimensions;
	const bool bHasSecondCameraInfo = FImageSequenceUtils::GetImageSequenceInfoFromAsset(SecondCameraImageSource, SecondCameraImageDimensions, NumberOfImages);
	if (!bHasFirstCameraInfo || !bHasSecondCameraInfo)
	{
		ErrorStruct.Code = EMetaHumanCalibrationGeneratorErrorCode::InvalidCaptureData;
		ErrorStruct.Message = TEXT("Could not read image-sequence metadata from one or both camera streams");

		UE_LOGF(LogMetaHumanCalibrationGenerator, Error, "%ls", *ErrorStruct.Message);
		return false;
	}

	UE_LOGF(LogMetaHumanCalibrationGenerator, Display, "Adding %ls camera with image size %dx%d", *FirstCameraName, FirstCameraImageDimensions.X, FirstCameraImageDimensions.Y);
	StereoCalibrator->AddCamera(FirstCameraName, FirstCameraImageDimensions.X, FirstCameraImageDimensions.Y);

	UE_LOGF(LogMetaHumanCalibrationGenerator, Display, "Adding %ls camera with image size %dx%d", *SecondCameraName, SecondCameraImageDimensions.X, SecondCameraImageDimensions.Y);
	StereoCalibrator->AddCamera(SecondCameraName, SecondCameraImageDimensions.X, SecondCameraImageDimensions.Y);

	bCamerasConfigured = true;
	return bCamerasConfigured;
}

bool UMetaHumanCalibrationGenerator::Process(UFootageCaptureData* InCaptureData, const UMetaHumanCalibrationGeneratorOptions* InOptions)
{
	// Editor presentation: the same notifications as before, driven by the stages the operation reports.
	TSharedPtr<FMetaHumanCalibrationNotificationManager> NotificationManager = MakeShared<FMetaHumanCalibrationNotificationManager>();
	TOptional<EMetaHumanCalibrationStage> CurrentStage;

	FMetaHumanCalibrationCallbacks Callbacks;
	Callbacks.OnStageChanged = [this, &NotificationManager, &CurrentStage](EMetaHumanCalibrationStage InStage)
	{
		switch (InStage)
		{
		case EMetaHumanCalibrationStage::DetectingPattern:
			NotificationManager->NotificationOnBegin(LOCTEXT("CalibrationDetectionInProgress", "MetaHumanCalibrationGenerator: Waiting for chessboard pattern detection..."));
			break;

		case EMetaHumanCalibrationStage::Solving:
			NotificationManager->NotificationOnEnd(true);
			NotificationManager->NotificationOnBegin(LOCTEXT("CalibrationInProgress", "MetaHumanCalibrationGenerator: Waiting for calibration..."));
			break;

		case EMetaHumanCalibrationStage::CreatingAsset:
			NotificationManager->NotificationOnEnd(true, FText::Format(LOCTEXT("CalibrationSuccess", "Calibrated Successfully {0}"), LastRMSError));
			break;
		}

		CurrentStage = InStage;
	};

	const bool bSuccess = Process(InCaptureData, InOptions, Callbacks);

	if (!bSuccess && CurrentStage.IsSet() && CurrentStage.GetValue() != EMetaHumanCalibrationStage::CreatingAsset)
	{
		NotificationManager->NotificationOnEnd(false);
	}

	return bSuccess;
}

bool UMetaHumanCalibrationGenerator::Process(UFootageCaptureData* InCaptureData, const UMetaHumanCalibrationGeneratorOptions* InOptions, const FMetaHumanCalibrationCallbacks& InCallbacks)
{
	using namespace UE::MetaHuman::Private;
	using namespace UE::MetaHuman::Image;
	using namespace UE::CaptureManager;

	LastCreatedCalibration.Reset();

	auto IsCancelRequested = [&InCallbacks]()
	{
		return InCallbacks.ShouldCancel && InCallbacks.ShouldCancel();
	};

	auto ReportStage = [&InCallbacks](EMetaHumanCalibrationStage InStage)
	{
		if (InCallbacks.OnStageChanged)
		{
			InCallbacks.OnStageChanged(InStage);
		}
	};

	auto FailCanceled = [this]()
	{
		ErrorStruct.Code = EMetaHumanCalibrationGeneratorErrorCode::Canceled;
		ErrorStruct.Message = TEXT("Calibration was canceled before it finished.");

		UE_LOGF(LogMetaHumanCalibrationGenerator, Warning, "%ls", *ErrorStruct.Message);
		return false;
	};

	if (IsCancelRequested())
	{
		return FailCanceled();
	}

	if (!bInitialized)
	{
		// Backwards compatibility with old Options.
		PRAGMA_DISABLE_DEPRECATION_WARNINGS
		UMetaHumanCalibrationGeneratorConfig* Config = NewObject<UMetaHumanCalibrationGeneratorConfig>();
		Config->BoardPatternHeight = InOptions->BoardPatternHeight_DEPRECATED + 1;
		Config->BoardPatternWidth = InOptions->BoardPatternWidth_DEPRECATED + 1;
		Config->BoardSquareSize = InOptions->BoardSquareSize_DEPRECATED;
		PRAGMA_ENABLE_DEPRECATION_WARNINGS

		Init(Config);
	}

	TValueOrError<void, FString> OptionsValidity = InOptions->CheckOptionsValidity();
	if (OptionsValidity.HasError())
	{
		ErrorStruct.Code = EMetaHumanCalibrationGeneratorErrorCode::InvalidOptions;
		ErrorStruct.Message = FString::Printf(TEXT("Invalid options for stereo calibration process: %s"), *OptionsValidity.GetError());

		UE_LOGF(LogMetaHumanCalibrationGenerator, Error, "%ls", *ErrorStruct.Message);
		return false;
	}

	if (!bCamerasConfigured)
	{
		bool bConfigured = ConfigureCameras(InCaptureData);
		if (!bConfigured)
		{
			return false;
		}
	}

	TOptional<FMetaHumanCalibrationFrameResolver> ResolverOpt = FMetaHumanCalibrationFrameResolver::CreateFromCaptureData(InCaptureData);
	if (!ResolverOpt.IsSet())
	{
		ErrorStruct.Code = EMetaHumanCalibrationGeneratorErrorCode::FrameResolutionFailed;
		ErrorStruct.Message = TEXT("Frame Resolver is NOT valid.");

		UE_LOGF(LogMetaHumanCalibrationGenerator, Error, "%ls", *ErrorStruct.Message);
		return false;
	}

	FMetaHumanCalibrationFrameResolver Resolver = MoveTemp(ResolverOpt.GetValue());

	if (!Resolver.HasFrames())
	{
		ErrorStruct.Code = EMetaHumanCalibrationGeneratorErrorCode::NoMatchingFrames;
		ErrorStruct.Message = TEXT("No matching frames found.");

		UE_LOGF(LogMetaHumanCalibrationGenerator, Error, "%ls", *ErrorStruct.Message);
		return false;
	}

	FString FirstCameraName = GetCameraId(InCaptureData->ImageSequences[0]);
	FString SecondCameraName = GetCameraId(InCaptureData->ImageSequences[1]);

	FMetaHumanCalibrationPatternDetector::FPatternInfo PatternInfo =
	{
		.Width = PatternWidth,
		.Height = PatternHeight,
		.SquareSize = PatternSquareSize
	};

	using FFrameCameraPaths = TPair<TArray<FString>, TArray<FString>>;

	FFrameCameraPaths AllFramePaths;
	Resolver.GetFramePathsForCameraIndex(0, AllFramePaths.Key);
	Resolver.GetFramePathsForCameraIndex(1, AllFramePaths.Value);

	ReportStage(EMetaHumanCalibrationStage::DetectingPattern);

	FFrameCameraPaths SelectedFramePaths;
	if (!InOptions->SelectedFrames.IsEmpty())
	{
		SelectedFramePaths = FilterFramePaths(AllFramePaths, [&](int32 InFrameIndex) -> bool
		{
			return InOptions->SelectedFrames.Contains(InFrameIndex);
		});
	}
	else
	{
		SelectedFramePaths = FilterFramePaths(AllFramePaths, [&](int32 InFrameIndex) -> bool
		{
			PRAGMA_DISABLE_DEPRECATION_WARNINGS
			bool bShouldIncludeFrame = (InFrameIndex % InOptions->SampleRate_DEPRECATED) == 0;
			PRAGMA_ENABLE_DEPRECATION_WARNINGS

			return bShouldIncludeFrame;
		});
	}

	TUniquePtr<FMetaHumanCalibrationPatternDetector> PatternDetector =
		FMetaHumanCalibrationPatternDetector::CreateFromExistingCalibrator(StereoCalibrator, PatternInfo);

	if (InCallbacks.OnInitialized)
	{
		InCallbacks.OnInitialized(SelectedFramePaths.Key.Num());
	}

	// The detector checks its stop token between frames. Its progress callback runs on the detection workers after
	// each frame, which is where progress is reported and the caller's cancellation is polled.
	FStopRequester StopRequester;
	std::atomic<int32> CompletedFrames = 0;
	if (InCallbacks.ShouldCancel || InCallbacks.OnProgress)
	{
		PatternDetector->SetStopToken(StopRequester.CreateToken());
		PatternDetector->SetOnProgressReporter(FMetaHumanCalibrationPatternDetector::FProgressReporter::CreateLambda(
			[&StopRequester, &IsCancelRequested, &CompletedFrames, &InCallbacks](double)
			{
				const int32 Completed = ++CompletedFrames;
				if (InCallbacks.OnProgress)
				{
					InCallbacks.OnProgress(Completed);
				}

				if (IsCancelRequested())
				{
					StopRequester.RequestStop();
				}
			}));
	}

	auto OnFailureLambda = [AllFramePaths = MoveTemp(AllFramePaths), &SelectedFramePaths](const FMetaHumanCalibrationPatternDetector::FFramePaths& InFailedPaths, int32 InTry)
		-> TOptional<FMetaHumanCalibrationPatternDetector::FFramePaths>
		{
			int32 FirstCameraPathIndex = AllFramePaths.Key.IndexOfByKey(InFailedPaths.Key);
			int32 SecondCameraPathIndex = AllFramePaths.Value.IndexOfByKey(InFailedPaths.Value);

			check(FirstCameraPathIndex == SecondCameraPathIndex);

			const int32 FrameIndex = FirstCameraPathIndex;

			if (FrameIndex == INDEX_NONE)
			{
				return {};
			}

			const int32 NewFrameIndex = FrameIndex + InTry;

			FString NewFirstCameraPath;
			FString NewSecondCameraPath;

			if (AllFramePaths.Key.IsValidIndex(NewFrameIndex) && 
				AllFramePaths.Value.IsValidIndex(NewFrameIndex))
			{
				NewFirstCameraPath = AllFramePaths.Key[NewFrameIndex];
				NewSecondCameraPath = AllFramePaths.Value[NewFrameIndex];
			}

			if (NewFirstCameraPath.IsEmpty() || NewSecondCameraPath.IsEmpty())
			{
				return {};
			}

			if (SelectedFramePaths.Key.Contains(NewFirstCameraPath) ||
				SelectedFramePaths.Value.Contains(NewSecondCameraPath))
			{
				return {};
			}

			FMetaHumanCalibrationPatternDetector::FFramePaths NewFrame = { MoveTemp(NewFirstCameraPath), MoveTemp(NewSecondCameraPath) };
			return NewFrame;
		};

	FMetaHumanCalibrationPatternDetector::FOnFailureFrameProvider OnFailureFrameProvider =
		FMetaHumanCalibrationPatternDetector::FOnFailureFrameProvider::CreateLambda(MoveTemp(OnFailureLambda));

	FMetaHumanCalibrationPatternDetector::FDetectedFrames DetectedFrames =
		PatternDetector->DetectPatterns({ FirstCameraName, SecondCameraName }, 
										SelectedFramePaths, 
										{ 
											.MaximumEdgeBlurRatio = InOptions->GetMaximumEdgeBlurRatio(), 
											.LegacyAbsolutePixelThreshold = InOptions->GetLegacySharpnessThresholdPixels() 
										}, 
										MoveTemp(OnFailureFrameProvider));

	PatternDetector = nullptr;

	if (StopRequester.IsStopRequested() || IsCancelRequested())
	{
		return FailCanceled();
	}

	static constexpr int32 MinimumRequiredFrames = 3;
	bool bDetectionSuccess = !DetectedFrames.IsEmpty() && (DetectedFrames.Num() >= MinimumRequiredFrames);

	if (!bDetectionSuccess)
	{
		ErrorStruct.Code = EMetaHumanCalibrationGeneratorErrorCode::InsufficientFrames;
		ErrorStruct.Message = FString::Printf(TEXT("Not enough valid frames detected to run calibration (Minimum is %d)"), MinimumRequiredFrames);

		UE_LOGF(LogMetaHumanCalibrationGenerator, Error, "%ls", *ErrorStruct.Message);
		return false;
	}

	ReportStage(EMetaHumanCalibrationStage::Solving);

	TArray<FCameraCalibration> CameraCalibrations;
	double OutReprojectionError = 0.0f;

	TArray<FMetaHumanCalibrationPatternDetector::FDetectedFrame> DetectedFramesArray;
	DetectedFrames.GenerateValueArray(DetectedFramesArray);

	bool bResult = StereoCalibrator->Calibrate(DetectedFramesArray, CameraCalibrations, OutReprojectionError);

	if (!bResult)
	{
		ErrorStruct.Code = EMetaHumanCalibrationGeneratorErrorCode::CalibrationFailed;
		ErrorStruct.Message = TEXT("Failed to calibrate the footage");

		UE_LOGF(LogMetaHumanCalibrationGenerator, Error, "%ls", *ErrorStruct.Message);
		return false;
	}

	UE_LOGF(LogMetaHumanCalibrationGenerator, Display, "Successfully calibrated with reprojection error of %lf", OutReprojectionError);

	LastRMSError = OutReprojectionError;

	ReportStage(EMetaHumanCalibrationStage::CreatingAsset);

	// Last point at which a cancel leaves the capture data untouched.
	if (IsCancelRequested())
	{
		return FailCanceled();
	}

	LastCreatedCalibration = CreateCalibrationAssetOnGameThread(this, InOptions, MoveTemp(CameraCalibrations), nullptr, InCaptureData);
	if (LastCreatedCalibration.IsNull())
	{
		ErrorStruct.Code = EMetaHumanCalibrationGeneratorErrorCode::AssetCreationFailed;
		ErrorStruct.Message = FString::Format(TEXT("Failed to create the calibration asset named {0} at {1}"), { InOptions->AssetName, InOptions->PackagePath.Path });

		UE_LOGF(LogMetaHumanCalibrationGenerator, Error, "%ls", *ErrorStruct.Message);
		return false;
	}

	return true;
}

double UMetaHumanCalibrationGenerator::GetLastRMSError() const
{
	return LastRMSError;
}

FSoftObjectPath UMetaHumanCalibrationGenerator::GetLastCreatedCalibration() const
{
	return LastCreatedCalibration;
}

FString UMetaHumanCalibrationGenerator::GetLastError()
{
	FMetaHumanCalibrationGeneratorError CurrentError = ErrorStruct;
	ErrorStruct.Reset();

	return CurrentError.Message;
}

FMetaHumanCalibrationGeneratorError UMetaHumanCalibrationGenerator::GetLastErrorStruct()
{
	FMetaHumanCalibrationGeneratorError CurrentError = ErrorStruct;
	ErrorStruct.Reset();

	return CurrentError;
}

bool UMetaHumanCalibrationGenerator::Reset(const UMetaHumanCalibrationGeneratorConfig* InConfig, const UFootageCaptureData* InCaptureData)
{
	StereoCalibrator = MakeShared<UE::Wrappers::FMetaHumanStereoCalibrator>();

	bool bSuccess = Init(InConfig);

	if (!bSuccess)
	{
		return false;
	}

	bSuccess = ConfigureCameras(InCaptureData);

	return bSuccess;
}

bool UMetaHumanCalibrationGenerator::ExportCalibration(UCameraCalibration* InCameraCalibration, const FDirectoryPath& InPath)
{
	if (!InCameraCalibration)
	{
		UE_LOGF(LogMetaHumanCalibrationGenerator, Error, "Invalid camera calibration provided");
		return false;
	}

	if (InPath.Path.IsEmpty())
	{
		UE_LOGF(LogMetaHumanCalibrationGenerator, Error, "Invalid path provided");
		return false;
	}

	TSharedRef<UE::Wrappers::FMetaHumanStereoCalibrator> StereoCalibrator =
		MakeShared<UE::Wrappers::FMetaHumanStereoCalibrator>();

	TArray<FCameraCalibration> Calibrations;
	TArray<TPair<FString, FString>> StereoReconstructionPairs;
	InCameraCalibration->ConvertToTrackerNodeCameraModels(Calibrations, StereoReconstructionPairs);

	static constexpr FStringView CalibFileName = TEXT("calib.json");
	const FString BaseDirectory = InPath.Path / InCameraCalibration->GetName();

	IFileManager& FileManager = IFileManager::Get();
	if (!FileManager.DirectoryExists(*BaseDirectory))
	{
		bool bSuccess = FileManager.MakeDirectory(*BaseDirectory, true);
		if (!bSuccess)
		{
			UE_LOGF(LogMetaHumanCalibrationGenerator, Error, "Failed to create a directory: %ls", *BaseDirectory);
			return false;
		}
	}

	const FString FullFilePath = BaseDirectory / FString(CalibFileName);
	return StereoCalibrator->ExportCalibrations(Calibrations, FullFilePath);
}

UMetaHumanCalibrateAsyncResult* UMetaHumanCalibrationGenerator::GenerateCalibration(
	UFootageCaptureData* CaptureData,
	FMetaHumanCalibrationBoardConfig BoardConfig,
	FMetaHumanCalibrationGenerateParams Params)
{
	using namespace UE::AsyncFunctionResult;
	using namespace UE::MetaHuman::CalibrationGeneration;

	check(IsInGameThread());

	// Cheap checks first; a rejection settles the result before it is returned, without a toast.
	TOptional<FString> ArgumentError = ValidateCommonArguments(BoardConfig, Params);
	if (!ArgumentError)
	{
		ArgumentError = ValidateGenerateArguments(Params);
	}

	if (ArgumentError)
	{
		return MakeErrorResult<UMetaHumanCalibrateAsyncResult>(ArgumentError.GetValue());
	}

	TValueOrError<FCaptureInfo, FString> CaptureInfo = ValidateCapture(CaptureData);
	if (CaptureInfo.HasError())
	{
		return MakeErrorResult<UMetaHumanCalibrateAsyncResult>(CaptureInfo.GetError());
	}

	if (TOptional<FString> FramesError = ValidateSelectedFrames(Params.SelectedFrames, CaptureInfo.GetValue().SharedFrameCount))
	{
		return MakeErrorResult<UMetaHumanCalibrateAsyncResult>(FramesError.GetValue());
	}

	// ValidateCapture rejects a null capture.
	check(CaptureData);

	UMetaHumanCalibrateAsyncResult* Result = NewObject<UMetaHumanCalibrateAsyncResult>();

	// The same steps as the instance API, on a generator private to this call. UObjects are created on the game
	// thread and kept alive by the worker until it finishes.
	TStrongObjectPtr<UFootageCaptureData> CaptureRef(CaptureData);
	TStrongObjectPtr<UMetaHumanCalibrationGeneratorConfig> ConfigRef(BuildGeneratorConfig(BoardConfig));
	TStrongObjectPtr<UMetaHumanCalibrationGeneratorOptions> OptionsRef(BuildGeneratorOptions(CaptureData, Params, CaptureInfo.GetValue()));
	TStrongObjectPtr<UMetaHumanCalibrationGenerator> GeneratorRef(NewObject<UMetaHumanCalibrationGenerator>());
	TStrongObjectPtr<UMetaHumanCalibrationAutoFrameSelector> SelectorRef(NewObject<UMetaHumanCalibrationAutoFrameSelector>());

	const FText CaptureName = FText::FromString(CaptureData->GetName());
	const FText ToastTitle = FText::Format(LOCTEXT("GenerateToastTitleFmt", "Generating calibration for {0}"), CaptureName);

	Result->Start();
	TSharedPtr<FCaptureProgressNotifier> Toast = Result->OpenProgressToast(ToastTitle, MakeProgressToastFormat());

	Async(EAsyncExecution::ThreadPool,
		[Result, Toast, CaptureName, ToastTitle, CaptureRef, ConfigRef, OptionsRef, GeneratorRef, SelectorRef, bSaveAssets = Params.bAutoSaveAssets]()
		{
			ON_SCOPE_EXIT
			{
				Result->Finish();
			};

			auto Fail = [Result, &Toast, &ToastTitle](const FString& InError)
			{
				Result->SetError(InError);
				FinishProgressToast(Toast, InError, FText::GetEmpty(), ToastTitle);
			};

			const FString CanceledMessage = FormatError(ErrorLabel::Canceled,
				TEXT("Calibration was canceled before it finished. No calibration asset was created and the capture is unchanged. Do not retry unless asked."));

			FMetaHumanCalibrationCallbacks Callbacks = MakeProgressCallbacks(Result, Toast);
			Callbacks.OnStageChanged = [Toast, CaptureName](EMetaHumanCalibrationStage InStage)
			{
				switch (InStage)
				{
				case EMetaHumanCalibrationStage::DetectingPattern:
					SetProgressToastStage(Toast, FText::Format(LOCTEXT("GenerateToastDetectingFmt", "Calibrating {0}: detecting the chessboard"), CaptureName));
					break;
				case EMetaHumanCalibrationStage::Solving:
					SetProgressToastStage(Toast, FText::Format(LOCTEXT("GenerateToastSolvingFmt", "Calibrating {0}: solving"), CaptureName));
					break;
				case EMetaHumanCalibrationStage::CreatingAsset:
					SetProgressToastStage(Toast, FText::Format(LOCTEXT("GenerateToastCreatingFmt", "Calibrating {0}: creating the calibration asset"), CaptureName));
					break;
				}
			};

			UFootageCaptureData* Capture = CaptureRef.Get();
			UMetaHumanCalibrationGeneratorOptions* GeneratorOptions = OptionsRef.Get();

			if (GeneratorOptions->SelectedFrames.IsEmpty())
			{
				SetProgressToastStage(Toast, FText::Format(LOCTEXT("GenerateToastSelectingFmt", "Calibrating {0}: selecting frames"), CaptureName));

				TValueOrError<TArray<int32>, FMetaHumanCalibrationGeneratorError> Selection =
					SelectorRef->Run(Capture, ConfigRef.Get(), GeneratorOptions, Callbacks);

				if (Selection.HasError())
				{
					Fail(Selection.GetError().Code == EMetaHumanCalibrationGeneratorErrorCode::Canceled ? CanceledMessage : ClassifyGeneratorError(Selection.GetError()));
					return;
				}

				TArray<int32> SelectedFrames = Selection.StealValue();
				if (SelectedFrames.Num() < MinimumCalibrationFrames)
				{
					Fail(FormatError(ErrorLabel::ChessboardNotFound, FString::Printf(
						TEXT("Automatic frame selection found %d usable frames with a clearly visible chessboard; at least %d are needed. Re-shoot with a clearer, closer board, raise MaximumEdgeBlurPercent, or narrow RegionCameraA/B."),
						SelectedFrames.Num(), MinimumCalibrationFrames)));
					return;
				}

				// Private to this call, so writing it off the game thread is safe.
				GeneratorOptions->SelectedFrames = MoveTemp(SelectedFrames);
			}

			UMetaHumanCalibrationGenerator* Generator = GeneratorRef.Get();
			if (!Generator->Init(ConfigRef.Get()))
			{
				FMetaHumanCalibrationGeneratorError Error = Generator->GetLastErrorStruct();
				Fail(Error.Code == EMetaHumanCalibrationGeneratorErrorCode::None
					? FormatError(ErrorLabel::SolverError, TEXT("The stereo calibrator failed to initialize for this board configuration (internal solver error); escalate."))
					: ClassifyGeneratorError(Error));
				return;
			}

			if (!Generator->Process(Capture, GeneratorOptions, Callbacks))
			{
				FMetaHumanCalibrationGeneratorError Error = Generator->GetLastErrorStruct();
				Fail(Error.Code == EMetaHumanCalibrationGeneratorErrorCode::Canceled ? CanceledMessage : ClassifyGeneratorError(Error));
				return;
			}

			// Reported by this call's own generator, so a concurrent run on the same capture cannot be mistaken for it.
			const FSoftObjectPath Created = Generator->GetLastCreatedCalibration();
			if (Created.IsNull())
			{
				Fail(FormatError(ErrorLabel::AssetCreationFailed,
					TEXT("The calibration solve succeeded but the created asset was not reported; escalate.")));
				return;
			}

			FMetaHumanCalibrateResult Payload;
			Payload.RMSError = Generator->GetLastRMSError();
			Payload.CalibrationAssetPath = Created;
			Payload.FrameIndices = GeneratorOptions->SelectedFrames;

			// Saving is not part of the result: the asset exists on the capture either way, and an error here would only
			// prompt a retry that creates a second asset.
			FText SuccessMessage = FText::Format(LOCTEXT("GenerateToastSucceededFmt", "Generated {0} for {1} (RMS error {2} px)"),
				FText::FromString(Created.GetAssetName()), CaptureName, FText::AsNumber(Payload.RMSError));

			if (bSaveAssets && !UE::MetaHuman::Private::SaveCreatedCalibration(Created, Capture))
			{
				UE_LOGF(LogMetaHumanCalibrationGenerator, Warning, "Created %ls but could not save it or the capture %ls; save them from the editor.",
					*Created.ToString(), *Capture->GetPathName());
				SuccessMessage = FText::Format(LOCTEXT("GenerateToastNotSavedFmt", "{0}. Not saved; see the Output Log."), SuccessMessage);
			}

			FinishProgressToast(Toast, FString(), SuccessMessage, FText::GetEmpty());

			Result->SetValue(MoveTemp(Payload));
		});

	return Result;
}

namespace UE::MetaHuman::Private
{

static TOptional<FString> ValidateBoardConfigFilePath(const FString& InFilePath)
{
	using namespace UE::MetaHuman::CalibrationGeneration;

	// FPaths::IsRelative counts any "<letter>:" prefix as rooted, but "C:Board.json" is relative to that drive's current folder.
	const bool bDriveRelative = InFilePath.Len() >= 2 && InFilePath[1] == TEXT(':')
		&& (InFilePath.Len() == 2 || (InFilePath[2] != TEXT('/') && InFilePath[2] != TEXT('\\')));

	if (InFilePath.IsEmpty() || FPaths::IsRelative(InFilePath) || bDriveRelative)
	{
		return FormatError(ErrorLabel::InvalidFilePath, FString::Printf(TEXT("FilePath must be an absolute file path, not '%s'."), *InFilePath));
	}

	return {};
}

}

UMetaHumanDetectBoardAsyncResult* UMetaHumanCalibrationGenerator::DetectCalibrationBoard(
	UFootageCaptureData* CaptureData,
	FMetaHumanCalibrationBoardConfig BoardConfig,
	TArray<int32> FrameIndices,
	float MaximumEdgeBlurPercent)
{
	using namespace UE::AsyncFunctionResult;
	using namespace UE::MetaHuman::CalibrationGeneration;
	using FDiagnosis = FMetaHumanCalibrationPatternDetector::FFrameDiagnosis;
	using EOutcome = FMetaHumanCalibrationPatternDetector::EOutcome;

	check(IsInGameThread());

	TOptional<FString> ArgumentError = ValidateBoardConfig(BoardConfig);
	if (!ArgumentError)
	{
		ArgumentError = ValidateMaximumEdgeBlurPercent(MaximumEdgeBlurPercent);
	}

	if (ArgumentError)
	{
		return MakeErrorResult<UMetaHumanDetectBoardAsyncResult>(ArgumentError.GetValue());
	}

	if (FrameIndices.IsEmpty())
	{
		return MakeErrorResult<UMetaHumanDetectBoardAsyncResult>(FormatError(ErrorLabel::InvalidOptions,
			TEXT("FrameIndices is empty. Pass at least one frame index shared by both cameras, such as those returned by ProposeCalibrationFrames.")));
	}

	TValueOrError<FCaptureInfo, FString> CaptureInfo = ValidateCapture(CaptureData);
	if (CaptureInfo.HasError())
	{
		return MakeErrorResult<UMetaHumanDetectBoardAsyncResult>(CaptureInfo.GetError());
	}

	if (TOptional<FString> FramesError = ValidateSelectedFrames(FrameIndices, CaptureInfo.GetValue().SharedFrameCount, TEXT("FrameIndices")))
	{
		return MakeErrorResult<UMetaHumanDetectBoardAsyncResult>(FramesError.GetValue());
	}

	// ValidateCapture rejects a null capture.
	check(CaptureData);

	TOptional<FMetaHumanCalibrationFrameResolver> Resolver = FMetaHumanCalibrationFrameResolver::CreateFromCaptureData(CaptureData);
	if (!Resolver.IsSet())
	{
		return MakeErrorResult<UMetaHumanDetectBoardAsyncResult>(FormatError(ErrorLabel::FrameResolutionFailed,
			TEXT("The two camera streams could not be aligned into stereo frames. Re-ingest or repair the capture.")));
	}

	TArray<int32> Frames = MoveTemp(FrameIndices);
	Frames.Sort();
	Frames.SetNum(Algo::Unique(Frames));

	// Everything the worker needs is read here, on the game thread.
	TArray<TPair<FString, FString>> FramePaths;
	FramePaths.Reserve(Frames.Num());
	for (const int32 Frame : Frames)
	{
		FMetaHumanCalibrationFramePaths Paths;
		if (!Resolver->GetCalibrationFramePathsForFrameIndex(Frame, Paths))
		{
			return MakeErrorResult<UMetaHumanDetectBoardAsyncResult>(FormatError(ErrorLabel::FrameResolutionFailed, FString::Printf(
				TEXT("Frame %d could not be matched to an image in each camera stream. Re-ingest or repair the capture."), Frame)));
		}
		FramePaths.Emplace(MoveTemp(Paths.FirstCamera), MoveTemp(Paths.SecondCamera));
	}

	const TPair<FString, FString> CameraNames(UE::MetaHuman::Image::GetCameraId(CaptureData->ImageSequences[0]), UE::MetaHuman::Image::GetCameraId(CaptureData->ImageSequences[1]));
	const TPair<FIntVector2, FIntVector2> CameraSizes(CaptureInfo.GetValue().CameraASize, CaptureInfo.GetValue().CameraBSize);

	// The window's Select button detects inner corners at the Scale Factor setting and fills the Coverage Map grid.
	// A script can set them in memory beyond what Project Settings allows.
	const UMetaHumanCalibrationGeneratorSettings* Settings = GetDefault<UMetaHumanCalibrationGeneratorSettings>();
	const FString SettingError = Settings->FindOutOfRangeSetting({
		GET_MEMBER_NAME_CHECKED(UMetaHumanCalibrationGeneratorSettings, ScaleFactor),
		GET_MEMBER_NAME_CHECKED(UMetaHumanCalibrationGeneratorSettings, CoverageMap),
		GET_MEMBER_NAME_CHECKED(UMetaHumanCalibrationGeneratorSettings, NumberOfPointsThreshold) });
	if (!SettingError.IsEmpty())
	{
		return MakeErrorResult<UMetaHumanDetectBoardAsyncResult>(FormatError(ErrorLabel::InvalidOptions, FString::Printf(
			TEXT("The Calibration Generator settings are out of range: %s. Fix the setting in Project Settings or with set_editor_property."), *SettingError)));
	}

	const float Scale = Settings->ScaleFactor;
	const FIntVector2 CoverageMap = Settings->CoverageMap;
	const int32 CoveredCellCornerCount = Settings->NumberOfPointsThreshold;

	const FMetaHumanCalibrationPatternDetector::FPatternInfo PatternInfo =
	{
		.Width = BoardConfig.BoardPatternWidth - 1,
		.Height = BoardConfig.BoardPatternHeight - 1,
		.SquareSize = BoardConfig.BoardSquareSizeCm
	};

	const FMetaHumanCalibrationPatternDetector::FSharpnessCriterion Criterion = { .MaximumEdgeBlurRatio = MaximumEdgeBlurPercent / 100.0f };

	UMetaHumanDetectBoardAsyncResult* Result = NewObject<UMetaHumanDetectBoardAsyncResult>();

	const FText CaptureName = FText::FromString(CaptureData->GetName());
	const FText ToastTitle = FText::Format(LOCTEXT("DetectToastTitleFmt", "Detecting the chessboard on {0}"), CaptureName);

	Result->Start();
	TSharedPtr<FCaptureProgressNotifier> Toast = Result->OpenProgressToast(ToastTitle, MakeProgressToastFormat());

	Async(EAsyncExecution::ThreadPool,
		[Result, Toast, CaptureName, ToastTitle, Frames = MoveTemp(Frames), FramePaths = MoveTemp(FramePaths), CameraNames, CameraSizes, Scale, CoverageMap, CoveredCellCornerCount, PatternInfo, Criterion]()
		{
			ON_SCOPE_EXIT
			{
				Result->Finish();
			};

			auto Fail = [Result, &Toast, &ToastTitle](const FString& InError)
			{
				Result->SetError(InError);
				FinishProgressToast(Toast, InError, FText::GetEmpty(), ToastTitle);
			};

			TUniquePtr<FMetaHumanCalibrationPatternDetector> Detector = FMetaHumanCalibrationPatternDetector::CreateFromNew(
				PatternInfo, { { CameraNames.Key, CameraSizes.Key }, { CameraNames.Value, CameraSizes.Value } }, Scale);
			if (!Detector)
			{
				Fail(FormatError(ErrorLabel::SolverError,
					TEXT("The chessboard detector could not be set up for this board and these camera resolutions (internal error); escalate.")));
				return;
			}

			const FMetaHumanCalibrationCallbacks Callbacks = MakeProgressCallbacks(Result, Toast);
			Callbacks.OnInitialized(Frames.Num());

			TArray<FDiagnosis> Diagnoses;
			Diagnoses.SetNum(Frames.Num());
			std::atomic<int32> NextFrame = 0;
			std::atomic<int32> CompletedFrames = 0;
			std::atomic<bool> bCanceled = false;

			// Each worker holds two decoded full-resolution images, so cap them as the window's detection does.
			static constexpr int32 MaximumNumberOfWorkers = 8;
			ParallelFor(FMath::Min(Frames.Num(), MaximumNumberOfWorkers), [&](int32)
			{
				for (int32 Index = NextFrame++; Index < Frames.Num(); Index = NextFrame++)
				{
					if (bCanceled.load() || Callbacks.ShouldCancel())
					{
						bCanceled = true;
						return;
					}

					Diagnoses[Index] = Detector->DiagnosePattern(CameraNames, FramePaths[Index], Criterion);
					Callbacks.OnProgress(++CompletedFrames);
				}
			});

			if (bCanceled.load() || Callbacks.ShouldCancel())
			{
				Fail(FormatError(ErrorLabel::Canceled, TEXT("Chessboard detection was canceled before it finished. Do not retry unless asked.")));
				return;
			}

			for (int32 Index = 0; Index < Frames.Num(); ++Index)
			{
				if (Diagnoses[Index].Outcome == EOutcome::ImageUnreadable)
				{
					const bool bFirstUnreadable = !Diagnoses[Index].First.bImageReadable;
					Fail(FormatError(ErrorLabel::InvalidCaptureData, FString::Printf(
						TEXT("The image of frame %d could not be read for camera %s (%s). Re-ingest or repair the capture."),
						Frames[Index], bFirstUnreadable ? TEXT("A") : TEXT("B"), bFirstUnreadable ? *FramePaths[Index].Key : *FramePaths[Index].Value)));
					return;
				}
			}

			FMetaHumanChessboardPointCounter Counter(FVector2D(CoverageMap.X, CoverageMap.Y), CameraNames, CameraSizes);

			FMetaHumanDetectBoardResult Payload;
			Payload.Frames.Reserve(Frames.Num());
			for (int32 Index = 0; Index < Frames.Num(); ++Index)
			{
				FDiagnosis& Diagnosis = Diagnoses[Index];

				FMetaHumanCalibrationFrameDetection& Detection = Payload.Frames.AddDefaulted_GetRef();
				Detection.FrameIndex = Frames[Index];
				Detection.Status = Diagnosis.Outcome == EOutcome::Detected ? EMetaHumanCalibrationBoardDetectionStatus::Detected
					: Diagnosis.Outcome == EOutcome::TooBlurry ? EMetaHumanCalibrationBoardDetectionStatus::TooBlurry
					: EMetaHumanCalibrationBoardDetectionStatus::NotFound;
				Detection.bFoundInCameraA = Diagnosis.First.bFound;
				Detection.bFoundInCameraB = Diagnosis.Second.bFound;
				Detection.EdgeBlurPercentCameraA = static_cast<float>(Diagnosis.First.EdgeBlurRatio.Get(0.0) * 100.0);
				Detection.EdgeBlurPercentCameraB = static_cast<float>(Diagnosis.Second.EdgeBlurRatio.Get(0.0) * 100.0);
				Detection.CornersCameraA = MoveTemp(Diagnosis.First.Corners);
				Detection.CornersCameraB = MoveTemp(Diagnosis.Second.Corners);

				if (Detection.Status == EMetaHumanCalibrationBoardDetectionStatus::Detected)
				{
					Counter.Update(CameraNames.Key, Detection.CornersCameraA);
					Counter.Update(CameraNames.Value, Detection.CornersCameraB);
					++Payload.DetectedFrameCount;
				}
			}

			auto FillCoverage = [&Counter, CoveredCellCornerCount](const FString& InCamera, TArray<int32>& OutCounts, float& OutCoveredFraction)
			{
				const TArray<int32> Blocks = Counter.GetBlockIndices(InCamera);
				int32 CoveredBlocks = 0;
				for (const int32 Block : Blocks)
				{
					const int32 Count = Counter.GetCountForBlock(InCamera, Block).Get(0);
					OutCounts.Add(Count);
					CoveredBlocks += Count >= CoveredCellCornerCount ? 1 : 0;
				}
				OutCoveredFraction = Blocks.IsEmpty() ? 0.0f : static_cast<float>(CoveredBlocks) / Blocks.Num();
			};

			Payload.CoverageGridSize = FIntPoint(CoverageMap.X, CoverageMap.Y);
			Payload.CoveredCellCornerCount = CoveredCellCornerCount;
			FillCoverage(CameraNames.Key, Payload.CoverageCameraA, Payload.CoveredFractionCameraA);
			FillCoverage(CameraNames.Value, Payload.CoverageCameraB, Payload.CoveredFractionCameraB);

			FinishProgressToast(Toast, FString(), FText::Format(LOCTEXT("DetectToastSucceededFmt", "Chessboard detected on {0} of {1} frames of {2}"),
				FText::AsNumber(Payload.DetectedFrameCount), FText::AsNumber(Frames.Num()), CaptureName), FText::GetEmpty());

			Result->SetValue(MoveTemp(Payload));
		});

	return Result;
}

void UMetaHumanCalibrationGenerator::SaveBoardConfig(FMetaHumanCalibrationBoardConfig BoardConfig, const FString& FilePath)
{
	using namespace UE::MetaHuman::CalibrationGeneration;

	if (TOptional<FString> Error = ValidateBoardConfig(BoardConfig))
	{
		UKismetSystemLibrary::RaiseScriptError(Error.GetValue());
		return;
	}

	if (TOptional<FString> Error = UE::MetaHuman::Private::ValidateBoardConfigFilePath(FilePath))
	{
		UKismetSystemLibrary::RaiseScriptError(Error.GetValue());
		return;
	}

	if (!WriteBoardConfigFile(*BuildGeneratorConfig(BoardConfig), FilePath))
	{
		UKismetSystemLibrary::RaiseScriptError(FormatError(ErrorLabel::FileError, FString::Printf(TEXT("Could not write '%s'."), *FilePath)));
	}
}

FMetaHumanCalibrationBoardConfig UMetaHumanCalibrationGenerator::LoadBoardConfig(const FString& FilePath)
{
	using namespace UE::MetaHuman::CalibrationGeneration;

	if (TOptional<FString> Error = UE::MetaHuman::Private::ValidateBoardConfigFilePath(FilePath))
	{
		UKismetSystemLibrary::RaiseScriptError(Error.GetValue());
		return {};
	}

	if (!IFileManager::Get().FileExists(*FilePath))
	{
		UKismetSystemLibrary::RaiseScriptError(FormatError(ErrorLabel::InvalidFilePath, FString::Printf(TEXT("No file exists at '%s'."), *FilePath)));
		return {};
	}

	const TSharedPtr<FJsonObject> JsonObject = ReadBoardConfigFile(FilePath);
	if (!JsonObject)
	{
		UKismetSystemLibrary::RaiseScriptError(FormatError(ErrorLabel::FileError, FString::Printf(TEXT("'%s' is not a JSON board config."), *FilePath)));
		return {};
	}

	// The editor's Open Config keeps defaults for missing fields; a script asked for this file's board, so require all of it.
	// Fields are looked up under the key names WriteBoardConfigFile writes (the converter's standardized case).
	struct FRequiredField
	{
		const TCHAR* Name;
		bool bWholeNumber;
	};
	for (const FRequiredField& Field : { FRequiredField{ GET_MEMBER_NAME_STRING_CHECKED(UMetaHumanCalibrationGeneratorConfig, BoardPatternWidth), true },
										 FRequiredField{ GET_MEMBER_NAME_STRING_CHECKED(UMetaHumanCalibrationGeneratorConfig, BoardPatternHeight), true },
										 FRequiredField{ GET_MEMBER_NAME_STRING_CHECKED(UMetaHumanCalibrationGeneratorConfig, BoardSquareSize), false } })
	{
		const FString Key = FJsonObjectConverter::StandardizeCase(Field.Name);
		if (!JsonObject->HasTypedField<EJson::Number>(Key))
		{
			UKismetSystemLibrary::RaiseScriptError(FormatError(ErrorLabel::FileError,
				FString::Printf(TEXT("'%s' is not a board config: it has no numeric '%s' field."), *FilePath, *Key)));
			return {};
		}

		// The converter truncates a fractional number into an integer field, which would silently load a different board.
		const double Value = JsonObject->GetNumberField(Key);
		if (Field.bWholeNumber && Value != FMath::FloorToDouble(Value))
		{
			UKismetSystemLibrary::RaiseScriptError(FormatError(ErrorLabel::FileError,
				FString::Printf(TEXT("'%s' must be a whole number in '%s', not %s."), *Key, *FilePath, *FString::SanitizeFloat(Value))));
			return {};
		}
	}

	const UMetaHumanCalibrationGeneratorConfig* Config = BoardConfigFromJson(JsonObject.ToSharedRef());
	if (!Config)
	{
		UKismetSystemLibrary::RaiseScriptError(FormatError(ErrorLabel::FileError, FString::Printf(TEXT("'%s' is not a board config."), *FilePath)));
		return {};
	}

	FMetaHumanCalibrationBoardConfig BoardConfig;
	BoardConfig.BoardPatternWidth = Config->BoardPatternWidth;
	BoardConfig.BoardPatternHeight = Config->BoardPatternHeight;
	BoardConfig.BoardSquareSizeCm = Config->BoardSquareSize;

	if (TOptional<FString> Error = ValidateBoardConfig(BoardConfig))
	{
		UKismetSystemLibrary::RaiseScriptError(Error.GetValue());
		return {};
	}

	return BoardConfig;
}

#undef LOCTEXT_NAMESPACE
