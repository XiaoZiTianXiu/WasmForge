// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanDepthGenerator.h"

#include "MetaHumanDepthGenerationUtils.h"
#include "MetaHumanDepthGeneratorAsyncResult.h"

#include "AsyncFunctionResult/AsyncFunctionResultUtils.h"
#include "Async/Async.h"
#include "ImgMediaSource.h"
#include "Misc/ScopeExit.h"
#include "CaptureData.h"
#include "Features/IModularFeatures.h"
#include "MetaHumanFaceTrackerInterface.h"
#include "MetaHumanDepthGenerationService.h"
#include "Widgets/MetaHumanGenerateDepthWindowOptions.h"
#include "Widgets/SMetaHumanGenerateDepthWindow.h"
#include "Misc/MessageDialog.h"
#include "Misc/ScopedSlowTask.h"
#include "Templates/ValueOrError.h"
#include "UObject/StrongObjectPtr.h"
#include "Internationalization/Text.h"
#include "Misc/FeedbackContext.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MetaHumanDepthGenerator)

#define LOCTEXT_NAMESPACE "MetaHumanDepthGenerator"

DEFINE_LOG_CATEGORY_STATIC(LogMetaHumanDepthGeneration, Log, All);

namespace UE::MetaHuman::Private
{

static void ShowErrorMessageDialog(const FString& InMessage)
{
	FTextBuilder TextBuilder;
	TextBuilder.AppendLineFormat(
		LOCTEXT("FailedDepthGeneration", "Depth generation process has failed to complete.\n\nReason: {0}"), FText::FromString(InMessage));

	FMessageDialog::Open(EAppMsgCategory::Error, EAppMsgType::Ok, TextBuilder.ToText());
	UE_LOGF(LogMetaHumanDepthGeneration, Error, "%ls", *InMessage);
}

static void ShowSuccessMessageDialog()
{
	FTextBuilder TextBuilder;
	TextBuilder.AppendLine(LOCTEXT("SuccessfullDepthGeneration", "Depth process has completed successfully."));
	FMessageDialog::Open(EAppMsgCategory::Success, EAppMsgType::Ok, TextBuilder.ToText());
}

} // namespace UE::MetaHuman::Private

bool UMetaHumanDepthGenerator::Process(UFootageCaptureData* InFootageCaptureData)
{
	using namespace UE::MetaHuman::DepthGeneration;
	using namespace UE::MetaHuman::Private;

	TValueOrError<void, FDepthGenerationError> Validation = ValidateFootage(InFootageCaptureData);
	if (Validation.HasError())
	{
		ShowErrorMessageDialog(Validation.GetError().Message);
		return false;
	}

	TSharedRef<SMetaHumanGenerateDepthWindow> GenerateDepthWindow =
		SNew(SMetaHumanGenerateDepthWindow)
		.CaptureData(InFootageCaptureData);

	TOptional<TStrongObjectPtr<UMetaHumanGenerateDepthWindowOptions>> OptionsOpt = GenerateDepthWindow->ShowModal();
	if (!OptionsOpt.IsSet())
	{
		return false;
	}

	TStrongObjectPtr<UMetaHumanGenerateDepthWindowOptions> Options = MoveTemp(OptionsOpt.GetValue());
	return Process(InFootageCaptureData, Options.Get());
}

bool UMetaHumanDepthGenerator::Process(UFootageCaptureData* InFootageCaptureData, UMetaHumanGenerateDepthWindowOptions* InOptions)
{
	using namespace UE::MetaHuman::DepthGeneration;
	using namespace UE::MetaHuman::Private;

	check(IsInGameThread());

	FDepthGenerationParameters Parameters;
	Parameters.ReferenceCameraCalibration = InOptions ? InOptions->ReferenceCameraCalibration.Get() : nullptr;
	Parameters.PackagePath = InOptions ? InOptions->PackagePath.Path : FString();
	Parameters.DepthAssetName = InOptions ? InOptions->AssetName : FString();
	Parameters.ImageSequenceRootPath = InOptions ? InOptions->ImageSequenceRootPath.Path : FString();
	if (InOptions)
	{
		Parameters.MinDistance = InOptions->MinDistance;
		Parameters.MaxDistance = InOptions->MaxDistance;
		Parameters.DepthPrecision = InOptions->DepthPrecision;
		Parameters.DepthResolution = InOptions->DepthResolution;
		Parameters.bExcludeDepthFilesFromImport = InOptions->bShouldExcludeDepthFilesFromImport;
		Parameters.bCompressDepthFiles = InOptions->bShouldCompressDepthFiles;
		Parameters.bAutoSaveAssets = InOptions->bAutoSaveAssets;
	}

	// Created when the pipeline publishes its workload, so the dialog is sized correctly from the first
	// frame instead of being rebuilt mid-run.
	TUniquePtr<FScopedSlowTask> ProgressTask;

	FDepthGenerationCallbacks Callbacks;
	Callbacks.OnInitialized = [&ProgressTask](const FDepthGenerationInitInfo& InInitInfo)
	{
		ProgressTask = MakeUnique<FScopedSlowTask>(InInitInfo.TotalFrameCount, LOCTEXT("Generating_Depth", "Generating Depth..."));
		ProgressTask->MakeDialog(true);
	};

	Callbacks.OnProgress = [&ProgressTask](int32 InCompletedFrameCount)
	{
		if (ProgressTask)
		{
			ProgressTask->EnterProgressFrame(1.0f);
		}
	};

	Callbacks.ShouldCancel = [&ProgressTask]()
	{
		return ProgressTask && ProgressTask->ShouldCancel();
	};

	TValueOrError<FDepthGenerationResult, FDepthGenerationError> Result = GenerateDepth(InFootageCaptureData, Parameters, Callbacks);
	if (Result.HasError())
	{
		ShowErrorMessageDialog(Result.GetError().Message);
		return false;
	}

	ShowSuccessMessageDialog();
	return true;
}

