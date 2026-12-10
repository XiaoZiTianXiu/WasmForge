// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UMetaHumanRobustFeatureMatcher.h"
#include "Utils/MetaHumanCalibrationDiagnosticsUtils.h"
#include "Utils/MetaHumanCalibrationErrorCalculator.h"

#include "Algo/Unique.h"
#include "Async/Async.h"
#include "AsyncFunctionResult/AsyncFunctionResultUtils.h"
#include "CameraCalibration.h"
#include "Misc/ScopeExit.h"
#include "UObject/StrongObjectPtr.h"

#include "Algo/AnyOf.h"

#include "ImageSequenceUtils.h"
#include "ImgMediaSource.h"

#include "IImageWrapperModule.h"
#include "Modules/ModuleManager.h"

#include "Misc/FileHelper.h"

#include "CaptureMetadata.h"
#include "Utils/MetaHumanCalibrationUtils.h"
#include "Utils/MetaHumanCalibrationFrameResolver.h"
#include "UObject/Package.h"

#include "TakeDirectoryUtils.h"

DEFINE_LOG_CATEGORY_STATIC(LogMetaHumanRobustFeatureMatcher, Log, All);

#define LOCTEXT_NAMESPACE "MetaHumanRobustFeatureMatcher"

namespace Private
{

static TOptional<FCameraCalibration> GetCalibrationForView(const TArray<FCameraCalibration>& InCameraCalibrations,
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

}

bool FDetectedFeatures::IsValid() const
{
	if (FrameIndex == INDEX_NONE || Points3d.IsEmpty() || CameraPoints.IsEmpty() || Points3dReprojected.IsEmpty())
	{
		return false;
	}

	return true;
}

UMetaHumanRobustFeatureMatcher::UMetaHumanRobustFeatureMatcher()
	: FeatureMatcher(MakeShared<UE::Wrappers::FMetaHumanRobustFeatureMatcher>())
{
}

bool UMetaHumanRobustFeatureMatcher::Init(UFootageCaptureData* InCaptureData, UMetaHumanCalibrationDiagnosticsOptions* InOptions)
{
	// Start from nothing and fill the members only once every check has passed, so any failed Init leaves the matcher
	// uninitialized rather than on the previous capture or half set up.
	StereoPairImagePaths.Reset();
	StereoPairImageSizes.Reset();
	AreasOfInterest.Reset();
	FeatureMatcher = MakeShared<UE::Wrappers::FMetaHumanRobustFeatureMatcher>();

	if (!InOptions->CameraCalibration)
	{
		UE_LOGF(LogMetaHumanRobustFeatureMatcher, Error, "Missing Camera Calibration asset");
		return false;
	}

	if (InCaptureData->ImageSequences.Num() < 2)
	{
		UE_LOGF(LogMetaHumanRobustFeatureMatcher, Error, "Feature matching process expects two cameras but found %d", InCaptureData->ImageSequences.Num());
		return false;
	}

	if (!(IsValid(InCaptureData->ImageSequences[0]) && IsValid(InCaptureData->ImageSequences[1])))
	{
		UE_LOGF(LogMetaHumanRobustFeatureMatcher, Error, "Image sequences are invalid");
		return false;
	}

	TOptional<TArray<TOptional<FBox2D>>> AreasOfInterestOpt = UE::MetaHuman::CalibrationDiagnostics::GetAreasOfInterest(InOptions->AreaOfInterestsForCameras);
	if (!AreasOfInterestOpt.IsSet())
	{
		return false;
	}

	TArray<FCameraCalibration> Calibrations;
	TArray<TPair<FString, FString>> StereoReconstructionPairs;
	InOptions->CameraCalibration->ConvertToTrackerNodeCameraModels(Calibrations, StereoReconstructionPairs);

	TOptional<FMetaHumanCalibrationFrameResolver> ResolverOpt = FMetaHumanCalibrationFrameResolver::CreateFromCaptureData(InCaptureData);
	check(ResolverOpt.IsSet());

	FMetaHumanCalibrationFrameResolver Resolver = MoveTemp(ResolverOpt.GetValue());
	if (!Resolver.HasFrames())
	{
		UE_LOGF(LogMetaHumanRobustFeatureMatcher, Error, "No matching frames found.");
		return false;
	}
	
	static constexpr int32 ExpectedNumberOfCameras = 2;

	// Images and sizes are keyed by camera ID, and the native matcher needs one image per camera.
	const FString FirstCameraId = UE::MetaHuman::Image::GetCameraId(InCaptureData->ImageSequences[0]);
	if (FirstCameraId == UE::MetaHuman::Image::GetCameraId(InCaptureData->ImageSequences[1]))
	{
		UE_LOGF(LogMetaHumanRobustFeatureMatcher, Error, "Both image sequences have the camera ID '%ls'; each camera needs its own.", *FirstCameraId);
		return false;
	}

	TMap<FString, TArray<FString>> ImagePaths;
	TMap<FString, FIntVector2> ImageSizes;
	TArray<FCameraCalibration> MatchedCalibrations;
	MatchedCalibrations.Reserve(ExpectedNumberOfCameras);

	for (int32 Index = 0; Index < ExpectedNumberOfCameras; ++Index)
	{
		UImgMediaSource* View = InCaptureData->ImageSequences[Index];

		FString CameraId = UE::MetaHuman::Image::GetCameraId(View);

		TArray<FString>& ImagePath = ImagePaths.Add(CameraId);
		Resolver.GetFramePathsForCameraIndex(Index, ImagePath);

		TOptional<FCameraCalibration> CameraCalibrationOpt = Private::GetCalibrationForView(Calibrations, View, Index);

		if (CameraCalibrationOpt.IsSet())
		{
			FCameraCalibration CameraCalibration = MoveTemp(CameraCalibrationOpt.GetValue());
			ImageSizes.Add(CameraId, FIntVector2(CameraCalibration.ImageSize.X, CameraCalibration.ImageSize.Y));

			MatchedCalibrations.Add(MoveTemp(CameraCalibration));
		}
		else
		{
			UE_LOGF(LogMetaHumanRobustFeatureMatcher, Error, "Could not determine calibration for the camera %ls.", *View->GetName());
			return false;
		}
	}

	if (MatchedCalibrations.Num() < ExpectedNumberOfCameras)
	{
		UE_LOGF(LogMetaHumanRobustFeatureMatcher, Error, "Feature matching process expects 2 cameras with calibration but found %d", MatchedCalibrations.Num());
		return false;
	}

	TSharedPtr<UE::Wrappers::FMetaHumanRobustFeatureMatcher> NewFeatureMatcher = MakeShared<UE::Wrappers::FMetaHumanRobustFeatureMatcher>();
	bool bSuccess = NewFeatureMatcher->Init(MatchedCalibrations, InOptions->FeatureMatchErrorThreshold, InOptions->RatioThreshold);
	if (!bSuccess)
	{
		UE_LOGF(LogMetaHumanRobustFeatureMatcher, Error, "Failed to initialize the feature matching process.");
		return false;
	};

	for (const FCameraCalibration& CameraCalibration : MatchedCalibrations)
	{
		NewFeatureMatcher->AddCamera(CameraCalibration.CameraId, CameraCalibration.ImageSize.X, CameraCalibration.ImageSize.Y);
	}

	StereoPairImagePaths = MoveTemp(ImagePaths);
	StereoPairImageSizes = MoveTemp(ImageSizes);
	FeatureMatcher = MoveTemp(NewFeatureMatcher);
	AreasOfInterest = MoveTemp(AreasOfInterestOpt.GetValue());

	return true;
}

bool UMetaHumanRobustFeatureMatcher::DetectFeatures(int64 InFrame)
{
	return DetectFeaturesWithResult(InFrame) == EDetectResult::Detected;
}

UMetaHumanRobustFeatureMatcher::EDetectResult UMetaHumanRobustFeatureMatcher::DetectFeaturesWithResult(int64 InFrame, FString* OutUnreadableImagePath)
{
	if (StereoPairImagePaths.IsEmpty())
	{
		UE_LOGF(LogMetaHumanRobustFeatureMatcher, Error, "Feature matcher isn't initialized");
		return EDetectResult::NotInitialized;
	}

	TArray<TArray64<uint8>> ArrayImageData;
	for (const TPair<FString, TArray<FString>>& CameraFrames : StereoPairImagePaths)
	{
		const TArray<FString>& CameraFramePaths = CameraFrames.Value;
		if (!CameraFrames.Value.IsValidIndex(InFrame))
		{
			UE_LOGF(LogMetaHumanRobustFeatureMatcher, Error, "Camera %ls doesn't contain the frame %lld.", *CameraFrames.Key, InFrame);
			return EDetectResult::FrameOutOfRange;
		}

		TArray64<uint8> CameraImage = UE::MetaHuman::Image::GetGrayscaleImageData(CameraFramePaths[InFrame]);

		if (CameraImage.IsEmpty())
		{
			UE_LOGF(LogMetaHumanRobustFeatureMatcher, Error, "Image %lld for camera %ls couldn't be read: %ls", InFrame, *CameraFrames.Key, *CameraFramePaths[InFrame]);
			if (OutUnreadableImagePath)
			{
				*OutUnreadableImagePath = CameraFramePaths[InFrame];
			}
			return EDetectResult::ImageUnreadable;
		}

		ArrayImageData.Add(CameraImage);
	}
	
	TArray<const unsigned char*> ImageData;
	for (const TArray64<uint8>& ArrayImage : ArrayImageData)
	{
		ImageData.Add(ArrayImage.GetData());
	}

	return FeatureMatcher->DetectFeatures(InFrame, ImageData) ? EDetectResult::Detected : EDetectResult::MatcherFailed;
}

FDetectedFeatures UMetaHumanRobustFeatureMatcher::GetFeatures(int64 InFrame)
{
	TArray<FVector> OutPoints3d;
	TArray<TArray<FVector2D>> OutCameraPoints;
	TArray<TArray<FVector2D>> OutPoints3dReprojected;

	FDetectedFeatures DetectedFeatures;
	bool bSuccess = FeatureMatcher->GetFeatures(InFrame, OutPoints3d, OutCameraPoints, OutPoints3dReprojected);
	if (!bSuccess)
	{
		return DetectedFeatures;
	}

	DetectedFeatures.FrameIndex = InFrame;
	DetectedFeatures.Points3d = MoveTemp(OutPoints3d);

	Algo::Transform(OutCameraPoints, DetectedFeatures.CameraPoints, [](const TArray<FVector2D>& InElem)
					{
						FCameraPoints CameraPoints;
						CameraPoints.Points = InElem;
						return CameraPoints;
					});

	Algo::Transform(OutPoints3dReprojected, DetectedFeatures.Points3dReprojected, [](const TArray<FVector2D>& InElem)
					{
						FCameraPoints CameraPoints;
						CameraPoints.Points = InElem;
						return CameraPoints;
					});

	if (Algo::AnyOf(AreasOfInterest, [](const TOptional<FBox2D>& InArea) { return InArea.IsSet(); }))
	{
		UE::MetaHuman::CalibrationDiagnostics::KeepPointsInAreasOfInterest(AreasOfInterest, DetectedFeatures);
	}

	return DetectedFeatures;
}

TArray<FString> UMetaHumanRobustFeatureMatcher::GetImagePaths(const FString& InCameraName)
{
	if (TArray<FString>* Found = StereoPairImagePaths.Find(InCameraName))
	{
		return *Found;
	}

	return TArray<FString>();
}

TArray<FString> UMetaHumanRobustFeatureMatcher::GetCameraNames() const
{
	TArray<FString> CameraNames;
	StereoPairImagePaths.GenerateKeyArray(CameraNames);

	return CameraNames;
}

TArray<FIntVector2> UMetaHumanRobustFeatureMatcher::GetImageSizes() const
{
	TArray<FIntVector2> ImageSizes;

	TArray<FString> CameraNames = GetCameraNames();
	for (const FString& CameraName : CameraNames)
	{
		const FIntVector2* Found = StereoPairImageSizes.Find(CameraName);
		if (ensure(Found))
		{
			ImageSizes.Add(*Found);
		}
	}

	return ImageSizes;
}

UMetaHumanDiagnoseCalibrationAsyncResult* UMetaHumanRobustFeatureMatcher::DiagnoseCalibration(
	UFootageCaptureData* CaptureData,
	UCameraCalibration* CameraCalibration,
	TArray<int32> FrameIndices,
	FMetaHumanCalibrationDiagnosticsParams Params)
{
	using namespace UE::AsyncFunctionResult;
	using namespace UE::MetaHuman::CalibrationDiagnostics;
	using UE::CaptureManager::FormatAsyncError;

	check(IsInGameThread());

	auto Reject = [](const TCHAR* InLabel, const FString& InMessage)
	{
		return MakeErrorResult<UMetaHumanDiagnoseCalibrationAsyncResult>(FormatAsyncError(InLabel, InMessage));
	};

	if (!IsValid(CaptureData))
	{
		return Reject(ErrorLabel::InvalidCaptureData, TEXT("The capture data asset is null or unloadable. Pass a valid stereo UFootageCaptureData asset."));
	}

	if (CaptureData->ImageSequences.Num() < 2)
	{
		return Reject(ErrorLabel::InvalidCaptureData, FString::Printf(
			TEXT("Calibration diagnostics needs a stereo capture with two camera image sequences, but the capture has %d. Provide a two-camera stereo capture."),
			CaptureData->ImageSequences.Num()));
	}

	for (int32 Index = 0; Index < 2; ++Index)
	{
		if (!IsValid(CaptureData->ImageSequences[Index]))
		{
			return Reject(ErrorLabel::InvalidCaptureData, FString::Printf(
				TEXT("Image sequence %d of capture '%s' is null or unloadable. Re-ingest or repair the capture."), Index, *CaptureData->GetName()));
		}
	}

	const FString CameraIdA = UE::MetaHuman::Image::GetCameraId(CaptureData->ImageSequences[0]);
	if (CameraIdA == UE::MetaHuman::Image::GetCameraId(CaptureData->ImageSequences[1]))
	{
		return Reject(ErrorLabel::InvalidCaptureData, FString::Printf(
			TEXT("Both image sequences of capture '%s' have the camera ID '%s', so the two cameras can't be told apart. Re-ingest or repair the capture."),
			*CaptureData->GetName(), *CameraIdA));
	}

	if (!IsValid(CameraCalibration))
	{
		return Reject(ErrorLabel::InvalidCalibration, TEXT("The camera calibration asset is null or unloadable. Pass the UCameraCalibration to diagnose, for example one of the capture's CameraCalibrations."));
	}

	if (!FMath::IsFinite(Params.FeatureMatchErrorThreshold) || Params.FeatureMatchErrorThreshold <= 0.0)
	{
		return Reject(ErrorLabel::InvalidOptions, TEXT("FeatureMatchErrorThreshold must be a number of pixels greater than 0. Pass the default of 5.0 or another positive value."));
	}

	const TArray<FMetaHumanAreaOfInterest> AreasOfInterest = { Params.AreaOfInterestCameraA, Params.AreaOfInterestCameraB };
	TOptional<TArray<TOptional<FBox2D>>> Areas = GetAreasOfInterest(AreasOfInterest);
	if (!Areas.IsSet())
	{
		return Reject(ErrorLabel::InvalidOptions, TEXT("AreaOfInterestCameraA/B must have finite coordinates and BottomRight to the right of and below TopLeft, or zero size for the full frame."));
	}

	if (FrameIndices.IsEmpty())
	{
		return Reject(ErrorLabel::InvalidOptions, TEXT("FrameIndices is empty. Pass at least one frame index shared by both cameras."));
	}

	// Set: the capture checks above are the only ones CreateFromCaptureData makes.
	TOptional<FMetaHumanCalibrationFrameResolver> Resolver = FMetaHumanCalibrationFrameResolver::CreateFromCaptureData(CaptureData);
	check(Resolver.IsSet());

	if (!Resolver->HasFrames())
	{
		return Reject(ErrorLabel::NoMatchingFrames, TEXT("The two camera streams share no frames once aligned by timecode. Check that both cameras recorded the same take."));
	}

	const int32 SharedFrameCount = Resolver->GetCalibrationFramePaths().Num();
	for (const int32 Frame : FrameIndices)
	{
		if (Frame < 0 || Frame >= SharedFrameCount)
		{
			return Reject(ErrorLabel::InvalidOptions, FString::Printf(
				TEXT("FrameIndices contains frame index %d, but the two cameras share %d frames. Pass indices from 0 to %d."), Frame, SharedFrameCount, SharedFrameCount - 1));
		}
	}

	TArray<int32> Frames = MoveTemp(FrameIndices);
	Frames.Sort();
	Frames.SetNum(Algo::Unique(Frames));

	UMetaHumanCalibrationDiagnosticsOptions* Options = NewObject<UMetaHumanCalibrationDiagnosticsOptions>();
	Options->CameraCalibration = CameraCalibration;
	Options->AreaOfInterestsForCameras = AreasOfInterest;
	Options->FeatureMatchErrorThreshold = Params.FeatureMatchErrorThreshold;

	TStrongObjectPtr<UMetaHumanRobustFeatureMatcher> Matcher(NewObject<UMetaHumanRobustFeatureMatcher>());
	if (!Matcher->Init(CaptureData, Options))
	{
		return Reject(ErrorLabel::InvalidCalibration, FString::Printf(
			TEXT("Calibration '%s' could not be used with capture '%s': it needs a calibration for each of the two cameras, matched by camera ID or in camera order."),
			*CameraCalibration->GetName(), *CaptureData->GetName()));
	}

	const TArray<FString> CameraNames = Matcher->GetCameraNames();
	const TArray<FIntVector2> ImageSizes = Matcher->GetImageSizes();
	check(CameraNames.Num() == 2 && ImageSizes.Num() == 2);

	for (int32 CameraIndex = 0; CameraIndex < 2; ++CameraIndex)
	{
		const FIntVector2& Size = ImageSizes[CameraIndex];
		const TOptional<FBox2D>& Area = Areas.GetValue()[CameraIndex];
		const FBox2D Image(FVector2D::ZeroVector, FVector2D(Size.X, Size.Y));
		if (Area.IsSet() && !(Image.IsInsideOrOn(Area->Min) && Image.IsInsideOrOn(Area->Max)))
		{
			const FMetaHumanAreaOfInterest& Requested = AreasOfInterest[CameraIndex];
			return Reject(ErrorLabel::InvalidOptions, FString::Printf(
				TEXT("AreaOfInterestCamera%s (%s to %s) extends outside the %d x %d image. Keep it within 0,0 and %d,%d, or pass zero size for the full frame."),
				CameraIndex == 0 ? TEXT("A") : TEXT("B"), *Requested.TopLeft.ToString(), *Requested.BottomRight.ToString(), Size.X, Size.Y, Size.X, Size.Y));
		}
	}

	UMetaHumanDiagnoseCalibrationAsyncResult* Result = NewObject<UMetaHumanDiagnoseCalibrationAsyncResult>();

	const FText CaptureName = FText::FromString(CaptureData->GetName());
	const FText ToastTitle = FText::Format(LOCTEXT("DiagnoseToastTitleFmt", "Diagnosing calibration {0} on {1}"), FText::FromString(CameraCalibration->GetName()), CaptureName);

	Result->Start();
	TSharedPtr<FCaptureProgressNotifier> Toast = Result->OpenProgressToast(ToastTitle);

	Async(EAsyncExecution::ThreadPool,
		[Result, Toast, ToastTitle, Matcher = MoveTemp(Matcher), Frames = MoveTemp(Frames), CameraNames, ImageSizes, Areas = MoveTemp(Areas.GetValue()), bIncludeFrameCells = Params.bIncludeFrameCells]()
		{
			ON_SCOPE_EXIT
			{
				Result->Finish();
			};

			auto Fail = [Result, &Toast, &ToastTitle](const TCHAR* InLabel, const FString& InMessage)
			{
				const FString Error = FormatAsyncError(InLabel, InMessage);
				const bool bCanceled = FCString::Strcmp(InLabel, ErrorLabel::Canceled) == 0;

				// Logged whether or not a toast is shown, so the failed toast's output-log link leads somewhere.
				if (bCanceled)
				{
					UE_LOGF(LogMetaHumanRobustFeatureMatcher, Display, "%ls: %ls", *ToastTitle.ToString(), *Error);
				}
				else
				{
					UE_LOGF(LogMetaHumanRobustFeatureMatcher, Warning, "%ls: %ls", *ToastTitle.ToString(), *Error);
				}

				Result->SetError(Error);
				if (Toast)
				{
					Toast->FinishFailure(bCanceled
						? FText::Format(LOCTEXT("DiagnoseToastCanceledFmt", "{0}: canceled"), ToastTitle)
						: FText::Format(LOCTEXT("DiagnoseToastFailedFmt", "{0} failed: {1}"), ToastTitle, FText::FromString(InMessage)));
				}
			};

			const FString CanceledMessage = TEXT("Calibration diagnostics was canceled before it finished. Do not retry unless asked.");

			Result->GetProgressState()->Set(0.0f);
			if (Toast)
			{
				Toast->SetTotal(static_cast<float>(Frames.Num()));
			}

			FMetaHumanCalibrationErrorCalculator Calculator(FVector2D(DiagnosticsGridSize), CameraNames, ImageSizes);
			for (int32 CameraIndex = 0; CameraIndex < FMath::Min(Areas.Num(), CameraNames.Num()); ++CameraIndex)
			{
				if (Areas[CameraIndex].IsSet())
				{
					Calculator.SetAreaOfInterestForCamera(CameraNames[CameraIndex], Areas[CameraIndex].GetValue());
				}
			}

			// One matcher, one frame at a time: it is not known to be safe to use from several threads at once.
			TArray<FFrameStatus> FrameStatuses;
			bool bAnyFeatures = false;
			FString UnreadableImagePath;
			for (int32 Index = 0; Index < Frames.Num(); ++Index)
			{
				if (Result->ShouldCancel())
				{
					Fail(ErrorLabel::Canceled, CanceledMessage);
					return;
				}

				EMetaHumanCalibrationFrameStatus Status = EMetaHumanCalibrationFrameStatus::MatcherFailed;
				switch (Matcher->DetectFeaturesWithResult(Frames[Index], UnreadableImagePath.IsEmpty() ? &UnreadableImagePath : nullptr))
				{
					case EDetectResult::Detected:
					{
						const FDetectedFeatures Features = Matcher->GetFeatures(Frames[Index]);
						if (Features.IsValid())
						{
							Calculator.Update(Features);
							Status = EMetaHumanCalibrationFrameStatus::FeaturesFound;
							bAnyFeatures = true;
						}
						else if (Features.FrameIndex != INDEX_NONE)
						{
							// Read back, but no points matched or none lay inside the areas of interest.
							Status = EMetaHumanCalibrationFrameStatus::NoFeatures;
						}
						break;
					}
					case EDetectResult::ImageUnreadable:
						Status = EMetaHumanCalibrationFrameStatus::ImageUnreadable;
						break;
					default:
						break;
				}
				FrameStatuses.Emplace(Frames[Index], Status);

				Result->GetProgressState()->Set(static_cast<float>(Index + 1) / Frames.Num());
				if (Toast)
				{
					Toast->UpdateProgress(static_cast<float>(Index + 1));
				}
			}

			if (Result->ShouldCancel())
			{
				Fail(ErrorLabel::Canceled, CanceledMessage);
				return;
			}

			if (!bAnyFeatures)
			{
				const TPair<const TCHAR*, FString> Error = MakeNoFeaturesError(FrameStatuses, UnreadableImagePath);
				Fail(Error.Key, Error.Value);
				return;
			}

			FMetaHumanDiagnoseCalibrationResult Payload = MakeDiagnoseCalibrationResult(Calculator, FrameStatuses, DiagnosticsGridSize, bIncludeFrameCells);

			if (Toast)
			{
				Toast->FinishSuccess(FText::Format(LOCTEXT("DiagnoseToastSucceededFmt", "Calibration score {0} over {1} of {2} frames"),
					FText::AsNumber(Payload.Score), FText::AsNumber(Payload.FramesWithFeatures), FText::AsNumber(Frames.Num())));
			}

			Result->SetValue(MoveTemp(Payload));
		});

	return Result;
}

#undef LOCTEXT_NAMESPACE