// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanCalibrationAutoFrameSelector.h"

#include "MetaHumanCalibrationGenerationUtils.h"
#include "CaptureProgressNotifier.h"
#include "MetaHumanCalibrationPatternDetector.h"
#include "Utils/MetaHumanCalibrationAutoFrameSelection.h"
#include "Utils/MetaHumanCalibrationFrameResolver.h"

#include "ImageSequenceUtils.h"
#include "ImgMediaSource.h"

#include "Settings/MetaHumanCalibrationGeneratorSettings.h"

#include "Utils/MetaHumanCalibrationUtils.h"

#include "Async/Async.h"
#include "AsyncFunctionResult/AsyncFunctionResultUtils.h"
#include "Misc/ScopeExit.h"
#include "Misc/ScopedSlowTask.h"
#include "Tasks/Task.h"
#include "Async/Fundamental/Task.h"
#include "Async/Monitor.h"
#include "UObject/StrongObjectPtr.h"

#define LOCTEXT_NAMESPACE "UMetaHumanCalibrationAutoFrameSelector"

DEFINE_LOG_CATEGORY_STATIC(LogMetaHumanCalibrationAutoFrameSelector, Log, All);

namespace UE::MetaHuman::Private
{

static TValueOrError<TArray<int32>, FMetaHumanCalibrationGeneratorError> MakeFrameSelectionError(EMetaHumanCalibrationGeneratorErrorCode InCode, FString InMessage)
{
	FMetaHumanCalibrationGeneratorError Error;
	Error.Code = InCode;
	Error.Message = MoveTemp(InMessage);
	return MakeError(MoveTemp(Error));
}

} // namespace UE::MetaHuman::Private

TArray<int32> UMetaHumanCalibrationAutoFrameSelector::Run(const UFootageCaptureData* InCaptureData,
														  const UMetaHumanCalibrationGeneratorConfig* InConfig,
														  const UMetaHumanCalibrationGeneratorOptions* InOptions)
{
	// Created once the number of frames is known, so the dialog is sized correctly from the start.
	TUniquePtr<FScopedSlowTask> SlowTask;
	int32 ReportedFrames = 0;

	FMetaHumanCalibrationCallbacks Callbacks;
	Callbacks.OnInitialized = [&SlowTask](int32 InTotalFrameCount)
	{
		SlowTask = MakeUnique<FScopedSlowTask>(InTotalFrameCount, LOCTEXT("AutoFrameSelection_TaskMessage", "Running automatic frame selection process"));
		SlowTask->MakeDialog(true);
	};

	Callbacks.OnProgress = [&SlowTask, &ReportedFrames](int32 InCompletedFrameCount)
	{
		if (SlowTask && InCompletedFrameCount > ReportedFrames)
		{
			SlowTask->EnterProgressFrame(InCompletedFrameCount - ReportedFrames);
			ReportedFrames = InCompletedFrameCount;
		}
	};

	Callbacks.ShouldCancel = [&SlowTask]()
	{
		return SlowTask && SlowTask->ShouldCancel();
	};

	TValueOrError<TArray<int32>, FMetaHumanCalibrationGeneratorError> Result = Run(InCaptureData, InConfig, InOptions, Callbacks);
	if (Result.HasError())
	{
		if (Result.GetError().Code != EMetaHumanCalibrationGeneratorErrorCode::Canceled)
		{
			UE_LOGF(LogMetaHumanCalibrationAutoFrameSelector, Error, "%ls", *Result.GetError().Message);
		}
		return TArray<int32>();
	}

	return Result.StealValue();
}