UMetaHumanGenerateDepthAsyncResult* UMetaHumanDepthGenerator::GenerateFootageDepth(
	UFootageCaptureData* CaptureData,
	UCameraCalibration* CameraCalibration,
	bool bReplaceExistingDepth,
	FMetaHumanDepthGenerationOptions Options)
{
	using namespace UE::AsyncFunctionResult;
	using namespace UE::MetaHuman::DepthGeneration;

	check(IsInGameThread());

	// Cheap checks first; a rejection settles the result before it is returned, without a toast.
	TOptional<FString> ArgumentError = ValidateDistanceRange(Options);
	if (!ArgumentError)
	{
		ArgumentError = ValidateOutputPaths(Options);
	}
	if (!ArgumentError)
	{
		ArgumentError = ValidateCapture(CaptureData);
	}

	if (ArgumentError)
	{
		return MakeErrorResult<UMetaHumanGenerateDepthAsyncResult>(ArgumentError.GetValue());
	}

	// ValidateCapture rejects a null capture.
	check(CaptureData);

	TValueOrError<UCameraCalibration*, FString> Calibration = ResolveCalibration(CaptureData, CameraCalibration);
	if (Calibration.HasError())
	{
		return MakeErrorResult<UMetaHumanGenerateDepthAsyncResult>(Calibration.GetError());
	}

	if (TOptional<FString> ReplaceError = ValidateReplaceExistingDepth(CaptureData, bReplaceExistingDepth))
	{
		return MakeErrorResult<UMetaHumanGenerateDepthAsyncResult>(ReplaceError.GetValue());
	}

	TValueOrError<FDepthGenerationParameters, FString> ParametersOrError = DeriveParameters(CaptureData, Calibration.GetValue(), Options);
	if (ParametersOrError.HasError())
	{
		return MakeErrorResult<UMetaHumanGenerateDepthAsyncResult>(ParametersOrError.GetError());
	}

	if (TOptional<FString> FolderError = ValidateAssetFolder(ParametersOrError.GetValue().PackagePath))
	{
		return MakeErrorResult<UMetaHumanGenerateDepthAsyncResult>(FolderError.GetValue());
	}

	const FSoftObjectPath CapturePath(CaptureData);
	if (!TryBeginGeneration(CapturePath))
	{
		return MakeErrorResult<UMetaHumanGenerateDepthAsyncResult>(MakeGenerationInProgressError(CaptureData->GetName()));
	}

	if (TOptional<FString> ServiceError = ValidateAgainstService(CaptureData, ParametersOrError.GetValue()))
	{
		EndGeneration(CapturePath);
		return MakeErrorResult<UMetaHumanGenerateDepthAsyncResult>(ServiceError.GetValue());
	}

	UMetaHumanGenerateDepthAsyncResult* Result = NewObject<UMetaHumanGenerateDepthAsyncResult>();

	// Read on the game thread: the capture's references change once generation succeeds.
	const FSoftObjectPath PreviousCalibrationPath = CaptureData->CameraCalibrations.IsEmpty() || !IsValid(CaptureData->CameraCalibrations[0])
		? FSoftObjectPath()
		: FSoftObjectPath(CaptureData->CameraCalibrations[0]);
	const FSoftObjectPath SourceCalibrationPath(Calibration.GetValue());
	const FText CaptureName = FText::FromString(CaptureData->GetName());

	Result->Start();
	TSharedPtr<FCaptureProgressNotifier> Toast = Result->OpenProgressToast(
		FText::Format(LOCTEXT("GenerateDepthToastTitleFmt", "Generating depth for {0}"), CaptureName), MakeProgressToastFormat());

	// The worker holds the capture and calibration alive until it finishes.
	Async(EAsyncExecution::ThreadPool,
		[Result, Toast, Progress = Result->GetProgressState(), CaptureRef = TStrongObjectPtr<UFootageCaptureData>(CaptureData),
		 CalibrationRef = TStrongObjectPtr<UCameraCalibration>(Calibration.GetValue()), Parameters = ParametersOrError.StealValue(),
		 CapturePath, CaptureName, PreviousCalibrationPath, SourceCalibrationPath, bSaveAssets = Options.bSaveAssets]()
		{
			ON_SCOPE_EXIT
			{
				EndGeneration(CapturePath);
				Result->Finish();
			};

			// GenerateDepth is synchronous and calls back on this thread.
			std::atomic<int32> TotalFrames = 0;

			FDepthGenerationCallbacks Callbacks;
			Callbacks.OnInitialized = [&Toast, &Progress, &TotalFrames](const FDepthGenerationInitInfo& InInitInfo)
			{
				TotalFrames = InInitInfo.TotalFrameCount;
				Progress->Set(0.0f);
				if (Toast)
				{
					Toast->SetTotal(static_cast<float>(InInitInfo.TotalFrameCount));
				}
			};
			Callbacks.OnProgress = [&Toast, &Progress, &TotalFrames](int32 InCompletedFrameCount)
			{
				// Held below 1 until the assets are created; GetProgress() reaches 1 only on success.
				if (const int32 Total = TotalFrames.load(); Total > 0)
				{
					Progress->Raise(FMath::Min(static_cast<float>(InCompletedFrameCount) / static_cast<float>(Total), 0.99f));
				}
				if (Toast)
				{
					Toast->UpdateProgress(static_cast<float>(InCompletedFrameCount));
				}
			};
			Callbacks.ShouldCancel = [Result]()
			{
				return Result->ShouldCancel();
			};

			TValueOrError<FDepthGenerationResult, FDepthGenerationError> Generated = GenerateDepth(CaptureRef.Get(), Parameters, Callbacks);

			if (Generated.HasError())
			{
				const FDepthGenerationError& Error = Generated.GetError();
				if (Toast)
				{
					// The toast shows the service's plain message; the label is for the script or AI caller.
					Toast->FinishFailure(Error.Code == EDepthGenerationErrorCode::Canceled
						? FText::Format(LOCTEXT("GenerateDepthToastCanceledFmt", "Depth generation for {0}: canceled"), CaptureName)
						: FText::Format(LOCTEXT("GenerateDepthToastFailedFmt", "Depth generation failed for {0}: {1}"), CaptureName, FText::FromString(Error.Message)));
				}

				Result->SetError(ClassifyError(Error));
				return;
			}

			const FDepthGenerationResult& Created = Generated.GetValue();
			const FSoftObjectPath DepthImageSequencePath = IsValid(Created.DepthImageSequence) ? FSoftObjectPath(Created.DepthImageSequence) : FSoftObjectPath();
			const FSoftObjectPath DepthCalibrationPath = IsValid(Created.CameraCalibration) ? FSoftObjectPath(Created.CameraCalibration) : FSoftObjectPath();

			// Saving is not part of success: the assets exist on the capture either way, and an error here would only
			// prompt a retry that creates a second set.
			bool bSaved = false;
			if (bSaveAssets)
			{
				bSaved = SaveCreatedAssets(DepthImageSequencePath, DepthCalibrationPath, CapturePath);
				if (!bSaved)
				{
					UE_LOGF(LogMetaHumanDepthGeneration, Warning, "Generated depth for %ls but could not save the created assets or the capture; save them from the editor.",
						*CapturePath.ToString());
				}
			}

			FMetaHumanDepthGenerationResult Payload;
			Payload.DepthImageSequenceAssetPath = DepthImageSequencePath;
			Payload.DepthCameraCalibrationAssetPath = DepthCalibrationPath;
			Payload.PreviousCameraCalibrationAssetPath = PreviousCalibrationPath;
			Payload.SourceCameraCalibrationAssetPath = SourceCalibrationPath;
			Payload.DepthFrameDirectory = Created.DepthDirectory;
			Payload.DepthFrameCount = Created.GeneratedFrameCount;
			Payload.bAssetsSaved = bSaved;

			Progress->Set(1.0f);

			if (Toast)
			{
				// The last progress tick may have been throttled away; report the final count so the toast is exact.
				Toast->UpdateProgress(static_cast<float>(Created.GeneratedFrameCount));

				const FText SuccessMessage = FText::Format(LOCTEXT("GenerateDepthToastSucceededFmt", "Generated depth for {0}"), CaptureName);
				Toast->FinishSuccess(bSaveAssets && !bSaved
					? FText::Format(LOCTEXT("GenerateDepthToastNotSavedFmt", "{0}. Not saved; see the Output Log."), SuccessMessage)
					: SuccessMessage);
			}

			Result->SetValue(MoveTemp(Payload));
		});

	return Result;
}

#undef LOCTEXT_NAMESPACE
