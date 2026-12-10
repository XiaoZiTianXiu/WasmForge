// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanCalibrationGenerationUtils.h"

#include "MetaHumanCalibrationGenerator.h"
#include "MetaHumanCalibrationGeneratorConfig.h"
#include "MetaHumanCalibrationGeneratorOptions.h"
#include "Utils/MetaHumanCalibrationFrameResolver.h"

#include "CaptureData.h"
#include "ImageSequenceUtils.h"
#include "ImgMediaSource.h"

#include "CaptureProgressNotifier.h"

#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "JsonObjectConverter.h"
#include "Misc/App.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/ScopeLock.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "UObject/Package.h"

DEFINE_LOG_CATEGORY_STATIC(LogMetaHumanCalibrationGeneration, Log, All);

#define LOCTEXT_NAMESPACE "MetaHumanCalibrationGeneration"

namespace UE::MetaHuman::CalibrationGeneration
{

FCaptureProgressNotifier::FFormatConfig MakeProgressToastFormat()
{
	FCaptureProgressNotifier::FFormatConfig FormatConfig;
	FormatConfig.StartingSubText = LOCTEXT("CalibrationStarting", "Starting...");
	FormatConfig.ProgressRatioFormat = LOCTEXT("CalibrationProgressRatioFmt", "Processed {0} / {1} frames...");
	FormatConfig.ProgressFormat = LOCTEXT("CalibrationProgressFmt", "Processed {0} frames...");
	FormatConfig.ElapsedFormat = LOCTEXT("CalibrationElapsedFmt", "Finished in {1}s.");
	FormatConfig.AbandonedText = LOCTEXT("CalibrationAbandoned", "Calibration ended without reporting a result.");
	return FormatConfig;
}

FMetaHumanCalibrationCallbacks MakeProgressCallbacks(UCaptureCancellableAsyncResult* InResult, const TSharedPtr<FCaptureProgressNotifier>& InToast)
{
	check(InResult);

	// Shared by the callbacks, which may outlive this call and run on different threads.
	const TSharedRef<std::atomic<int32>> TotalFrames = MakeShared<std::atomic<int32>>(0);

	// Parallel workers report out of order. The toast shows the last value it was given, so only a higher count is
	// passed on, under a lock so two increases can't reach it in the wrong order.
	struct FToastCount
	{
		FCriticalSection Lock;
		int32 Shown = 0;
	};
	const TSharedRef<FToastCount> ToastCount = MakeShared<FToastCount>();

	FMetaHumanCalibrationCallbacks Callbacks;
	Callbacks.OnInitialized = [Progress = InResult->GetProgressState(), InToast, TotalFrames, ToastCount](int32 InTotal)
	{
		*TotalFrames = InTotal;
		Progress->Set(InTotal > 0 ? 0.0f : -1.0f);
		if (InToast)
		{
			FScopeLock Lock(&ToastCount->Lock);
			ToastCount->Shown = 0;
			InToast->SetTotal(static_cast<float>(InTotal));
		}
	};
	Callbacks.OnProgress = [Progress = InResult->GetProgressState(), InToast, TotalFrames, ToastCount](int32 InCompleted)
	{
		if (const int32 Total = TotalFrames->load(); Total > 0)
		{
			Progress->Raise(static_cast<float>(InCompleted) / static_cast<float>(Total));
		}
		if (InToast)
		{
			FScopeLock Lock(&ToastCount->Lock);
			if (InCompleted > ToastCount->Shown)
			{
				ToastCount->Shown = InCompleted;
				InToast->UpdateProgress(static_cast<float>(InCompleted));
			}
		}
	};
	Callbacks.ShouldCancel = [InResult]()
	{
		return InResult->ShouldCancel();
	};
	return Callbacks;
}

void SetProgressToastStage(const TSharedPtr<FCaptureProgressNotifier>& InToast, const FText& InTitle)
{
	if (InToast)
	{
		// Report the new stage's starting progress first so the redraw does not show the previous stage's count.
		InToast->SetTotal(0.0f);
		InToast->UpdateProgress(0.0f);
		InToast->SetTitle(InTitle);
	}
}

void FinishProgressToast(const TSharedPtr<FCaptureProgressNotifier>& InToast, const FString& InError, const FText& InSuccessMessage, const FText& InTitle)
{
	// Logged whether or not a toast is shown, so the failed toast's output-log link leads somewhere.
	if (InError.StartsWith(FString::Printf(TEXT("[%s]"), ErrorLabel::Canceled)))
	{
		UE_LOGF(LogMetaHumanCalibrationGeneration, Display, "%ls: %ls", *InTitle.ToString(), *InError);
	}
	else if (!InError.IsEmpty())
	{
		UE_LOGF(LogMetaHumanCalibrationGeneration, Warning, "%ls: %ls", *InTitle.ToString(), *InError);
	}

	if (!InToast)
	{
		return;
	}

	if (InError.IsEmpty())
	{
		InToast->FinishSuccess(InSuccessMessage);
	}
	else if (InError.StartsWith(FString::Printf(TEXT("[%s]"), ErrorLabel::Canceled)))
	{
		InToast->FinishFailure(FText::Format(LOCTEXT("CalibrationCanceledFmt", "{0}: canceled"), InTitle));
	}
	else
	{
		InToast->FinishFailure(FText::Format(LOCTEXT("CalibrationFailedFmt", "{0} failed: {1}"), InTitle, FText::FromString(StripErrorLabel(InError))));
	}
}

FString FormatError(const TCHAR* InLabel, const FString& InMessage)
{
	return FString::Printf(TEXT("[%s] %s"), InLabel, *InMessage);
}

FString StripErrorLabel(const FString& InError)
{
	int32 LabelEnd = INDEX_NONE;
	if (InError.StartsWith(TEXT("[")) && InError.FindChar(TEXT(']'), LabelEnd))
	{
		return InError.Mid(LabelEnd + 1).TrimStart();
	}
	return InError;
}

TOptional<FString> ValidateBoardConfig(const FMetaHumanCalibrationBoardConfig& InBoardConfig)
{
	if (InBoardConfig.BoardPatternWidth <= 0 || InBoardConfig.BoardPatternHeight <= 0
		|| !FMath::IsFinite(InBoardConfig.BoardSquareSizeCm) || InBoardConfig.BoardSquareSizeCm <= 0.0f)
	{
		return FormatError(ErrorLabel::InvalidBoardConfig,
			TEXT("BoardConfig is invalid: square counts must be at least 1 and the square size must be greater than 0 cm."));
	}

	// A symmetric board has no unique orientation, so the stereo pair can be matched 180 degrees apart.
	if (InBoardConfig.BoardPatternWidth == InBoardConfig.BoardPatternHeight
		|| (InBoardConfig.BoardPatternWidth % 2 == InBoardConfig.BoardPatternHeight % 2))
	{
		return FormatError(ErrorLabel::InvalidBoardConfig,
			TEXT("BoardConfig is symmetrical (equal dimensions or both dimensions with the same parity). Symmetrical chessboards cause a 180-degree orientation ambiguity and stereo calibration failure. Use an asymmetric board with one odd and one even dimension (e.g. 11x16)."));
	}

	return {};
}

TOptional<FString> ValidateMaximumEdgeBlurPercent(float InMaximumEdgeBlurPercent)
{
	if (!FMath::IsFinite(InMaximumEdgeBlurPercent) || InMaximumEdgeBlurPercent <= 0.0f || InMaximumEdgeBlurPercent > 100.0f)
	{
		return FormatError(ErrorLabel::InvalidOptions,
			TEXT("MaximumEdgeBlurPercent must be greater than 0 and no greater than 100. Pass the recommended default of 8.0 or another value in that range."));
	}

	return {};
}

TOptional<FString> ValidateCommonArguments(const FMetaHumanCalibrationBoardConfig& InBoardConfig,
										   const FMetaHumanCalibrationFrameSelectionParams& InOptions)
{
	if (TOptional<FString> Error = ValidateBoardConfig(InBoardConfig))
	{
		return Error;
	}

	auto CheckRegion = [](const FMetaHumanCalibrationRegionOfInterest& InRegion, const TCHAR* InName) -> TOptional<FString>
	{
		const bool bInBounds = InRegion.MinX >= 0.0f && InRegion.MinY >= 0.0f && InRegion.MaxX <= 1.0f && InRegion.MaxY <= 1.0f;
		const bool bOrdered = InRegion.MaxX > InRegion.MinX && InRegion.MaxY > InRegion.MinY;
		if (!bInBounds || !bOrdered)
		{
			return FormatError(ErrorLabel::InvalidOptions, FString::Printf(TEXT("%s must be fractions in 0..1 with Max > Min."), InName));
		}
		return {};
	};

	if (TOptional<FString> Error = CheckRegion(InOptions.RegionCameraA, TEXT("RegionCameraA")))
	{
		return Error;
	}

	if (TOptional<FString> Error = CheckRegion(InOptions.RegionCameraB, TEXT("RegionCameraB")))
	{
		return Error;
	}

	return ValidateMaximumEdgeBlurPercent(InOptions.MaximumEdgeBlurPercent);
}

TOptional<FString> ValidateGenerateArguments(const FMetaHumanCalibrationGenerateParams& InOptions)
{
	if (!InOptions.SelectedFrames.IsEmpty() && InOptions.SelectedFrames.Num() < MinimumCalibrationFrames)
	{
		return FormatError(ErrorLabel::InvalidOptions, FString::Printf(
			TEXT("SelectedFrames has %d frames, but a stereo solve needs at least %d. Pass at least %d frames, or leave SelectedFrames empty to select frames automatically."),
			InOptions.SelectedFrames.Num(), MinimumCalibrationFrames, MinimumCalibrationFrames));
	}

	if (!InOptions.AssetName.IsEmpty())
	{
		FText Reason;
		if (!FName::IsValidXName(InOptions.AssetName, INVALID_OBJECTNAME_CHARACTERS, &Reason))
		{
			return FormatError(ErrorLabel::InvalidOutputPath, FString::Printf(
				TEXT("AssetName '%s' is not a plain asset name: %s Pass a name only, with no slashes, dots or extension."),
				*InOptions.AssetName, *Reason.ToString()));
		}
	}

	return ValidatePackagePath(InOptions.PackagePath);
}

TValueOrError<FCaptureInfo, FString> ValidateCapture(const UFootageCaptureData* InCaptureData)
{
	if (!IsValid(InCaptureData))
	{
		return MakeError(FormatError(ErrorLabel::InvalidCaptureData,
			TEXT("The capture data asset is null or unloadable. Pass a valid stereo UFootageCaptureData asset.")));
	}

	if (InCaptureData->ImageSequences.Num() < 2)
	{
		return MakeError(FormatError(ErrorLabel::InvalidCaptureData, FString::Printf(
			TEXT("Stereo calibration expects 2 camera streams, but the capture has %d. Provide a two-camera stereo capture."),
			InCaptureData->ImageSequences.Num())));
	}

	const UImgMediaSource* CameraA = InCaptureData->ImageSequences[0];
	const UImgMediaSource* CameraB = InCaptureData->ImageSequences[1];
	if (!IsValid(CameraA) || !IsValid(CameraB))
	{
		return MakeError(FormatError(ErrorLabel::InvalidCaptureData,
			TEXT("One or both camera image sequences on the capture are invalid. Re-ingest the capture.")));
	}

	FCaptureInfo Info;
	int32 NumImagesA = 0;
	int32 NumImagesB = 0;
	if (!FImageSequenceUtils::GetImageSequenceInfoFromAsset(CameraA, Info.CameraASize, NumImagesA)
		|| !FImageSequenceUtils::GetImageSequenceInfoFromAsset(CameraB, Info.CameraBSize, NumImagesB))
	{
		return MakeError(FormatError(ErrorLabel::InvalidCaptureData,
			TEXT("Could not read image-sequence metadata from one or both camera streams. Re-ingest or repair the capture.")));
	}

	const FFrameRate RateA = CameraA->FrameRateOverride;
	const FFrameRate RateB = CameraB->FrameRateOverride;
	if (RateA.Numerator <= 0 || RateA.Denominator <= 0 || RateB.Numerator <= 0 || RateB.Denominator <= 0)
	{
		return MakeError(FormatError(ErrorLabel::ZeroOrBadFrameRate,
			TEXT("A camera stream has a zero or invalid frame rate. Set a valid frame rate on the media source before calibrating.")));
	}

	TOptional<FMetaHumanCalibrationFrameResolver> Resolver = FMetaHumanCalibrationFrameResolver::CreateFromCaptureData(InCaptureData);
	if (!Resolver.IsSet())
	{
		return MakeError(FormatError(ErrorLabel::FrameResolutionFailed,
			TEXT("The two camera streams could not be aligned into stereo frames. Re-ingest or repair the capture.")));
	}

	if (!Resolver->HasFrames())
	{
		return MakeError(FormatError(ErrorLabel::NoMatchingFrames,
			TEXT("The two camera streams share no frames once aligned by timecode. Check that both cameras recorded the same take at compatible frame rates.")));
	}

	Info.SharedFrameCount = Resolver->GetCalibrationFramePaths().Num();

	return MakeValue(MoveTemp(Info));
}

TOptional<FString> ValidateSelectedFrames(const TArray<int32>& InSelectedFrames, int32 InSharedFrameCount, const TCHAR* InFieldName)
{
	for (const int32 FrameIndex : InSelectedFrames)
	{
		if (FrameIndex < 0 || FrameIndex >= InSharedFrameCount)
		{
			return FormatError(ErrorLabel::InvalidOptions, FString::Printf(
				TEXT("%s contains frame index %d, but the two cameras share %d frames. Pass indices from 0 to %d, such as those returned by ProposeCalibrationFrames."),
				InFieldName, FrameIndex, InSharedFrameCount, InSharedFrameCount - 1));
		}
	}

	return {};
}

FString NormalizePackagePath(const FString& InPackagePath)
{
	FString Path = InPackagePath;
	while (Path.Len() > 1 && Path.EndsWith(TEXT("/")))
	{
		Path.LeftChopInline(1);
	}
	return Path;
}

TOptional<FString> ValidatePackagePath(const FString& InPackagePath)
{
	if (InPackagePath.IsEmpty())
	{
		return {};
	}

	const FString Path = NormalizePackagePath(InPackagePath);

	FText Reason;
	if (!FPackageName::IsValidTextForLongPackageName(Path, &Reason))
	{
		return FormatError(ErrorLabel::InvalidOutputPath, FString::Printf(
			TEXT("PackagePath '%s' is not a valid content folder: %s Pass a mounted content path such as /Game/Calibration, not a filesystem directory."),
			*InPackagePath, *Reason.ToString()));
	}

	if (!FPackageName::IsValidPath(Path))
	{
		return FormatError(ErrorLabel::InvalidOutputPath, FString::Printf(
			TEXT("PackagePath '%s' is not under a mounted content root. Pass a content path such as /Game/Calibration."),
			*InPackagePath));
	}

	return {};
}

FString ClassifyGeneratorError(const FMetaHumanCalibrationGeneratorError& InError)
{
	const TCHAR* Label = ErrorLabel::SolverError;
	FString Message = InError.Message.IsEmpty() ? FString(TEXT("Calibration failed.")) : InError.Message;

	switch (InError.Code)
	{
	case EMetaHumanCalibrationGeneratorErrorCode::InvalidConfig:
		Label = ErrorLabel::InvalidBoardConfig;
		break;

	case EMetaHumanCalibrationGeneratorErrorCode::InvalidCaptureData:
		Label = ErrorLabel::InvalidCaptureData;
		break;

	case EMetaHumanCalibrationGeneratorErrorCode::InvalidOptions:
		Label = ErrorLabel::InvalidOptions;
		break;

	case EMetaHumanCalibrationGeneratorErrorCode::FrameResolutionFailed:
		Label = ErrorLabel::FrameResolutionFailed;
		Message = TEXT("The frame resolver could not be built from this capture data - the capture asset itself is unusable, not the footage content. Re-ingest or repair the UFootageCaptureData asset (this is not fixed by adding frames or loosening the edge-blur percentage).");
		break;

	case EMetaHumanCalibrationGeneratorErrorCode::NoMatchingFrames:
		Label = ErrorLabel::NoMatchingFrames;
		break;

	case EMetaHumanCalibrationGeneratorErrorCode::InsufficientFrames:
		Label = ErrorLabel::ChessboardNotFound;
		Message += TEXT(" Pick frames where the whole board is sharp and visible to both cameras, raise MaximumEdgeBlurPercent, or re-shoot with a clearer, closer board.");
		break;

	case EMetaHumanCalibrationGeneratorErrorCode::AssetCreationFailed:
		Label = ErrorLabel::AssetCreationFailed;
		Message += TEXT(" Check the content folder is writable and not locked in source control, then retry once.");
		break;

	case EMetaHumanCalibrationGeneratorErrorCode::Canceled:
		Label = ErrorLabel::Canceled;
		Message = TEXT("Calibration was canceled before it finished. No calibration asset was created and the capture is unchanged. Do not retry unless asked.");
		break;

	case EMetaHumanCalibrationGeneratorErrorCode::CalibrationFailed:
	case EMetaHumanCalibrationGeneratorErrorCode::None:
	case EMetaHumanCalibrationGeneratorErrorCode::Unknown:
	default:
		break;
	}

	return FormatError(Label, Message);
}

FMetaHumanAreaOfInterest PixelizeRegion(const FMetaHumanCalibrationRegionOfInterest& InRegion, const FIntVector2& InImageSize)
{
	const double Width = static_cast<double>(InImageSize.X);
	const double Height = static_cast<double>(InImageSize.Y);

	FMetaHumanAreaOfInterest AreaOfInterest;
	AreaOfInterest.TopLeft = FVector2D(FMath::RoundToDouble(InRegion.MinX * Width), FMath::RoundToDouble(InRegion.MinY * Height));
	AreaOfInterest.BottomRight = FVector2D(FMath::RoundToDouble(InRegion.MaxX * Width), FMath::RoundToDouble(InRegion.MaxY * Height));
	return AreaOfInterest;
}

UMetaHumanCalibrationGeneratorConfig* BuildGeneratorConfig(const FMetaHumanCalibrationBoardConfig& InBoardConfig)
{
	check(IsInGameThread());

	UMetaHumanCalibrationGeneratorConfig* Config = NewObject<UMetaHumanCalibrationGeneratorConfig>();
	Config->BoardPatternWidth = InBoardConfig.BoardPatternWidth;
	Config->BoardPatternHeight = InBoardConfig.BoardPatternHeight;
	Config->BoardSquareSize = InBoardConfig.BoardSquareSizeCm;
	return Config;
}

bool WriteBoardConfigFile(const UMetaHumanCalibrationGeneratorConfig& InConfig, const FString& InFilePath)
{
	const TUniquePtr<FArchive> Archive(IFileManager::Get().CreateFileWriter(*InFilePath));
	if (!Archive)
	{
		return false;
	}

	const TSharedRef<FJsonObject> JsonObject = MakeShared<FJsonObject>();
	FJsonObjectConverter::UStructToJsonObject(UMetaHumanCalibrationGeneratorConfig::StaticClass(), &InConfig, JsonObject);

	const TSharedRef<TJsonWriter<>> JsonWriter = TJsonWriterFactory<>::Create(Archive.Get(), 0);
	const bool bSerialized = FJsonSerializer::Serialize(JsonObject, JsonWriter);

	return Archive->Close() && bSerialized;
}

TSharedPtr<FJsonObject> ReadBoardConfigFile(const FString& InFilePath)
{
	TArray<uint8> Bytes;
	if (!FFileHelper::LoadFileToArray(Bytes, *InFilePath, FILEREAD_Silent))
	{
		return nullptr;
	}

	// WriteBoardConfigFile writes UTF-16LE without a byte order mark; a file written by hand or by a script is usually UTF-8.
	FString Text;
	const bool bUtf16WithoutBom = Bytes.Num() >= 2 && Bytes.Num() % 2 == 0 && Bytes[0] != 0 && Bytes[1] == 0;
	if (bUtf16WithoutBom)
	{
		const auto Converted = StringCast<TCHAR>(reinterpret_cast<const UTF16CHAR*>(Bytes.GetData()), Bytes.Num() / 2);
		Text = FString::ConstructFromPtrSize(Converted.Get(), Converted.Length());
	}
	else
	{
		FFileHelper::BufferToString(Text, Bytes.GetData(), Bytes.Num());
	}

	const TSharedRef<TJsonReader<>> JsonReader = TJsonReaderFactory<>::Create(Text);

	TSharedPtr<FJsonObject> JsonObject;
	if (!FJsonSerializer::Deserialize(JsonReader, JsonObject) || !JsonObject.IsValid())
	{
		return nullptr;
	}

	return JsonObject;
}

UMetaHumanCalibrationGeneratorConfig* BoardConfigFromJson(const TSharedRef<FJsonObject>& InJsonObject)
{
	check(IsInGameThread());

	UMetaHumanCalibrationGeneratorConfig* Config = NewObject<UMetaHumanCalibrationGeneratorConfig>(GetTransientPackage());
	if (!FJsonObjectConverter::JsonObjectToUStruct(InJsonObject, UMetaHumanCalibrationGeneratorConfig::StaticClass(), Config))
	{
		return nullptr;
	}

	return Config;
}

UMetaHumanCalibrationGeneratorOptions* BuildGeneratorOptions(const UFootageCaptureData* InCaptureData,
															  const FMetaHumanCalibrationGenerateParams& InOptions,
															  const FCaptureInfo& InCaptureInfo)
{
	UMetaHumanCalibrationGeneratorOptions* Options = BuildGeneratorOptions(InCaptureData, static_cast<const FMetaHumanCalibrationFrameSelectionParams&>(InOptions), InCaptureInfo);

	if (!InOptions.AssetName.IsEmpty())
	{
		Options->AssetName = InOptions.AssetName;
	}

	if (!InOptions.PackagePath.IsEmpty())
	{
		Options->PackagePath.Path = NormalizePackagePath(InOptions.PackagePath);
	}

	Options->SelectedFrames = InOptions.SelectedFrames;

	return Options;
}

UMetaHumanCalibrationGeneratorOptions* BuildGeneratorOptions(const UFootageCaptureData* InCaptureData,
															  const FMetaHumanCalibrationFrameSelectionParams& InOptions,
															  const FCaptureInfo& InCaptureInfo)
{
	check(IsInGameThread());

	UMetaHumanCalibrationGeneratorOptions* Options = NewObject<UMetaHumanCalibrationGeneratorOptions>();

	Options->AssetName = FString::Printf(TEXT("CC_%s"), *InCaptureData->GetName());
	Options->PackagePath.Path = FPackageName::GetLongPackagePath(InCaptureData->GetPackage()->GetName());

	Options->MaximumEdgeBlurPercent = InOptions.MaximumEdgeBlurPercent;
	// The operation's own save would save every dirty asset under PackagePath; GenerateCalibration saves only the
	// created asset and the capture itself, after the operation (InOptions.bAutoSaveAssets).
	Options->bAutoSaveAssets = false;

	// One entry per camera, in ImageSequences order.
	Options->AreaOfInterestsForCameras.Reset(2);
	Options->AreaOfInterestsForCameras.Add(PixelizeRegion(InOptions.RegionCameraA, InCaptureInfo.CameraASize));
	Options->AreaOfInterestsForCameras.Add(PixelizeRegion(InOptions.RegionCameraB, InCaptureInfo.CameraBSize));

	return Options;
}

} // namespace UE::MetaHuman::CalibrationGeneration

#undef LOCTEXT_NAMESPACE