TValueOrError<TArray<int32>, FMetaHumanCalibrationGeneratorError> UMetaHumanCalibrationAutoFrameSelector::Run(const UFootageCaptureData* InCaptureData,
																											  const UMetaHumanCalibrationGeneratorConfig* InConfig,
																											  const UMetaHumanCalibrationGeneratorOptions* InOptions,
																											  const FMetaHumanCalibrationCallbacks& InCallbacks)
{
	using namespace UE::MetaHuman::Image;
	using namespace UE::MetaHuman::Private;
	using ECode = EMetaHumanCalibrationGeneratorErrorCode;

	if (InCallbacks.ShouldCancel && InCallbacks.ShouldCancel())
	{
		return MakeFrameSelectionError(ECode::Canceled, TEXT("Automatic frame selection was canceled."));
	}

	if (!IsValid(InCaptureData))
	{
		return MakeFrameSelectionError(ECode::InvalidCaptureData, TEXT("Invalid Capture Data asset provided"));
	}

	if (!IsValid(InConfig))
	{
		return MakeFrameSelectionError(ECode::InvalidConfig, TEXT("Invalid Config object provided"));
	}

	TValueOrError<void, FString> ConfigValid = InConfig->CheckConfigValidity();
	if (ConfigValid.HasError())
	{
		return MakeFrameSelectionError(ECode::InvalidConfig, FString::Printf(TEXT("Config doesn't pass validity check: %s"), *ConfigValid.GetError()));
	}

	if (!IsValid(InOptions))
	{
		return MakeFrameSelectionError(ECode::InvalidOptions, TEXT("Invalid Options object provided"));
	}

	if (InCaptureData->ImageSequences.Num() < 2)
	{
		return MakeFrameSelectionError(ECode::InvalidCaptureData,
			FString::Printf(TEXT("Stereo calibration process expects 2 cameras, but found %d"), InCaptureData->ImageSequences.Num()));
	}

	FMetaHumanCalibrationPatternDetector::FPatternInfo PatternInfo = {
		.Width = InConfig->BoardPatternWidth - 1,
		.Height = InConfig->BoardPatternHeight - 1,
		.SquareSize = InConfig->BoardSquareSize
	};

	TArray<FMetaHumanCalibrationPatternDetector::FCameraInfo> Cameras;
	for (const UImgMediaSource* ImageSource : InCaptureData->ImageSequences)
	{
		if (!IsValid(ImageSource))
		{
			return MakeFrameSelectionError(ECode::InvalidCaptureData, TEXT("Invalid Image Media Source asset provided"));
		}

		FIntVector2 ImageDimensions;
		int32 NumberOfImages = 0;
		FImageSequenceUtils::GetImageSequenceInfoFromAsset(ImageSource, ImageDimensions, NumberOfImages);

		FMetaHumanCalibrationPatternDetector::FCameraInfo CameraInfo =
		{
			.Name = ImageSource->GetName(),
			.Dimensions = ImageDimensions
		};

		Cameras.Add(MoveTemp(CameraInfo));
	}
	
	const UMetaHumanCalibrationGeneratorSettings* Settings = GetDefault<UMetaHumanCalibrationGeneratorSettings>();

	TUniquePtr<FMetaHumanCalibrationPatternDetector> PatternDetector =
		FMetaHumanCalibrationPatternDetector::CreateFromNew(PatternInfo, Cameras, Settings->ScaleFactor);

	using FFrameCameraPaths = TPair<TArray<FString>, TArray<FString>>;
	FFrameCameraPaths CameraPaths;

	TOptional<FMetaHumanCalibrationFrameResolver> ResolverOpt = FMetaHumanCalibrationFrameResolver::CreateFromCaptureData(InCaptureData);
	if (!ResolverOpt.IsSet())
	{
		return MakeFrameSelectionError(ECode::FrameResolutionFailed, TEXT("Frame Resolver is NOT valid."));
	}

	FMetaHumanCalibrationFrameResolver Resolver = MoveTemp(ResolverOpt.GetValue());

	if (!Resolver.HasFrames())
	{
		return MakeFrameSelectionError(ECode::NoMatchingFrames, TEXT("No matching frames found."));
	}

	Resolver.GetFramePathsForCameraIndex(0, CameraPaths.Key);
	Resolver.GetFramePathsForCameraIndex(1, CameraPaths.Value);

	TArray<int32> FilteredFrameIndices;

	TPair<TArray<FString>, TArray<FString>> FilteredFramePaths =
		FilterFramePaths(CameraPaths, [&FilteredFrameIndices, SampleRate = Settings->AutomaticFrameSelectionSampleRate](int32 InFrame)
	{
		if (InFrame % SampleRate == 0)
		{
			FilteredFrameIndices.Add(InFrame);
			return true;
		}

		return false;
	});

	TPair<FString, FString> CameraPair;
	CameraPair.Key = Cameras[0].Name;
	CameraPair.Value = Cameras[1].Name;

	TPair<FIntVector2, FIntVector2> DimensionsPair;
	DimensionsPair.Key = Cameras[0].Dimensions;
	DimensionsPair.Value = Cameras[1].Dimensions;

	if (InCallbacks.OnInitialized)
	{
		InCallbacks.OnInitialized(FilteredFrameIndices.Num());
	}

	using FDetectedFrame = FMetaHumanCalibrationPatternDetector::FDetectedFrame;
	using FDetectedFrames = FMetaHumanCalibrationPatternDetector::FDetectedFrames;
	using FFramePaths = FMetaHumanCalibrationPatternDetector::FFramePaths;

	using namespace UE::CaptureManager;

	// FilteredFrameIndices is accessed from multiple threads so we are protecting it using TMonitor
	TMonitor<TArray<int32>> ScopedFrameIndicesMonitor(MoveTemp(FilteredFrameIndices));

	auto FailureFrameProviderLambda =
		[&CameraPaths, FilteredFramePaths, &ScopedFrameIndicesMonitor](const FFramePaths& InFailedPaths, int32 InTry) -> TOptional<FFramePaths>
		{
			int32 FirstCameraPathIndex = CameraPaths.Key.IndexOfByKey(InFailedPaths.Key);
			int32 SecondCameraPathIndex = CameraPaths.Value.IndexOfByKey(InFailedPaths.Value);

			check(FirstCameraPathIndex == SecondCameraPathIndex);

			int32 Index = FirstCameraPathIndex;

			if (Index == INDEX_NONE)
			{
				return {};
			}

			const int32 PathIndex = Index + InTry;

			FString NewFirstCameraPath;
			FString NewSecondCameraPath;

			if (CameraPaths.Key.IsValidIndex(PathIndex) && CameraPaths.Value.IsValidIndex(PathIndex))
			{
				NewFirstCameraPath = CameraPaths.Key[PathIndex];
				NewSecondCameraPath = CameraPaths.Value[PathIndex];
			}

			if (NewFirstCameraPath.IsEmpty() || NewSecondCameraPath.IsEmpty())
			{
				return {};
			}

			if (FilteredFramePaths.Key.Contains(NewFirstCameraPath) ||
				FilteredFramePaths.Value.Contains(NewSecondCameraPath))
			{
				return {};
			}

			{
				TMonitor<TArray<int32>>::FHelper ScopeSelectedLock = ScopedFrameIndicesMonitor.Lock();

				int32 IndexToFind = FirstCameraPathIndex + InTry - 1;

				int32 IndexOfChanged = ScopeSelectedLock->Find(IndexToFind);
				ScopeSelectedLock->operator[](IndexOfChanged) = PathIndex;
			}

			FFramePaths NewFrame = { MoveTemp(NewFirstCameraPath), MoveTemp(NewSecondCameraPath) };
			return NewFrame;
		};

	std::atomic_int Progress = 0;
	auto ProgressReporter = [&Progress](double)
		{
			++Progress;
		};

	UE::CaptureManager::FStopRequester StopRequest;
	static constexpr int32 NumberOfThreads = 8;
	PatternDetector->SetMaximumNumberOfThreads(NumberOfThreads);
	PatternDetector->SetOnProgressReporter(FMetaHumanCalibrationPatternDetector::FProgressReporter::CreateLambda(MoveTemp(ProgressReporter)));
	PatternDetector->SetStopToken(StopRequest.CreateToken());

	TPromise<FDetectedFrames> Promise;
	TFuture<FDetectedFrames> Future = Promise.GetFuture();
	auto Task = [this,
		InOptions,
		CameraNames = CameraPair,
		FilteredFramePaths = MoveTemp(FilteredFramePaths),
		FailureFrameProviderLambda = MoveTemp(FailureFrameProviderLambda),
		PatternDetector = MoveTemp(PatternDetector),
		&Promise]() mutable
		{
			FDetectedFrames DetectedFramesFromPattern =
				PatternDetector->DetectPatterns(CameraNames,
												FilteredFramePaths,
												{
													.MaximumEdgeBlurRatio = InOptions->GetMaximumEdgeBlurRatio(),
													.LegacyAbsolutePixelThreshold = InOptions->GetLegacySharpnessThresholdPixels()
												},
												FMetaHumanCalibrationPatternDetector::FOnFailureFrameProvider::CreateLambda(MoveTemp(FailureFrameProviderLambda)));

			Promise.SetValue(MoveTemp(DetectedFramesFromPattern));
		};

	using namespace UE::Tasks;
	Launch(UE_SOURCE_LOCATION, MoveTemp(Task), ETaskPriority::BackgroundNormal);

	// Polled on the calling thread, which is where the callbacks are promised to run.
	while (!Future.WaitFor(FTimespan::FromMilliseconds(50)))
	{
		if (InCallbacks.ShouldCancel && InCallbacks.ShouldCancel())
		{
			StopRequest.RequestStop();
			break;
		}

		if (InCallbacks.OnProgress)
		{
			InCallbacks.OnProgress(Progress.load());
		}
	}

	FDetectedFrames DetectedFramesFromPattern = Future.Get();

	if (InCallbacks.OnProgress)
	{
		InCallbacks.OnProgress(Progress.load());
	}

	if (StopRequest.IsStopRequested())
	{
		return MakeFrameSelectionError(ECode::Canceled, TEXT("Automatic frame selection was canceled."));
	}

	// Grabbing the frame indices back from protected array
	FilteredFrameIndices = ScopedFrameIndicesMonitor.Claim();

	TMap<int32, FDetectedFrame> DetectedFrames;
	for (const auto& [Index, DetectedFrame] : DetectedFramesFromPattern)
	{
		DetectedFrames.Add(FilteredFrameIndices[Index], DetectedFrame);
	}

	TPair<FBox2D, FBox2D> AreaOfInterestPair;
	AreaOfInterestPair.Key = FBox2D(FVector2D::ZeroVector, FVector2D(DimensionsPair.Key));
	AreaOfInterestPair.Value = FBox2D(FVector2D::ZeroVector, FVector2D(DimensionsPair.Value));

	if (InOptions->AreaOfInterestsForCameras.Num() >= 2)
	{
		AreaOfInterestPair.Key = InOptions->AreaOfInterestsForCameras[0].GetBox2D();
		AreaOfInterestPair.Value = InOptions->AreaOfInterestsForCameras[1].GetBox2D();
	}

	FMetaHumanCalibrationAutoFrameSelection FrameSelector(MoveTemp(CameraPair), MoveTemp(DimensionsPair), MoveTemp(AreaOfInterestPair));

	return MakeValue(FrameSelector.RunSelection(PatternInfo, DetectedFrames));
}

