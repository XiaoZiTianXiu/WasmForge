// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanDepthGenerationUtils.h"

#include "MetaHumanDepthGenerationService.h"
#include "MetaHumanDepthGeneratorTypes.h"

#include "CameraCalibration.h"
#include "CaptureCancellableAsyncResult.h"
#include "CaptureData.h"
#include "ImgMediaSource.h"
#include "LensFile.h"

#include "Async/Async.h"
#include "FileHelpers.h"
#include "HAL/CriticalSection.h"
#include "IAssetTools.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/ScopeLock.h"
#include "UObject/Package.h"

#define LOCTEXT_NAMESPACE "MetaHumanDepthGenerationUtils"

namespace UE::MetaHuman::DepthGeneration
{

namespace Private
{

using UE::CaptureManager::FormatAsyncError;

/**
 * Captures on which generation is currently running, so a second call for the same capture is rejected instead of
 * racing the first over the same output directory and capture fields. The lock is held only around the set
 * operations, never across generation.
 */
static FCriticalSection InFlightCaptureLock;
static TSet<FSoftObjectPath> InFlightCaptures;

static FString TrimTrailingSeparators(const FString& InPath)
{
	FString Path = InPath;
	while (Path.Len() > 1
		&& (Path.EndsWith(TEXT("/")) || Path.EndsWith(TEXT("\\")))
		&& Path[Path.Len() - 2] != TEXT(':')) // "D:/" stays a drive root; "D:" would be drive-relative
	{
		Path.LeftChopInline(1);
	}
	return Path;
}

/** "D:", "D:/" or "D:\". */
static bool IsDriveRoot(const FString& InPath)
{
	return (InPath.Len() == 2 && InPath[1] == TEXT(':'))
		|| (InPath.Len() == 3 && InPath[1] == TEXT(':') && (InPath[2] == TEXT('/') || InPath[2] == TEXT('\\')));
}

/** Whether InPath is InRoot or inside it. InRoot may end with a slash. */
static bool IsUnderRoot(const FString& InPath, FString InRoot)
{
	InRoot = TrimTrailingSeparators(InRoot);
	return InPath.Equals(InRoot, ESearchCase::IgnoreCase) || InPath.StartsWith(InRoot + TEXT("/"), ESearchCase::IgnoreCase);
}

/** /Game plus the content folders of the enabled project and engine plugins. */
static bool IsUnderAssetContentRoot(const FString& InPath)
{
	if (IsUnderRoot(InPath, TEXT("/Game")))
	{
		return true;
	}

	for (const TSharedRef<IPlugin>& Plugin : IPluginManager::Get().GetEnabledPlugins())
	{
		const EPluginLoadedFrom LoadedFrom = Plugin->GetLoadedFrom();
		if (!Plugin->CanContainContent() || (LoadedFrom != EPluginLoadedFrom::Project && LoadedFrom != EPluginLoadedFrom::Engine))
		{
			continue;
		}

		const FString Mount = Plugin->GetMountedAssetPath();
		if (!Mount.IsEmpty() && IsUnderRoot(InPath, Mount))
		{
			return true;
		}
	}

	return false;
}

/** Saves the created assets and the capture; only those that are dirty. Game thread. */
static bool SaveCreatedAssets_GameThread(const FSoftObjectPath& InDepthImageSequence, const FSoftObjectPath& InDepthCalibration, const FSoftObjectPath& InCaptureData)
{
	check(IsInGameThread());

	const UImgMediaSource* DepthImageSequence = Cast<UImgMediaSource>(InDepthImageSequence.ResolveObject());
	const UCameraCalibration* DepthCalibration = Cast<UCameraCalibration>(InDepthCalibration.ResolveObject());
	const UFootageCaptureData* CaptureData = Cast<UFootageCaptureData>(InCaptureData.ResolveObject());

	if (!IsValid(DepthImageSequence) || !IsValid(DepthCalibration) || !IsValid(CaptureData))
	{
		return false;
	}

	TArray<UPackage*> Packages;
	Packages.Add(DepthImageSequence->GetPackage());
	Packages.AddUnique(DepthCalibration->GetPackage());

	// Only the depth lens file is new: the depth calibration is a copy of the source calibration and shares its other
	// lens files, which belong to the source and are not saved here.
	for (const FExtendedLensFile& Camera : DepthCalibration->CameraCalibrations)
	{
		if (Camera.IsDepthCamera && IsValid(Camera.LensFile))
		{
			Packages.AddUnique(Camera.LensFile->GetPackage());
		}
	}

	Packages.AddUnique(CaptureData->GetPackage());

	return UEditorLoadingAndSavingUtils::SavePackages(Packages, /* bOnlyDirty */ true);
}

} // namespace Private

TOptional<FString> ValidateDistanceRange(const FMetaHumanDepthGenerationOptions& InOptions)
{
	using namespace Private;

	static constexpr float MaxSupportedDistanceCm = 200.0f;

	if (!FMath::IsFinite(InOptions.MinDistanceCm) || !FMath::IsFinite(InOptions.MaxDistanceCm))
	{
		return FormatAsyncError(ErrorLabel::InvalidOptions, TEXT("MinDistanceCm and MaxDistanceCm must be finite numbers."));
	}

	if (InOptions.MinDistanceCm <= 0.0f)
	{
		return FormatAsyncError(ErrorLabel::InvalidOptions, FString::Printf(
			TEXT("MinDistanceCm must be greater than 0, but %.3f was given. Omit the field to use the default of 10 cm."),
			InOptions.MinDistanceCm));
	}

	if (InOptions.MaxDistanceCm <= InOptions.MinDistanceCm)
	{
		return FormatAsyncError(ErrorLabel::InvalidOptions, FString::Printf(
			TEXT("MaxDistanceCm (%.3f) must be greater than MinDistanceCm (%.3f)."),
			InOptions.MaxDistanceCm, InOptions.MinDistanceCm));
	}

	if (InOptions.MaxDistanceCm > MaxSupportedDistanceCm)
	{
		return FormatAsyncError(ErrorLabel::InvalidOptions, FString::Printf(
			TEXT("MaxDistanceCm (%.3f) exceeds the supported maximum of %.0f cm."),
			InOptions.MaxDistanceCm, MaxSupportedDistanceCm));
	}

	return {};
}

TOptional<FString> ValidateOutputPaths(const FMetaHumanDepthGenerationOptions& InOptions)
{
	using namespace Private;

	if (!InOptions.DepthAssetName.IsEmpty())
	{
		FText Reason;
		if (!FName::IsValidXName(InOptions.DepthAssetName, INVALID_OBJECTNAME_CHARACTERS, &Reason))
		{
			return FormatAsyncError(ErrorLabel::InvalidOutputPath, FString::Printf(
				TEXT("DepthAssetName '%s' is not a plain asset name: %s Pass a name only, with no slashes, dots or extension."),
				*InOptions.DepthAssetName, *Reason.ToString()));
		}
	}

	if (!InOptions.DepthAssetPackagePath.IsEmpty())
	{
		const FString Path = TrimTrailingSeparators(InOptions.DepthAssetPackagePath);

		FText Reason;
		if (!FPackageName::IsValidTextForLongPackageName(Path, &Reason))
		{
			return FormatAsyncError(ErrorLabel::InvalidOutputPath, FString::Printf(
				TEXT("DepthAssetPackagePath '%s' is not a valid content folder: %s Pass a mounted content path such as /Game/Footage, not a filesystem directory."),
				*InOptions.DepthAssetPackagePath, *Reason.ToString()));
		}

		if (!FPackageName::IsValidPath(Path))
		{
			return FormatAsyncError(ErrorLabel::InvalidOutputPath, FString::Printf(
				TEXT("DepthAssetPackagePath '%s' is not under a mounted content root. Pass a content path such as /Game/Footage."),
				*InOptions.DepthAssetPackagePath));
		}
	}

	if (!InOptions.DepthFrameOutputDirectory.IsEmpty())
	{
		// IsValidPath is a mount-root prefix test, so it spots a content path with or without a trailing slash.
		const FString Directory = TrimTrailingSeparators(InOptions.DepthFrameOutputDirectory);
		if (FPackageName::IsValidPath(Directory))
		{
			return FormatAsyncError(ErrorLabel::InvalidOutputPath, FString::Printf(
				TEXT("DepthFrameOutputDirectory '%s' is a UE content path. Pass an absolute filesystem directory such as D:/Captures/Take01/Depth."),
				*InOptions.DepthFrameOutputDirectory));
		}

		if (FPaths::IsRelative(Directory))
		{
			return FormatAsyncError(ErrorLabel::InvalidOutputPath, FString::Printf(
				TEXT("DepthFrameOutputDirectory '%s' is a relative path. Pass an absolute filesystem directory such as D:/Captures/Take01/Depth."),
				*InOptions.DepthFrameOutputDirectory));
		}

		if (IsDriveRoot(InOptions.DepthFrameOutputDirectory))
		{
			return FormatAsyncError(ErrorLabel::InvalidOutputPath, FString::Printf(
				TEXT("DepthFrameOutputDirectory '%s' is a drive root. Pass a folder such as D:/Captures/Take01/Depth."),
				*InOptions.DepthFrameOutputDirectory));
		}
	}

	return {};
}

TOptional<FString> ValidateCapture(const UFootageCaptureData* InCaptureData)
{
	using namespace Private;

	if (!IsValid(InCaptureData))
	{
		return FormatAsyncError(ErrorLabel::InvalidCaptureData,
			TEXT("No capture asset was supplied. Pass the UFootageCaptureData asset to generate depth for."));
	}

	if (TValueOrError<void, FDepthGenerationError> Footage = ValidateFootage(InCaptureData); Footage.HasError())
	{
		return ClassifyError(Footage.GetError());
	}

	return {};
}

TValueOrError<UCameraCalibration*, FString> ResolveCalibration(const UFootageCaptureData* InCaptureData, UCameraCalibration* InCalibration)
{
	using namespace Private;

	check(IsInGameThread());
	check(InCaptureData);

	// Fall back only when the caller passed none: a calibration that was passed but has since been deleted must not
	// be silently replaced by a different one.
	if (InCalibration && !IsValid(InCalibration))
	{
		return MakeError(FormatAsyncError(ErrorLabel::CalibrationMissing,
			TEXT("The CameraCalibration passed is no longer valid (it may have been deleted). Pass a valid stereo calibration asset, or null to use the capture's own.")));
	}

	UCameraCalibration* Calibration = InCalibration;
	if (!Calibration && !InCaptureData->CameraCalibrations.IsEmpty())
	{
		Calibration = InCaptureData->CameraCalibrations[0];
	}

	if (!Calibration || !IsValid(Calibration))
	{
		return MakeError(FormatAsyncError(ErrorLabel::CalibrationMissing, FString::Printf(
			TEXT("No CameraCalibration was passed and the capture '%s' has no calibration of its own. Ask the user which stereo calibration asset to use and pass it; do not choose one yourself."),
			*InCaptureData->GetName())));
	}

	if (Calibration->CameraCalibrations.Num() < 2)
	{
		return MakeError(FormatAsyncError(ErrorLabel::CalibrationNotStereo, FString::Printf(
			TEXT("The calibration '%s' describes %d camera(s); depth needs a stereo calibration with at least two. Ask the user for a different calibration asset; do not choose a replacement yourself."),
			*Calibration->GetName(), Calibration->CameraCalibrations.Num())));
	}

	return MakeValue(Calibration);
}

TOptional<FString> ValidateReplaceExistingDepth(const UFootageCaptureData* InCaptureData, bool bInReplaceExistingDepth)
{
	using namespace Private;

	check(InCaptureData);

	if (!InCaptureData->DepthSequences.IsEmpty() && !bInReplaceExistingDepth)
	{
		return FormatAsyncError(ErrorLabel::DepthAlreadyExists, FString::Printf(
			TEXT("The capture '%s' already has depth. Nothing was written. Confirm with the user that the existing depth may be superseded, then call again with bReplaceExistingDepth set to true; the existing assets are kept and only this capture's references change."),
			*InCaptureData->GetName()));
	}

	return {};
}

TValueOrError<FDepthGenerationParameters, FString> DeriveParameters(
	const UFootageCaptureData* InCaptureData,
	UCameraCalibration* InCalibration,
	const FMetaHumanDepthGenerationOptions& InOptions)
{
	using namespace Private;

	check(IsInGameThread());
	check(InCaptureData);

	const FString DefaultName = InCaptureData->GetName() + TEXT("_DepthSequence");

	FDepthGenerationParameters Parameters;
	Parameters.ReferenceCameraCalibration = InCalibration;
	Parameters.DepthAssetName = InOptions.DepthAssetName.IsEmpty() ? DefaultName : InOptions.DepthAssetName;
	Parameters.MinDistance = InOptions.MinDistanceCm;
	Parameters.MaxDistance = InOptions.MaxDistanceCm;
	Parameters.DepthPrecision = InOptions.DepthPrecision;
	Parameters.DepthResolution = InOptions.DepthResolution;
	Parameters.bExcludeDepthFilesFromImport = InOptions.bExcludeDepthFilesFromImport;
	Parameters.bCompressDepthFiles = InOptions.bCompressDepthFiles;
	Parameters.bAutoSaveAssets = false;

	if (InOptions.DepthAssetPackagePath.IsEmpty())
	{
		const UPackage* Package = InCaptureData->GetPackage();
		Parameters.PackagePath = Package ? FPackageName::GetLongPackagePath(Package->GetName()) : FString();

		if (Parameters.PackagePath.IsEmpty())
		{
			return MakeError(FormatAsyncError(ErrorLabel::InvalidOutputPath,
				TEXT("The capture is not in a content folder, so no default folder for the depth asset can be derived. Pass Options.DepthAssetPackagePath.")));
		}
	}
	else
	{
		Parameters.PackagePath = TrimTrailingSeparators(InOptions.DepthAssetPackagePath);
	}

	if (InOptions.DepthFrameOutputDirectory.IsEmpty())
	{
		const UPackage* Package = InCaptureData->GetPackage();
		const FString LocalFullPath = Package ? Package->GetLoadedPath().GetLocalFullPath() : FString();

		if (LocalFullPath.IsEmpty())
		{
			return MakeError(FormatAsyncError(ErrorLabel::InvalidOutputPath,
				TEXT("The capture asset has never been saved, so no default depth frame directory can be derived. Save the capture, or pass Options.DepthFrameOutputDirectory.")));
		}

		Parameters.ImageSequenceRootPath = FPaths::GetPath(FPaths::ConvertRelativePathToFull(LocalFullPath)) / DefaultName;
	}
	else
	{
		Parameters.ImageSequenceRootPath = TrimTrailingSeparators(InOptions.DepthFrameOutputDirectory);
	}

	return MakeValue(MoveTemp(Parameters));
}

TOptional<FString> ValidateAssetFolder(const FString& InPackagePath)
{
	using namespace Private;

	check(IsInGameThread());

	const FString Path = TrimTrailingSeparators(InPackagePath);

	if (Path.Contains(TEXT("..")) || !IsUnderAssetContentRoot(Path))
	{
		return FormatAsyncError(ErrorLabel::InvalidOutputPath, FString::Printf(
			TEXT("The content folder '%s' for the depth asset is not a project content folder. Use a folder under /Game or under a plugin's content folder, and pass it as Options.DepthAssetPackagePath."),
			*InPackagePath));
	}

	// A UEFN project narrows writability further (for example to the plugins of the open project); a no-op when
	// nothing has populated the filter.
	if (!IAssetTools::Get().AllPassWritableFolderFilter({ Path }))
	{
		return FormatAsyncError(ErrorLabel::InvalidOutputPath, FString::Printf(
			TEXT("The content folder '%s' for the depth asset is read-only in this project. Pass a writable folder as Options.DepthAssetPackagePath."),
			*InPackagePath));
	}

	return {};
}

TOptional<FString> ValidateAgainstService(const UFootageCaptureData* InCaptureData, const FDepthGenerationParameters& InParameters)
{
	if (TValueOrError<void, FDepthGenerationError> Request = ValidateRequest(InCaptureData, InParameters); Request.HasError())
	{
		return ClassifyError(Request.GetError());
	}

	return {};
}

FString ClassifyError(const FDepthGenerationError& InError)
{
	using namespace Private;

	const TCHAR* Label = ErrorLabel::PipelineFailed;

	// Appended where the service names a fault but no next move: it writes for a person watching a dialog.
	const TCHAR* Recovery = nullptr;

	switch (InError.Code)
	{
	case EDepthGenerationErrorCode::DepthProcessingUnavailable:
		Label = ErrorLabel::FaceTrackerPluginMissing;
		Recovery = TEXT("Ask the user to enable the plugin and restart the editor; do not retry until then.");
		break;

	case EDepthGenerationErrorCode::InvalidFootage:
		Label = ErrorLabel::NotStereoFootage;
		Recovery = TEXT("Fix the capture's camera views; do not retry unchanged.");
		break;

	case EDepthGenerationErrorCode::InvalidCalibration:
		// GenerateFootageDepth resolves the calibration before dispatch, so the remaining cause is a non-stereo one.
		Label = ErrorLabel::CalibrationNotStereo;
		Recovery = TEXT("Depth needs a stereo calibration describing at least two cameras. Ask the user for a different calibration asset; do not choose a replacement yourself.");
		break;

	case EDepthGenerationErrorCode::InvalidParameters:
		Label = ErrorLabel::InvalidOptions;
		break;

	case EDepthGenerationErrorCode::AssetCreationFailed:
		Label = ErrorLabel::AssetCreationFailed;
		Recovery = TEXT("The depth frames were deleted, but a partially created depth asset may remain in the target content folder. The capture was not modified. Check the folder is writable and not locked in source control, then retry once.");
		break;

	case EDepthGenerationErrorCode::Canceled:
		Label = ErrorLabel::Canceled;
		Recovery = TEXT("Depth generation was canceled before it finished; incomplete depth frames were cleaned up and the capture is unchanged. Do not retry unless the user asks.");
		break;

	case EDepthGenerationErrorCode::PipelineFailed:
	default:
		Recovery = TEXT("An unchanged retry will fail; report the reason to the user.");
		break;
	}

	FString Message = InError.Message.IsEmpty() ? FString(TEXT("Depth generation failed.")) : InError.Message.TrimEnd();
	if (Recovery && !Message.EndsWith(TEXT(".")))
	{
		Message += TEXT(".");
	}
	return FormatAsyncError(Label, Recovery ? FString::Printf(TEXT("%s %s"), *Message, Recovery) : Message);
}

bool TryBeginGeneration(const FSoftObjectPath& InCapturePath)
{
	FScopeLock Lock(&Private::InFlightCaptureLock);

	if (Private::InFlightCaptures.Contains(InCapturePath))
	{
		return false;
	}

	Private::InFlightCaptures.Add(InCapturePath);
	return true;
}

void EndGeneration(const FSoftObjectPath& InCapturePath)
{
	FScopeLock Lock(&Private::InFlightCaptureLock);
	Private::InFlightCaptures.Remove(InCapturePath);
}

FString MakeGenerationInProgressError(const FString& InCaptureName)
{
	return Private::FormatAsyncError(ErrorLabel::GenerationInProgress, FString::Printf(
		TEXT("Depth generation is already running for the capture '%s'. Nothing was started. Wait for the pending call to resolve rather than dispatching again."),
		*InCaptureName));
}

bool SaveCreatedAssets(const FSoftObjectPath& InDepthImageSequence, const FSoftObjectPath& InDepthCalibration, const FSoftObjectPath& InCaptureData)
{
	if (IsInGameThread())
	{
		return Private::SaveCreatedAssets_GameThread(InDepthImageSequence, InDepthCalibration, InCaptureData);
	}

	// Paths, not pointers: the task may run after this call has given up waiting and the caller has released the objects.
	TFuture<bool> Saved = Async(EAsyncExecution::TaskGraphMainThread, [InDepthImageSequence, InDepthCalibration, InCaptureData]()
	{
		return Private::SaveCreatedAssets_GameThread(InDepthImageSequence, InDepthCalibration, InCaptureData);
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

FCaptureProgressNotifier::FFormatConfig MakeProgressToastFormat()
{
	FCaptureProgressNotifier::FFormatConfig FormatConfig;
	FormatConfig.StartingSubText = LOCTEXT("DepthStarting", "Starting...");
	FormatConfig.ProgressRatioFormat = LOCTEXT("DepthProgressRatioFmt", "Processed {0} / {1} frames...");
	FormatConfig.ProgressFormat = LOCTEXT("DepthProgressFmt", "Processed {0} frames...");
	FormatConfig.ElapsedFormat = LOCTEXT("DepthElapsedFmt", "{0} frames in {1}s.");
	FormatConfig.AbandonedText = LOCTEXT("DepthAbandoned", "Depth generation ended without reporting a result.");
	return FormatConfig;
}

} // namespace UE::MetaHuman::DepthGeneration

#undef LOCTEXT_NAMESPACE