UMetaHumanProposeFramesAsyncResult* UMetaHumanCalibrationAutoFrameSelector::ProposeCalibrationFrames(
	UFootageCaptureData* CaptureData,
	FMetaHumanCalibrationBoardConfig BoardConfig,
	FMetaHumanCalibrationFrameSelectionParams Params)
{
	using namespace UE::AsyncFunctionResult;
	using namespace UE::MetaHuman::CalibrationGeneration;

	check(IsInGameThread());

	if (TOptional<FString> ArgumentError = ValidateCommonArguments(BoardConfig, Params))
	{
		return MakeErrorResult<UMetaHumanProposeFramesAsyncResult>(ArgumentError.GetValue());
	}

	TValueOrError<FCaptureInfo, FString> CaptureInfo = ValidateCapture(CaptureData);
	if (CaptureInfo.HasError())
	{
		return MakeErrorResult<UMetaHumanProposeFramesAsyncResult>(CaptureInfo.GetError());
	}

	// ValidateCapture rejects a null capture.
	check(CaptureData);

	UMetaHumanProposeFramesAsyncResult* Result = NewObject<UMetaHumanProposeFramesAsyncResult>();

	// UObjects are created on the game thread and kept alive by the worker until it finishes.
	TStrongObjectPtr<UFootageCaptureData> CaptureRef(CaptureData);
	TStrongObjectPtr<UMetaHumanCalibrationGeneratorConfig> ConfigRef(BuildGeneratorConfig(BoardConfig));
	TStrongObjectPtr<UMetaHumanCalibrationGeneratorOptions> OptionsRef(BuildGeneratorOptions(CaptureData, Params, CaptureInfo.GetValue()));
	TStrongObjectPtr<UMetaHumanCalibrationAutoFrameSelector> SelectorRef(NewObject<UMetaHumanCalibrationAutoFrameSelector>());

	const FText CaptureName = FText::FromString(CaptureData->GetName());
	const FText ToastTitle = FText::Format(LOCTEXT("ProposeToastTitleFmt", "Selecting calibration frames for {0}"), CaptureName);

	Result->Start();
	TSharedPtr<FCaptureProgressNotifier> Toast = Result->OpenProgressToast(ToastTitle, MakeProgressToastFormat());

	Async(EAsyncExecution::ThreadPool,
		[Result, Toast, CaptureName, ToastTitle, CaptureRef, ConfigRef, OptionsRef, SelectorRef]()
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

			const FMetaHumanCalibrationCallbacks Callbacks = MakeProgressCallbacks(Result, Toast);

			TValueOrError<TArray<int32>, FMetaHumanCalibrationGeneratorError> Selection =
				SelectorRef->Run(CaptureRef.Get(), ConfigRef.Get(), OptionsRef.Get(), Callbacks);

			if (Selection.HasError())
			{
				Fail(Selection.GetError().Code == EMetaHumanCalibrationGeneratorErrorCode::Canceled
					? FormatError(ErrorLabel::Canceled, TEXT("Frame selection was canceled before it finished. Do not retry unless asked."))
					: ClassifyGeneratorError(Selection.GetError()));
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

			FinishProgressToast(Toast, FString(), FText::Format(LOCTEXT("ProposeToastSucceededFmt", "Found {0} candidate calibration frames for {1}"),
				FText::AsNumber(SelectedFrames.Num()), CaptureName), FText::GetEmpty());

			FMetaHumanProposeFramesResult Payload;
			Payload.FrameCount = SelectedFrames.Num();
			Payload.FrameIndices = MoveTemp(SelectedFrames);
			Result->SetValue(MoveTemp(Payload));
		});

	return Result;
}

#undef LOCTEXT_NAMESPACE
