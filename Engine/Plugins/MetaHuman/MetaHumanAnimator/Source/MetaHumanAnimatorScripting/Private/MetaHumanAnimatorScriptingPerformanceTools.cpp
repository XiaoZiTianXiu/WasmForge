// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanAnimatorScriptingSubsystem.h"

#include "MetaHumanAnimatorScriptingPerformanceInternal.h"
#include "MetaHumanAnimatorScriptingPerformanceAsyncResult.h"
#include "MetaHumanAnimatorScriptingUtils.h"
#include "Utils/MetaHumanPerformanceNotifier.h"

#include "Animation/Skeleton.h"
#include "AsyncFunctionResult/AsyncFunctionResultUtils.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "CameraCalibration.h"
#include "CaptureData.h"
#include "Engine/SkeletalMesh.h"
#include "FrameAnimationData.h"
#include "MetaHumanPerformance.h"
#include "MetaHumanPerformanceExportUtils.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Sound/SoundWave.h"
#include "UObject/Package.h"
#include "ImgMediaSource.h"

#include "ImageSequenceUtils.h"
#include "AssetToolsModule.h"

#include "MetaHumanIdentity.h"
#include "MetaHumanIdentityParts.h"
#include "MetaHumanFaceContourTrackerAsset.h"
#include "MetaHumanFaceAnimationSolver.h"
#include "ObjectTools.h"
#include "ToolsetRegistry/ToolsetLibrary.h"


namespace UE::MetaHumanAnimatorScripting::Private
{

/**
 * The camera name that selects view InViewIndex of InFootage's image sequences, as the Performance resolves its Camera
 * with UFootageCaptureData::GetViewIndexByCameraName; empty when no name does. PopulateCameraNames lists the names in
 * calibration order, which is not necessarily the order of the image sequences: GetViewIndexByCameraName matches a
 * sequence's CameraId metadata first.
 */
/** Whether InFootage has the audio track an Audio solve uses, its first, and the track is valid. */
static bool HasUsableAudioTrack(const UFootageCaptureData* InFootage)
{
    return IsValid(InFootage) && InFootage->AudioTracks.IsValidIndex(0) && IsValid(InFootage->AudioTracks[0]);
}

static FString FindCameraNameForView(UFootageCaptureData* InFootage, int32 InViewIndex)
{
    FString Camera;
    TArray<TSharedPtr<FString>> CameraNames;
    UFootageCaptureData::PopulateCameraNames(InFootage, Camera, CameraNames);
    for (const TSharedPtr<FString>& CameraName : CameraNames)
    {
        if (CameraName.IsValid() && InFootage->GetViewIndexByCameraName(*CameraName) == InViewIndex)
        {
            return *CameraName;
        }
    }
    return FString();
}

/** A call that failed before starting any work, with the classified error MakePerformanceError composes. */
static UMetaHumanPerformanceProcessingAsyncResult* MakePerformanceErrorResult(EMetaHumanPerformanceErrorCode InErrorCode, const FString& InDetail, const FString& InNextAction, const FString& InFieldName = FString())
{
    return UE::AsyncFunctionResult::MakeErrorResult<UMetaHumanPerformanceProcessingAsyncResult>(MakePerformanceError(InErrorCode, InDetail, InNextAction, InFieldName));
}

/**
 * Sets OutError to an InvalidInput error when the user could not see, or edit if bInForWrite, InAsset, as the permission
 * lists of a project such as UEFN allow. A null InAsset is left to the caller's own checks. Returns whether it did.
 */
static bool IsAssetInaccessible(const UObject* InAsset, const TCHAR* InArgument, bool bInForWrite, FString& OutError)
{
    const FString AccessError = GetAssetAccessError(InAsset, bInForWrite);
    if (AccessError.IsEmpty())
    {
        return false;
    }
    OutError = MakePerformanceError(EMetaHumanPerformanceErrorCode::InvalidInput, FString::Printf(TEXT("%s: %s"), InArgument, *AccessError),
        TEXT("Use an asset the user can access, or ask the user which asset to use."));
    return true;
}
static void SetInspectionError(FMetaHumanPerformanceFootageInspection& Inspection, EMetaHumanPerformanceErrorCode Code, const TCHAR* Message, const TCHAR* NextAction)
{
    Inspection.ErrorCode = Code;
    Inspection.ErrorMessage = Message;
    Inspection.NextAction = NextAction;
}

static FFrameRange MakeFrameRange(const TRange<FFrameNumber>& InRange)
{
    FFrameRange Result;
    if (InRange.HasLowerBound())
    {
        Result.StartFrame = InRange.GetLowerBoundValue().Value;
    }
    if (InRange.HasUpperBound())
    {
        Result.EndFrame = InRange.GetUpperBoundValue().Value;
    }
    return Result;
}

static bool ResolveFootageSourceFrameRange(
    const UFootageCaptureData* Footage,
    EDataInputType InputType,
    int32 CameraIndex,
    FFrameRange& OutRange)
{
    if (!IsValid(Footage))
    {
        return false;
    }

    FFrameRate TargetRate;
    if (InputType == EDataInputType::Audio)
    {
        TargetRate = Footage->GetEffectiveAudioTimecodeRate();
    }
    else if (Footage->ImageSequences.IsValidIndex(CameraIndex))
    {
        TargetRate = Footage->GetEffectiveImageTimecodeRate(CameraIndex);
    }
    else if (Footage->ImageSequences.IsValidIndex(0))
    {
        TargetRate = Footage->GetEffectiveImageTimecodeRate(0);
    }

    if (!TargetRate.IsValid())
    {
        return false;
    }

    TMap<TWeakObjectPtr<UObject>, TRange<FFrameNumber>> MediaRanges;
    TRange<FFrameNumber> ProcessingRange;
    TRange<FFrameNumber> MaximumRange;
    Footage->GetFrameRanges(TargetRate, ETimecodeAlignment::Relative, true, MediaRanges, ProcessingRange, MaximumRange);
    if (!ProcessingRange.HasLowerBound() || !ProcessingRange.HasUpperBound())
    {
        return false;
    }

    OutRange = MakeFrameRange(ProcessingRange);
    return true;
}

static bool ValidateExcludedFrameRanges(
    const TArray<FFrameRange>& ExcludedFrameRanges,
    const FFrameRange& EffectiveProcessingRange,
    FString& OutErrorMessage)
{
    if (ExcludedFrameRanges.IsEmpty())
    {
        return true;
    }

    const int32 ProcessingStartFrame = EffectiveProcessingRange.StartFrame;
    const int32 ProcessingEndFrame = EffectiveProcessingRange.EndFrame;
    if (ProcessingStartFrame < 0 || ProcessingEndFrame <= ProcessingStartFrame)
    {
        OutErrorMessage = TEXT("The effective processing/source range is unavailable or invalid.");
        return false;
    }

    for (int32 Index = 0; Index < ExcludedFrameRanges.Num(); ++Index)
    {
        const FFrameRange& ExcludedRange = ExcludedFrameRanges[Index];
        if (ExcludedRange.StartFrame < 0
            || ExcludedRange.EndFrame < ExcludedRange.StartFrame
            || ExcludedRange.StartFrame < ProcessingStartFrame
            || ExcludedRange.EndFrame >= ProcessingEndFrame)
        {
            OutErrorMessage = FString::Printf(
                TEXT("ExcludedFrameRanges[%d] must be an inclusive range within the half-open processing/source range [%d, %d)."),
                Index,
                ProcessingStartFrame,
                ProcessingEndFrame);
            return false;
        }

        for (int32 PreviousIndex = 0; PreviousIndex < Index; ++PreviousIndex)
        {
            const FFrameRange& PreviousRange = ExcludedFrameRanges[PreviousIndex];
            if (ExcludedRange.StartFrame <= PreviousRange.EndFrame
                && PreviousRange.StartFrame <= ExcludedRange.EndFrame)
            {
                OutErrorMessage = FString::Printf(
                    TEXT("ExcludedFrameRanges[%d] overlaps ExcludedFrameRanges[%d]."),
                    Index,
                    PreviousIndex);
                return false;
            }
        }
    }

    return true;
}

/** The InvalidParams error for a Tracker or Solver override a depth solve cannot use; empty when there is none. */
static FString ValidateDepthOverrides(
    const FMetaHumanPerformanceParams& Params,
    EDataInputType ResolvedType)
{
    if (ResolvedType == EDataInputType::DepthFootage)
    {
        if (IsValid(Params.Tracker))
        {
            if (Params.Tracker->IsLoadingTrackers())
            {
                return MakePerformanceError(EMetaHumanPerformanceErrorCode::InvalidParams,
                    TEXT("The supplied Tracker override is currently loading its neural network models."),
                    TEXT("Wait for the tracker asset to finish loading, then retry."),
                    TEXT("Tracker"));
            }
            if (!Params.Tracker->CanProcess())
            {
                return MakePerformanceError(EMetaHumanPerformanceErrorCode::InvalidParams,
                    TEXT("The supplied Tracker override is misconfigured or has missing model data."),
                    TEXT("Ensure all required models in the Tracker asset are assigned and valid."),
                    TEXT("Tracker"));
            }
        }

        if (IsValid(Params.Solver) && !Params.Solver->CanProcess())
        {
            return MakePerformanceError(EMetaHumanPerformanceErrorCode::InvalidParams,
                TEXT("The supplied Solver override is misconfigured (DeviceConfig override enabled with no valid config)."),
                TEXT("Ensure DeviceConfig is assigned on the Solver asset, or disable the config override."),
                TEXT("Solver"));
        }
    }

    return FString();
}

static bool DoesPerformanceAssetExist(const FString& InPackagePath, const FString& InAssetName)
{
    IAssetRegistry& AssetRegistry = FModuleManager::GetModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();

    const FString ObjectPathToCheck = InPackagePath / (InAssetName + FString(TEXT(".")) + InAssetName);
    const FAssetData AssetData = AssetRegistry.GetAssetByObjectPath(FSoftObjectPath(ObjectPathToCheck));

    return AssetData.IsValid();
}

static void DeleteCreatedPerformanceAsset(const FString& InAssetPath)
{
    IAssetRegistry& AssetRegistry = FModuleManager::GetModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
    const FAssetData AssetData = AssetRegistry.GetAssetByObjectPath(FSoftObjectPath(InAssetPath));

    if (AssetData.IsValid())
    {
        ObjectTools::DeleteAssets({ AssetData }, false);
    }
}

static UMetaHumanPerformance* CreatePerformanceAsset(const FString& InPackagePath, const FString& InAssetName, FString& OutAssetPath)
{
    IAssetTools& AssetTools = FModuleManager::GetModuleChecked<FAssetToolsModule>(TEXT("AssetTools")).Get();

    UMetaHumanPerformance* Performance = Cast<UMetaHumanPerformance>(AssetTools.CreateAsset(InAssetName, InPackagePath, UMetaHumanPerformance::StaticClass(), nullptr));
    if (IsValid(Performance))
    {
        OutAssetPath = InPackagePath / (InAssetName + FString(TEXT(".")) + InAssetName);
    }

    return Performance;
}

static bool ContainsOption(const TArray<EMetaHumanPerformanceSolveOption>& Options, EMetaHumanPerformanceSolveOption Option)
{
    return Options.Contains(Option);
}

static bool ContainsOption(const TArray<EMetaHumanPerformanceAudioSolveOption>& Options, EMetaHumanPerformanceAudioSolveOption Option)
{
    return Options.Contains(Option);
}

static bool HasConflictingOptions(const FMetaHumanPerformanceParams& Params)
{
    for (const EMetaHumanPerformanceSolveOption Option : Params.EnableOptions)
    {
        if (ContainsOption(Params.DisableOptions, Option))
        {
            return true;
        }
    }

    return false;
}

static bool HasConflictingOptions(const FMetaHumanPerformanceAudioParams& Params)
{
    for (const EMetaHumanPerformanceAudioSolveOption Option : Params.EnableOptions)
    {
        if (ContainsOption(Params.DisableOptions, Option))
        {
            return true;
        }
    }

    return false;
}

static bool ResolveOption(const FMetaHumanPerformanceParams& Params, EMetaHumanPerformanceSolveOption Option, bool bBaseline)
{
    if (ContainsOption(Params.EnableOptions, Option))
    {
        return true;
    }

    if (ContainsOption(Params.DisableOptions, Option))
    {
        return false;
    }

    return bBaseline;
}

static bool ResolveOption(const FMetaHumanPerformanceAudioParams& Params, EMetaHumanPerformanceAudioSolveOption Option, bool bBaseline)
{
    if (ContainsOption(Params.EnableOptions, Option))
    {
        return true;
    }

    if (ContainsOption(Params.DisableOptions, Option))
    {
        return false;
    }

    return bBaseline;
}

static void ApplySolveOptions(UMetaHumanPerformance* Performance, const FMetaHumanPerformanceParams& Params, bool bUseExistingBaseline)
{
    const bool bBodyTrackingBaseline = bUseExistingBaseline ? Performance->bBodyTracking : false;
    const bool bFaceTrackingBaseline = bUseExistingBaseline ? Performance->bFaceTracking : true;
    // Every *Baseline local below is positive-sense ("is this feature on"), while several of the asset fields they
    // read are negative-sense (bSkip*), so those locals negate at the point of read.
    const bool bPreviewBaseline = bUseExistingBaseline ? !Performance->bSkipPreview : true;
    const bool bFilteringBaseline = bUseExistingBaseline ? !Performance->bSkipFiltering : true;
    const bool bTongueSolveBaseline = bUseExistingBaseline ? !Performance->bSkipTongueSolve : true;
    const bool bPerVertexSolveBaseline = bUseExistingBaseline ? !Performance->bSkipPerVertexSolve : false;
    const bool bRealtimeAudioBaseline = bUseExistingBaseline ? Performance->bRealtimeAudio : false;
    const bool bDownmixBaseline = bUseExistingBaseline ? Performance->bDownmixChannels : true;
    const bool bGenerateBlinksBaseline = bUseExistingBaseline ? Performance->bGenerateBlinks : true;
    const bool bDiagnosticsBaseline = bUseExistingBaseline ? !Performance->bSkipDiagnostics : true;

    // SetBodyTracking re-derives MonocularAnimationPipelineModels from the body tracking state, so it is only called
    // on a real change: otherwise it would replace any user-assigned mono face models with the defaults.
    const bool bBodyTracking = ResolveOption(Params, EMetaHumanPerformanceSolveOption::BodyTracking, bBodyTrackingBaseline);
    if (bBodyTracking != Performance->bBodyTracking)
    {
        Performance->SetBodyTracking(bBodyTracking);
    }
    Performance->bFaceTracking = ResolveOption(Params, EMetaHumanPerformanceSolveOption::FaceTracking, bFaceTrackingBaseline);
    Performance->bSkipPreview = !ResolveOption(Params, EMetaHumanPerformanceSolveOption::Preview, bPreviewBaseline);
    Performance->bSkipFiltering = !ResolveOption(Params, EMetaHumanPerformanceSolveOption::Filtering, bFilteringBaseline);
    Performance->bSkipTongueSolve = !ResolveOption(Params, EMetaHumanPerformanceSolveOption::TongueSolve, bTongueSolveBaseline);
    Performance->bSkipPerVertexSolve = !ResolveOption(Params, EMetaHumanPerformanceSolveOption::PerVertexSolve, bPerVertexSolveBaseline);
    Performance->bRealtimeAudio = ResolveOption(Params, EMetaHumanPerformanceSolveOption::RealtimeAudio, bRealtimeAudioBaseline);
    Performance->bDownmixChannels = ResolveOption(Params, EMetaHumanPerformanceSolveOption::DownmixChannels, bDownmixBaseline);
    Performance->bGenerateBlinks = ResolveOption(Params, EMetaHumanPerformanceSolveOption::GenerateBlinks, bGenerateBlinksBaseline);
    Performance->bSkipDiagnostics = !ResolveOption(Params, EMetaHumanPerformanceSolveOption::Diagnostics, bDiagnosticsBaseline);
}

}

FMetaHumanPerformanceFootageInspection UMetaHumanAnimatorScriptingSubsystem::InspectFootageForPerformance(UFootageCaptureData* Footage)
{
    FMetaHumanPerformanceFootageInspection Inspection;
    if (!IsValid(Footage))
    {
        UE::MetaHumanAnimatorScripting::Private::SetInspectionError(Inspection, EMetaHumanPerformanceErrorCode::InvalidInput, TEXT("[InvalidInput] Footage is null or invalid."), TEXT("Pass a valid UFootageCaptureData asset."));
        return Inspection;
    }
    const FString FootageAccessError = UE::MetaHumanAnimatorScripting::Private::GetAssetAccessError(Footage, false);
    if (!FootageAccessError.IsEmpty())
    {
        UE::MetaHumanAnimatorScripting::Private::SetInspectionError(Inspection, EMetaHumanPerformanceErrorCode::InvalidInput, *FString::Printf(TEXT("[InvalidInput] Footage: %s"), *FootageAccessError), TEXT("Use an asset the user can access, or ask the user which asset to use."));
        return Inspection;
    }

    Inspection.DepthSequenceCount = Footage->DepthSequences.Num();
    Inspection.bHasAudio = UE::MetaHumanAnimatorScripting::Private::HasUsableAudioTrack(Footage);

    // Only the first calibration is examined, matching the calibration every other fact in this inspection
    // is derived from (PopulateCameraNames below also reads CameraCalibrations[0] alone). Scanning the whole
    // array could declare a depth camera that the calibration actually consumed does not contain.
    if (Footage->CameraCalibrations.IsValidIndex(0) && IsValid(Footage->CameraCalibrations[0]))
    {
        for (const FExtendedLensFile& LensFile : Footage->CameraCalibrations[0]->CameraCalibrations)
        {
            if (LensFile.IsDepthCamera)
            {
                Inspection.bCalibrationDeclaresDepthCamera = true;
                break;
            }
        }
    }

    Inspection.bDepthSolveAvailable = UE::MetaHumanAnimatorScripting::Private::IsDepthSolveAvailable();
    Inspection.bBodySolveAvailable = UE::MetaHumanAnimatorScripting::Private::IsBodySolveAvailable();
    Inspection.bFaceSolveAvailable = true; // Always true: the mono face solve has no plugin/modular-feature gate.

    for (int32 ViewIndex = 0; ViewIndex < Footage->ImageSequences.Num(); ++ViewIndex)
    {
        if (!IsValid(Footage->ImageSequences[ViewIndex]))
        {
            UE::MetaHumanAnimatorScripting::Private::SetInspectionError(
                Inspection,
                EMetaHumanPerformanceErrorCode::InvalidInput,
                TEXT("[InvalidInput] The footage contains a null or invalid image sequence."),
                TEXT("Provide footage with a valid image sequence for every source view."));
            return Inspection;
        }

        FMetaHumanPerformanceViewFacts& View = Inspection.Views.AddDefaulted_GetRef();
        View.Index = ViewIndex;

        // An unresolvable name, for example when the calibration failed to load, is reported as the documented empty
        // sentinel rather than failing the whole inspection, because every other fact about the view is still valid.
        View.Name = UE::MetaHumanAnimatorScripting::Private::FindCameraNameForView(Footage, ViewIndex);

        View.SourcePath = Footage->ImageSequences[ViewIndex]->GetFullPath();

        FIntVector2 Dimensions;
        int32 Count = 0;
        FImageSequenceUtils::GetImageSequenceInfoFromAsset(Footage->ImageSequences[ViewIndex], Dimensions, Count);
        View.Width = Dimensions.X;
        View.Height = Dimensions.Y;
        View.FrameRate = Footage->GetEffectiveImageTimecodeRate(ViewIndex);
        View.StartTimecode = Footage->GetEffectiveImageTimecode(ViewIndex);
    }

    if (!Inspection.Views.IsEmpty() && Inspection.Views[0].FrameRate.IsValid())
    {
        TMap<TWeakObjectPtr<UObject>, TRange<FFrameNumber>> MediaRanges;
        TRange<FFrameNumber> ProcessingRange;
        TRange<FFrameNumber> MaximumRange;
        Footage->GetFrameRanges(Inspection.Views[0].FrameRate, ETimecodeAlignment::Relative, true, MediaRanges, ProcessingRange, MaximumRange);
        if (ProcessingRange.HasLowerBound() && ProcessingRange.HasUpperBound())
        {
            Inspection.FrameRange = UE::MetaHumanAnimatorScripting::Private::MakeFrameRange(ProcessingRange);
            // GetFrameRanges returns a half-open TRange, so the count is the plain difference. Adding one here
            // reported a frame that does not exist and disagreed with the size UMetaHumanPerformance allocates
            // for AnimationData (ResetOutput uses Upper - Lower).
            Inspection.FrameCount = Inspection.FrameRange.EndFrame - Inspection.FrameRange.StartFrame;
        }
    }

    return Inspection;
}

UMetaHumanPerformanceProcessingAsyncResult* UMetaHumanAnimatorScriptingSubsystem::GenerateAnimationFromFootage(UFootageCaptureData* Footage, FMetaHumanPerformanceParams Params, FMetaHumanAnimatorOutputLocation OutputLocation)
{
    if (!IsValid(Footage))
    {
        return UE::MetaHumanAnimatorScripting::Private::MakePerformanceErrorResult(EMetaHumanPerformanceErrorCode::InvalidInput, TEXT("Footage is null or invalid."), TEXT("Pass a valid UFootageCaptureData asset."));
    }
    FString AccessError;
    if (UE::MetaHumanAnimatorScripting::Private::IsAssetInaccessible(Footage, TEXT("Footage"), false, AccessError)
        || UE::MetaHumanAnimatorScripting::Private::IsAssetInaccessible(Params.Identity, TEXT("Params.Identity"), false, AccessError)
        || UE::MetaHumanAnimatorScripting::Private::IsAssetInaccessible(Params.Tracker, TEXT("Params.Tracker"), false, AccessError)
        || UE::MetaHumanAnimatorScripting::Private::IsAssetInaccessible(Params.Solver, TEXT("Params.Solver"), false, AccessError))
    {
        return UE::AsyncFunctionResult::MakeErrorResult<UMetaHumanPerformanceProcessingAsyncResult>(AccessError);
    }

    if (UE::MetaHumanAnimatorScripting::Private::HasConflictingOptions(Params))
    {
        return UE::MetaHumanAnimatorScripting::Private::MakePerformanceErrorResult(EMetaHumanPerformanceErrorCode::InvalidParams, TEXT("The same solve option appears in both EnableOptions and DisableOptions."), TEXT("Remove the option from one of the two lists."), TEXT("SolveOptions"));
    }

    const bool bDepthSolveAvailable = UE::MetaHumanAnimatorScripting::Private::IsDepthSolveAvailable();
    const bool bBodySolveAvailable = UE::MetaHumanAnimatorScripting::Private::IsBodySolveAvailable();

    EDataInputType ResolvedType = EDataInputType::MonoFootage;
    if (Params.InputType == EMetaHumanPerformanceInputType::Audio)
    {
        ResolvedType = EDataInputType::Audio;
    }
    else if (Params.InputType == EMetaHumanPerformanceInputType::DepthFootage)
    {
        ResolvedType = EDataInputType::DepthFootage;
        if (!bDepthSolveAvailable)
        {
            return UE::MetaHumanAnimatorScripting::Private::MakePerformanceErrorResult(EMetaHumanPerformanceErrorCode::DepthSolveUnavailable, TEXT("Depth solving capability is unavailable."), TEXT("Enable the depth capability or select MonoFootage or Audio."));
        }

        if (Footage->DepthSequences.IsEmpty())
        {
            return UE::MetaHumanAnimatorScripting::Private::MakePerformanceErrorResult(EMetaHumanPerformanceErrorCode::InputUnavailable, TEXT("DepthFootage requires at least one depth sequence (such as an iPhone TrueDepth or stereo depth stream)."), TEXT("Provide footage with at least one depth sequence, or select MonoFootage or Audio."));
        }

    }
    else if (Params.InputType == EMetaHumanPerformanceInputType::Unknown)
    {
        return UE::MetaHumanAnimatorScripting::Private::MakePerformanceErrorResult(EMetaHumanPerformanceErrorCode::InvalidParams, TEXT("Model failed to determine the input type."), TEXT("Select a concrete InputType from InspectFootageForPerformance before calling."), TEXT("InputType"));
    }

    if (ResolvedType == EDataInputType::DepthFootage && !IsValid(Params.Identity))
    {
        return UE::MetaHumanAnimatorScripting::Private::MakePerformanceErrorResult(EMetaHumanPerformanceErrorCode::MissingIdentity, TEXT("DepthFootage requires a valid MetaHuman Identity."), TEXT("Provide Identity or choose MonoFootage or Audio."));
    }
    const bool bUsesFootageView = ResolvedType == EDataInputType::MonoFootage || ResolvedType == EDataInputType::DepthFootage;
    if (bUsesFootageView
        && Params.CameraIndex == INDEX_NONE
        && Footage->ImageSequences.Num() == 1)
    {
        Params.CameraIndex = 0;
    }
    if (bUsesFootageView
        && !Footage->ImageSequences.IsValidIndex(Params.CameraIndex))
    {
        return UE::MetaHumanAnimatorScripting::Private::MakePerformanceErrorResult(
            EMetaHumanPerformanceErrorCode::InvalidCameraIndex,
            TEXT("CameraIndex must select one of the supplied footage views; it may be omitted only when exactly one view is supplied."),
            TEXT("Use the index from the Views array returned by InspectFootageForPerformance, or omit CameraIndex for single-view footage."));
    }
    // An Audio solve is driven entirely by a sound wave rather than by the image sequences, so it needs the
    // footage's embedded track. Without one there is nothing to wire into Performance->Audio below, and
    // UMetaHumanPerformance::CanProcess would later refuse the asset after it had already been created.
    if (ResolvedType == EDataInputType::Audio && !UE::MetaHumanAnimatorScripting::Private::HasUsableAudioTrack(Footage))
    {
        return UE::MetaHumanAnimatorScripting::Private::MakePerformanceErrorResult(EMetaHumanPerformanceErrorCode::InputUnavailable,
            TEXT("Audio solving is driven by an audio track and the supplied footage has none."),
            TEXT("Choose MonoFootage or DepthFootage, or supply footage whose bHasAudio inspection fact is true."));
    }
    // The channel bound comes from the footage's first embedded track for every input type this verb supports:
    // an Audio solve is wired to that track below, and a footage solve feeds the same track to the tongue solve
    // (UMetaHumanPerformance::AddSpeechToAnimSolveToPipeline forwards AudioChannelIndex in both cases).
    if (Params.AudioChannelIndex != INDEX_NONE)
    {
        const USoundWave* AudioSource = Footage->AudioTracks.IsValidIndex(0) ? Footage->AudioTracks[0].Get() : nullptr;
        if (AudioSource == nullptr)
        {
            return UE::MetaHumanAnimatorScripting::Private::MakePerformanceErrorResult(EMetaHumanPerformanceErrorCode::InvalidAudioChannelIndex,
                TEXT("AudioChannelIndex was supplied but the footage has no audio track to select a channel from."),
                TEXT("Omit AudioChannelIndex, or supply footage whose bHasAudio inspection fact is true."));
        }
        if (Params.AudioChannelIndex < 0 || Params.AudioChannelIndex >= AudioSource->NumChannels)
        {
            return UE::MetaHumanAnimatorScripting::Private::MakePerformanceErrorResult(EMetaHumanPerformanceErrorCode::InvalidAudioChannelIndex,
                FString::Printf(TEXT("AudioChannelIndex %d is outside the source audio's channel range [0, %d]."), Params.AudioChannelIndex, AudioSource->NumChannels - 1),
                TEXT("Choose a channel index within that range, or omit AudioChannelIndex to use the default channel handling."));
        }
    }
    // The range is half-open, so EndFrame == StartFrame selects no frames at all. Rejecting it here keeps a
    // zero-filled {0,0} from reaching StartPipeline, which would otherwise report the empty selection as an
    // opaque EStartPipelineErrorType::NoFrames long after the asset has been configured.
    const bool bHasProcessingFrameRange = Params.ProcessingFrameRange.StartFrame != -1 || Params.ProcessingFrameRange.EndFrame != -1;
    if (bHasProcessingFrameRange
        && (Params.ProcessingFrameRange.StartFrame < 0
            || Params.ProcessingFrameRange.EndFrame <= Params.ProcessingFrameRange.StartFrame))
    {
        return UE::MetaHumanAnimatorScripting::Private::MakePerformanceErrorResult(EMetaHumanPerformanceErrorCode::InvalidFrameRange,
            TEXT("ProcessingFrameRange bounds are half-open [StartFrame, EndFrame): StartFrame must be non-negative and EndFrame strictly greater than StartFrame. An empty range such as {0,0} processes no frames."),
            TEXT("Omit the range (leave the default {-1,-1}) to process the full source range."));
    }
    FFrameRange EffectiveProcessingRange;
    if (bHasProcessingFrameRange)
    {
        EffectiveProcessingRange = Params.ProcessingFrameRange;
    }
    else if (!UE::MetaHumanAnimatorScripting::Private::ResolveFootageSourceFrameRange(Footage, ResolvedType, Params.CameraIndex, EffectiveProcessingRange))
    {
        if (!Params.ExcludedFrameRanges.IsEmpty())
        {
            return UE::MetaHumanAnimatorScripting::Private::MakePerformanceErrorResult(EMetaHumanPerformanceErrorCode::InvalidParams,
                TEXT("The effective processing/source range could not be resolved."),
                TEXT("Provide a valid source frame range before supplying ExcludedFrameRanges."),
                TEXT("ExcludedFrameRanges"));
        }
    }

    FString ExcludedFrameRangesError;
    if (!UE::MetaHumanAnimatorScripting::Private::ValidateExcludedFrameRanges(
            Params.ExcludedFrameRanges,
            EffectiveProcessingRange,
            ExcludedFrameRangesError))
    {
        return UE::MetaHumanAnimatorScripting::Private::MakePerformanceErrorResult(
            EMetaHumanPerformanceErrorCode::InvalidParams,
            ExcludedFrameRangesError,
            TEXT("Correct ExcludedFrameRanges so every inclusive range is valid, inside the effective processing/source range, and non-overlapping."),
            TEXT("ExcludedFrameRanges"));
    }

    if (UE::MetaHumanAnimatorScripting::Private::ContainsOption(Params.EnableOptions, EMetaHumanPerformanceSolveOption::BodyTracking) && !bBodySolveAvailable)
    {
        return UE::MetaHumanAnimatorScripting::Private::MakePerformanceErrorResult(EMetaHumanPerformanceErrorCode::BodySolveUnavailable, TEXT("Body tracking was requested but the body tracker capability is unavailable."), TEXT("Do not request BodyTracking, or install the body tracker capability."));
    }

    FString AssetPath = OutputLocation.PackagePath.TrimStartAndEnd();
    if (AssetPath.IsEmpty())
    {
        if (IsValid(Footage) && Footage->GetOutermost() != nullptr)
        {
            AssetPath = FPackageName::GetLongPackagePath(Footage->GetOutermost()->GetName());
        }

        if (AssetPath.IsEmpty() || !FPackageName::IsValidLongPackageName(AssetPath / TEXT("Probe"), false) || !UToolsetLibrary::ValidateAssetPath(AssetPath))
        {
            return UE::MetaHumanAnimatorScripting::Private::MakePerformanceErrorResult(EMetaHumanPerformanceErrorCode::InvalidParams,
                TEXT("The source footage has no valid content folder, so no Performance asset can be created beside it."),
                TEXT("Pass a valid mounted content folder for OutputLocation.PackagePath, or ask the user which folder they want; do not guess one."),
                TEXT("PackagePath"));
        }
    }
    else
    {
        // A trailing slash is tolerated because composing a folder path naturally produces one. Anything else that
        // fails validation is still reported, so a typo cannot silently redirect the asset to an unexpected folder.
        while (AssetPath.EndsWith(TEXT("/")))
        {
            AssetPath.LeftChopInline(1);
        }
    }

    const FString AssetName = OutputLocation.AssetName.TrimStartAndEnd().IsEmpty() ? (TEXT("PERF_") + Footage->GetName()) : OutputLocation.AssetName.TrimStartAndEnd();

    FText ValidationReason;
    if (!FName::IsValidXName(AssetName, FString(INVALID_OBJECTNAME_CHARACTERS), &ValidationReason))
    {
        return UE::MetaHumanAnimatorScripting::Private::MakePerformanceErrorResult(EMetaHumanPerformanceErrorCode::InvalidParams, ValidationReason.ToString(), TEXT("Choose a valid Unreal asset name."), TEXT("AssetName"));
    }
    // Validate the composed package name rather than the bare folder: IsValidLongPackageName is a package-name
    // predicate, so a folder such as /Game or /Game/Footage/ fails it even when the destination is legitimate.
    if (!FPackageName::IsValidLongPackageName(AssetPath / AssetName, false, &ValidationReason))
    {
        return UE::MetaHumanAnimatorScripting::Private::MakePerformanceErrorResult(EMetaHumanPerformanceErrorCode::InvalidParams, ValidationReason.ToString(), TEXT("Choose a valid long package path such as /Game/MetaHumanPerformance/GeneratedPerformance."), TEXT("PackagePath"));
    }

    if (!UToolsetLibrary::ValidateAssetPath(AssetPath))
    {
        return UE::MetaHumanAnimatorScripting::Private::MakePerformanceErrorResult(EMetaHumanPerformanceErrorCode::InvalidParams,
            FString::Printf(TEXT("'%s' is outside this project's valid asset roots."), *AssetPath),
            TEXT("Choose a valid long package path such as /Game/MetaHumanPerformance/GeneratedPerformance."), TEXT("PackagePath"));
    }

    if (UE::MetaHumanAnimatorScripting::Private::DoesPerformanceAssetExist(AssetPath, AssetName))
    {
        return UE::MetaHumanAnimatorScripting::Private::MakePerformanceErrorResult(EMetaHumanPerformanceErrorCode::InvalidParams,
            FString::Printf(TEXT("A Performance asset already exists at package path '%s' with asset name '%s'."), *AssetPath, *AssetName),
            TEXT("Existing assets are never overwritten; choose a different AssetName or PackagePath."),
            TEXT("AssetName"));
    }

    FString ResolvedCameraName;
    if (ResolvedType != EDataInputType::Audio)
    {
        ResolvedCameraName = UE::MetaHumanAnimatorScripting::Private::FindCameraNameForView(Footage, Params.CameraIndex);
        if (ResolvedCameraName.IsEmpty())
        {
            return UE::MetaHumanAnimatorScripting::Private::MakePerformanceErrorResult(EMetaHumanPerformanceErrorCode::InvalidCameraIndex, TEXT("CameraIndex does not identify a named footage view."), TEXT("Use an index from the Views array returned by InspectFootageForPerformance."));
        }
    }

    const FString DepthOverridesError = UE::MetaHumanAnimatorScripting::Private::ValidateDepthOverrides(Params, ResolvedType);
    if (!DepthOverridesError.IsEmpty())
    {
        return UE::AsyncFunctionResult::MakeErrorResult<UMetaHumanPerformanceProcessingAsyncResult>(DepthOverridesError);
    }

    FString PerformanceAssetPath;
    UMetaHumanPerformance* Performance = UE::MetaHumanAnimatorScripting::Private::CreatePerformanceAsset(AssetPath, AssetName, PerformanceAssetPath);
    const bool bCreatedPerformanceThisCall = IsValid(Performance);
    if (!bCreatedPerformanceThisCall)
    {
        return UE::MetaHumanAnimatorScripting::Private::MakePerformanceErrorResult(EMetaHumanPerformanceErrorCode::AssetCreationFailed,
            FString::Printf(TEXT("Could not create the MetaHuman Performance asset at package path '%s' with asset name '%s'."), *AssetPath, *AssetName),
            TEXT("Choose another valid destination or name and retry if no asset was created."));
    }

    UMetaHumanPerformanceProcessingAsyncResult* Result = NewObject<UMetaHumanPerformanceProcessingAsyncResult>();
    Result->AddToRoot();
    Result->Footage = Footage;
    Result->AttachPerformance(Performance);
    Result->Value.PerformanceAssetPath = FSoftObjectPath(PerformanceAssetPath);
    Performance->SetFootageCaptureData(Footage);
    if (ResolvedType == EDataInputType::DepthFootage)
    {
        Performance->SetIdentity(Params.Identity);
        if (IsValid(Params.Tracker))
        {
            Performance->SetDefaultTracker(Params.Tracker);
        }
        if (IsValid(Params.Solver))
        {
            Performance->SetDefaultSolver(Params.Solver);
        }
    }
    if (ResolvedType != EDataInputType::Audio)
    {
        Performance->Camera = ResolvedCameraName;
    }
    UE::MetaHumanAnimatorScripting::Private::ApplySolveOptions(Performance, Params, false);
    if (ResolvedType == EDataInputType::Audio)
    {
        // Must precede SetInputType: SetAudio only recomputes ranges when InputType is already Audio, whereas
        // SetInputType -> ApplySourceDataChange -> UpdateFrameRanges derives the entire processing range from
        // this wave. Assigning it first means that recompute sees the real audio rather than an empty range.
        Performance->SetAudio(Footage->AudioTracks[0]);
    }
    Performance->SetInputType(ResolvedType);
    if (Params.AudioChannelIndex != INDEX_NONE)
    {
        Performance->SetAudioChannelIndex(Params.AudioChannelIndex);
    }
    if (bHasProcessingFrameRange)
    {
        Performance->SetProcessingRange(Params.ProcessingFrameRange.StartFrame, Params.ProcessingFrameRange.EndFrame);
    }
    if (Params.ExcludedFrameRanges.Num() > 0)
    {
        Performance->UserExcludedFrames = Params.ExcludedFrameRanges;
    }

    Performance->SetBlockingProcessing(false);
    Result->SetStartTimeSeconds(FPlatformTime::Seconds());
#if WITH_EDITOR
    Performance->OnStageProcessingFinished().AddUObject(Result, &UMetaHumanPerformanceProcessingAsyncResult::HandleStageFinished);
    Performance->OnProcessingFinished().AddUObject(Result, &UMetaHumanPerformanceProcessingAsyncResult::HandleProcessingFinished);
#endif
    Result->AttachNotifier(FMetaHumanPerformanceNotifier::Attach(Performance));
    const EStartPipelineErrorType StartError = Performance->StartPipeline(true);

	if (StartError == EStartPipelineErrorType::None)
	{
		Result->StartNotifier();
	}
	else
	{
		Result->ResetNotifier();

		const EMetaHumanPerformanceErrorCode ErrorCode = StartError == EStartPipelineErrorType::SuspiciousFrameRate ? EMetaHumanPerformanceErrorCode::InvalidInput : EMetaHumanPerformanceErrorCode::PipelineStartFailed;
		Result->Fail(ErrorCode,
					 FString::Printf(TEXT("Performance pipeline could not start. StartPipeline returned %d."), static_cast<int32>(StartError)),
					 TEXT("Check the source footage frame rate and Params for the reported condition, then retry."));

		if (bCreatedPerformanceThisCall)
		{
			UE::MetaHumanAnimatorScripting::Private::DeleteCreatedPerformanceAsset(PerformanceAssetPath);
		}
	}

    return Result;
}

UMetaHumanPerformanceProcessingAsyncResult* UMetaHumanAnimatorScriptingSubsystem::GenerateAnimationFromAudio(
    USoundWave* Audio,
    FMetaHumanPerformanceAudioParams Params,
    FMetaHumanAnimatorOutputLocation OutputLocation)
{
    // Gate G1 (Input Validation)
    if (!IsValid(Audio))
    {
        return UE::MetaHumanAnimatorScripting::Private::MakePerformanceErrorResult(EMetaHumanPerformanceErrorCode::InvalidInput, TEXT("Audio is null or invalid."), TEXT("Pass a valid USoundWave asset."));
    }
    FString AccessError;
    if (UE::MetaHumanAnimatorScripting::Private::IsAssetInaccessible(Audio, TEXT("Audio"), false, AccessError))
    {
        return UE::AsyncFunctionResult::MakeErrorResult<UMetaHumanPerformanceProcessingAsyncResult>(AccessError);
    }

    // Gate G2 (Conflicting Options & Channel Range Check)
    if (UE::MetaHumanAnimatorScripting::Private::HasConflictingOptions(Params))
    {
        return UE::MetaHumanAnimatorScripting::Private::MakePerformanceErrorResult(EMetaHumanPerformanceErrorCode::InvalidParams,
            TEXT("The same solve option appears in both EnableOptions and DisableOptions."),
            TEXT("Remove the option from one of the two lists."),
            TEXT("SolveOptions"));
    }

    const bool bDownmix = UE::MetaHumanAnimatorScripting::Private::ResolveOption(Params, EMetaHumanPerformanceAudioSolveOption::DownmixChannels, true);
    // Validated even when downmixing: the index is persisted on the created asset and becomes live as soon as
    // downmixing is turned off later, and a negative value would wrap when stored in the asset's uint32 field.
    if (Params.AudioChannelIndex != INDEX_NONE)
    {
        if (Params.AudioChannelIndex < 0 || Params.AudioChannelIndex >= Audio->NumChannels)
        {
            return UE::MetaHumanAnimatorScripting::Private::MakePerformanceErrorResult(EMetaHumanPerformanceErrorCode::InvalidAudioChannelIndex,
                FString::Printf(TEXT("AudioChannelIndex %d is outside the source audio's channel range [0, %d]."), Params.AudioChannelIndex, Audio->NumChannels - 1),
                TEXT("Choose a channel index within that range, or omit AudioChannelIndex to use the default channel handling."));
        }
    }

    // Gate G3 (Parameter Range Check)
    if (!FMath::IsFinite(Params.MoodIntensity) || Params.MoodIntensity < 0.0f || Params.MoodIntensity > 1.0f)
    {
        return UE::MetaHumanAnimatorScripting::Private::MakePerformanceErrorResult(EMetaHumanPerformanceErrorCode::InvalidParams,
            TEXT("MoodIntensity must be in the range [0.0, 1.0]."),
            TEXT("Specify a MoodIntensity between 0.0 and 1.0."),
            TEXT("MoodIntensity"));
    }

    const bool bHasProcessingFrameRange = Params.ProcessingFrameRange.StartFrame != -1 || Params.ProcessingFrameRange.EndFrame != -1;
    if (bHasProcessingFrameRange)
    {
        if (Params.ProcessingFrameRange.StartFrame < 0 || Params.ProcessingFrameRange.EndFrame <= Params.ProcessingFrameRange.StartFrame)
        {
            return UE::MetaHumanAnimatorScripting::Private::MakePerformanceErrorResult(EMetaHumanPerformanceErrorCode::InvalidFrameRange,
                TEXT("ProcessingFrameRange bounds are half-open [StartFrame, EndFrame): StartFrame must be non-negative and EndFrame strictly greater than StartFrame. An empty range such as {0,0} processes no frames."),
                TEXT("Omit the range (leave {-1,-1}) to process the full audio duration, or supply valid half-open bounds."));
        }
    }

    // Performance uses a hard-coded 30 fps when InputType is Audio without footage (UMetaHumanPerformance::GetFrameRate).
    // UpdateFrameRanges computes ProcessingLimitFrameRange using GetAudioFrameRange(FrameRate, TimecodeAlignment, Audio, GetAudioMediaTimecode(), GetAudioMediaTimecodeRate()).
    // Replicate the exact same parameters here:
    // - Target frame rate: GetFrameRate() = 30 fps (hard-coded for audio-only).
    // - Timecode alignment: default property on UMetaHumanPerformance is ETimecodeAlignment::Relative.
    // - Audio media timecode: constructs FTimecode from Audio->TimecodeInfo.
    // - Audio media timecode rate: GetAudioMediaTimecodeRate() returns Audio->GetTimecodeInfo()->TimecodeRate if GetTimecodeInfo() is non-null, else GetFrameRate() (30 fps).
    const FFrameRate TargetFrameRate(30, 1);
    const ETimecodeAlignment Alignment = ETimecodeAlignment::Relative;

    FTimecode AudioMediaTimecode;
    const FSoundWaveTimecodeInfo TimecodeInfo = Audio->TimecodeInfo;
    const double NumSecondsSinceMidnight = TimecodeInfo.GetNumSecondsSinceMidnight();
    AudioMediaTimecode = FTimecode(NumSecondsSinceMidnight, TimecodeInfo.TimecodeRate, TimecodeInfo.bTimecodeIsDropFrame, /* InbRollover = */ true);

    FFrameRate AudioMediaTimecodeRate = TargetFrameRate;
    if (Audio->GetTimecodeInfo())
    {
        AudioMediaTimecodeRate = Audio->GetTimecodeInfo()->TimecodeRate;
    }

    const TRange<FFrameNumber> AudioRange = UFootageCaptureData::GetAudioFrameRange(TargetFrameRate, Alignment, Audio, AudioMediaTimecode, AudioMediaTimecodeRate);
    FFrameRange EffectiveAudioRange;
    if (AudioRange.HasLowerBound() && AudioRange.HasUpperBound())
    {
        EffectiveAudioRange = UE::MetaHumanAnimatorScripting::Private::MakeFrameRange(AudioRange);
    }
    else
    {
        const int32 TotalFrames = FMath::Max(1, FMath::RoundToInt32(Audio->Duration * TargetFrameRate.AsDecimal()));
        EffectiveAudioRange.StartFrame = 0;
        EffectiveAudioRange.EndFrame = TotalFrames;
    }

    if (bHasProcessingFrameRange
        && (Params.ProcessingFrameRange.StartFrame < EffectiveAudioRange.StartFrame
            || Params.ProcessingFrameRange.EndFrame > EffectiveAudioRange.EndFrame))
    {
        return UE::MetaHumanAnimatorScripting::Private::MakePerformanceErrorResult(EMetaHumanPerformanceErrorCode::InvalidFrameRange,
            FString::Printf(TEXT("ProcessingFrameRange [%d, %d) extends outside the audio's frame range [%d, %d)."),
                Params.ProcessingFrameRange.StartFrame, Params.ProcessingFrameRange.EndFrame,
                EffectiveAudioRange.StartFrame, EffectiveAudioRange.EndFrame),
            TEXT("Specify a frame range within the audio duration, or omit it (leave {-1,-1}) to process the full audio duration."));
    }

    const FFrameRange EffectiveRangeForExclusion = bHasProcessingFrameRange ? Params.ProcessingFrameRange : EffectiveAudioRange;

    FString ExcludedFrameRangesError;
    if (!UE::MetaHumanAnimatorScripting::Private::ValidateExcludedFrameRanges(
            Params.ExcludedFrameRanges,
            EffectiveRangeForExclusion,
            ExcludedFrameRangesError))
    {
        return UE::MetaHumanAnimatorScripting::Private::MakePerformanceErrorResult(
            EMetaHumanPerformanceErrorCode::InvalidParams,
            ExcludedFrameRangesError,
            TEXT("Correct ExcludedFrameRanges so every inclusive range is valid, inside the effective processing range, and non-overlapping."),
            TEXT("ExcludedFrameRanges"));
    }

    // Gate G4 (Destination & Collision Gate)
    FString AssetPath = OutputLocation.PackagePath.TrimStartAndEnd();
    if (AssetPath.IsEmpty())
    {
        if (IsValid(Audio) && Audio->GetOutermost() != nullptr)
        {
            AssetPath = FPackageName::GetLongPackagePath(Audio->GetOutermost()->GetName());
        }

        if (AssetPath.IsEmpty() || !FPackageName::IsValidLongPackageName(AssetPath / TEXT("Probe"), false) || !UToolsetLibrary::ValidateAssetPath(AssetPath))
        {
            return UE::MetaHumanAnimatorScripting::Private::MakePerformanceErrorResult(EMetaHumanPerformanceErrorCode::InvalidParams,
                TEXT("The source audio asset has no valid content folder, so no Performance asset can be created beside it."),
                TEXT("Pass a valid mounted content folder for OutputLocation.PackagePath, or ask the user which folder they want; do not guess one."),
                TEXT("PackagePath"));
        }
    }
    else
    {
        while (AssetPath.EndsWith(TEXT("/")))
        {
            AssetPath.LeftChopInline(1);
        }
    }

    const FString AssetName = OutputLocation.AssetName.TrimStartAndEnd().IsEmpty() ? (TEXT("PERF_") + Audio->GetName()) : OutputLocation.AssetName.TrimStartAndEnd();

    FText ValidationReason;
    if (!FName::IsValidXName(AssetName, FString(INVALID_OBJECTNAME_CHARACTERS), &ValidationReason))
    {
        return UE::MetaHumanAnimatorScripting::Private::MakePerformanceErrorResult(EMetaHumanPerformanceErrorCode::InvalidParams, ValidationReason.ToString(), TEXT("Choose a valid Unreal asset name."), TEXT("AssetName"));
    }

    if (!FPackageName::IsValidLongPackageName(AssetPath / AssetName, false, &ValidationReason))
    {
        return UE::MetaHumanAnimatorScripting::Private::MakePerformanceErrorResult(EMetaHumanPerformanceErrorCode::InvalidParams, ValidationReason.ToString(), TEXT("Choose a valid long package path such as /Game/MetaHumanPerformance/GeneratedPerformance."), TEXT("PackagePath"));
    }

    if (!UToolsetLibrary::ValidateAssetPath(AssetPath))
    {
        return UE::MetaHumanAnimatorScripting::Private::MakePerformanceErrorResult(EMetaHumanPerformanceErrorCode::InvalidParams,
            FString::Printf(TEXT("'%s' is outside this project's valid asset roots."), *AssetPath),
            TEXT("Choose a valid long package path such as /Game/MetaHumanPerformance/GeneratedPerformance."), TEXT("PackagePath"));
    }

    if (UE::MetaHumanAnimatorScripting::Private::DoesPerformanceAssetExist(AssetPath, AssetName))
    {
        return UE::MetaHumanAnimatorScripting::Private::MakePerformanceErrorResult(EMetaHumanPerformanceErrorCode::InvalidParams,
            FString::Printf(TEXT("A Performance asset already exists at package path '%s' with asset name '%s'."), *AssetPath, *AssetName),
            TEXT("Existing assets are never overwritten; choose a different AssetName or PackagePath."),
            TEXT("AssetName"));
    }

    // Gate G5 (Asset Creation)
    FString PerformanceAssetPath;
    UMetaHumanPerformance* Performance = UE::MetaHumanAnimatorScripting::Private::CreatePerformanceAsset(AssetPath, AssetName, PerformanceAssetPath);
    const bool bCreatedPerformanceThisCall = IsValid(Performance);
    if (!bCreatedPerformanceThisCall)
    {
        return UE::MetaHumanAnimatorScripting::Private::MakePerformanceErrorResult(EMetaHumanPerformanceErrorCode::AssetCreationFailed,
            FString::Printf(TEXT("Could not create the MetaHuman Performance asset at package path '%s' with asset name '%s'."), *AssetPath, *AssetName),
            TEXT("Check project permissions and disk space, choose another valid destination or name, and retry."));
    }

    UMetaHumanPerformanceProcessingAsyncResult* Result = NewObject<UMetaHumanPerformanceProcessingAsyncResult>();
    Result->AddToRoot();
    Result->AttachPerformance(Performance);
    Result->Value.PerformanceAssetPath = FSoftObjectPath(Performance);

    // Gate G6 (Performance Audio Configuration & Event Firing)
    Performance->SetAudio(Audio);
    Performance->SetInputType(EDataInputType::Audio);

    Performance->bGenerateBlinks = UE::MetaHumanAnimatorScripting::Private::ResolveOption(Params, EMetaHumanPerformanceAudioSolveOption::GenerateBlinks, true);
    Performance->bDownmixChannels = bDownmix;
    const bool bHeadMovement = UE::MetaHumanAnimatorScripting::Private::ResolveOption(Params, EMetaHumanPerformanceAudioSolveOption::HeadMovement, true);
    Performance->HeadMovementMode = bHeadMovement ? EPerformanceHeadMovementMode::ControlRig : EPerformanceHeadMovementMode::Disabled;
    Performance->SetAudioChannelIndex((Params.AudioChannelIndex != INDEX_NONE) ? Params.AudioChannelIndex : 0);
    Performance->AudioDrivenAnimationOutputControls = Params.OutputControls;
    Performance->AudioDrivenAnimationSolveOverrides.Mood = Params.Mood;
    Performance->AudioDrivenAnimationSolveOverrides.MoodIntensity = Params.MoodIntensity;
    Performance->bRealtimeAudio = false;

    static const FName AudioPropertyName = GET_MEMBER_NAME_STRING_CHECKED(UMetaHumanPerformance, Audio);
    static FProperty* AudioProperty = UMetaHumanPerformance::StaticClass()->FindPropertyByName(AudioPropertyName);
    FPropertyChangedEvent AudioChangedEvent(AudioProperty);
    Performance->PostEditChangeProperty(AudioChangedEvent);

    if (bHasProcessingFrameRange)
    {
        Performance->SetProcessingRange(Params.ProcessingFrameRange.StartFrame, Params.ProcessingFrameRange.EndFrame);
    }
    if (Params.bClearExcludedFrameRanges)
    {
        Performance->UserExcludedFrames.Empty();
    }
    if (!Params.ExcludedFrameRanges.IsEmpty())
    {
        Performance->UserExcludedFrames = Params.ExcludedFrameRanges;
    }

    // Gate G7 (Pipeline Execution)
    Performance->SetBlockingProcessing(false);
    Result->SetStartTimeSeconds(FPlatformTime::Seconds());
#if WITH_EDITOR
    Performance->OnStageProcessingFinished().AddUObject(Result, &UMetaHumanPerformanceProcessingAsyncResult::HandleStageFinished);
    Performance->OnProcessingFinished().AddUObject(Result, &UMetaHumanPerformanceProcessingAsyncResult::HandleProcessingFinished);
#endif
    Result->AttachNotifier(FMetaHumanPerformanceNotifier::Attach(Performance));
    const EStartPipelineErrorType StartError = Performance->StartPipeline(true);

    // Gate G8 (Start Verification & Cleanup)
    if (StartError == EStartPipelineErrorType::None)
    {
        Result->StartNotifier();
    }
    else
    {
        Result->ResetNotifier();

        Result->Fail(EMetaHumanPerformanceErrorCode::PipelineStartFailed,
            FString::Printf(TEXT("Performance pipeline could not start. StartPipeline returned %d."), static_cast<int32>(StartError)),
            TEXT("Verify audio duration, sample rate, and solve settings, then retry."));

        if (bCreatedPerformanceThisCall)
        {
            UE::MetaHumanAnimatorScripting::Private::DeleteCreatedPerformanceAsset(PerformanceAssetPath);
        }
    }

    return Result;
}

UMetaHumanPerformanceProcessingAsyncResult* UMetaHumanAnimatorScriptingSubsystem::ProcessPerformance(UMetaHumanPerformance* Performance, FMetaHumanPerformanceParams Params)
{
    if (!IsValid(Performance))
    {
        return UE::MetaHumanAnimatorScripting::Private::MakePerformanceErrorResult(EMetaHumanPerformanceErrorCode::InvalidInput, TEXT("Performance is null or invalid."), TEXT("Pass a valid UMetaHumanPerformance asset."));
    }
    FString AccessError;
    if (UE::MetaHumanAnimatorScripting::Private::IsAssetInaccessible(Performance, TEXT("Performance"), true, AccessError)
        || UE::MetaHumanAnimatorScripting::Private::IsAssetInaccessible(Params.Identity, TEXT("Params.Identity"), false, AccessError)
        || UE::MetaHumanAnimatorScripting::Private::IsAssetInaccessible(Params.Tracker, TEXT("Params.Tracker"), false, AccessError)
        || UE::MetaHumanAnimatorScripting::Private::IsAssetInaccessible(Params.Solver, TEXT("Params.Solver"), false, AccessError))
    {
        return UE::AsyncFunctionResult::MakeErrorResult<UMetaHumanPerformanceProcessingAsyncResult>(AccessError);
    }

    if (UE::MetaHumanAnimatorScripting::Private::HasConflictingOptions(Params))
    {
        return UE::MetaHumanAnimatorScripting::Private::MakePerformanceErrorResult(EMetaHumanPerformanceErrorCode::InvalidParams, TEXT("The same solve option appears in both EnableOptions and DisableOptions."), TEXT("Remove the option from one of the two lists."), TEXT("SolveOptions"));
    }

    // Validation only below this line: this function mutates a pre-existing, caller-owned Performance
    // asset rather than a freshly created one, so a Fail() partway through a mutation sequence would
    // leave the asset permanently reconfigured with no rollback. Every gate must run and pass before
    // the first write to Performance.
    const EDataInputType ResolvedType = Params.InputType == EMetaHumanPerformanceInputType::Unknown
        ? Performance->InputType
        : Params.InputType == EMetaHumanPerformanceInputType::Audio
            ? EDataInputType::Audio
            : Params.InputType == EMetaHumanPerformanceInputType::DepthFootage
                ? EDataInputType::DepthFootage
                : EDataInputType::MonoFootage;

    UFootageCaptureData* Footage = Performance->FootageCaptureData;

    if (ResolvedType == EDataInputType::Audio)
    {
        const bool bHasAudioSource = Performance->GetAudioForProcessing() != nullptr || IsValid(Performance->Audio) || UE::MetaHumanAnimatorScripting::Private::HasUsableAudioTrack(Footage);
        if (!bHasAudioSource)
        {
            return UE::MetaHumanAnimatorScripting::Private::MakePerformanceErrorResult(EMetaHumanPerformanceErrorCode::InputUnavailable,
                TEXT("Audio solving is driven by an audio track, and neither the Performance nor its footage supplies one."),
                TEXT("Set the Performance's Audio asset, choose MonoFootage or DepthFootage, or use footage that contains audio."));
        }
    }
    else
    {
        if (!IsValid(Footage))
        {
            return UE::MetaHumanAnimatorScripting::Private::MakePerformanceErrorResult(EMetaHumanPerformanceErrorCode::InputUnavailable, TEXT("Performance has no valid FootageCaptureData."), TEXT("Configure source footage before processing."));
        }
    }

    if (ResolvedType == EDataInputType::DepthFootage && !UE::MetaHumanAnimatorScripting::Private::IsDepthSolveAvailable())
    {
        return UE::MetaHumanAnimatorScripting::Private::MakePerformanceErrorResult(EMetaHumanPerformanceErrorCode::DepthSolveUnavailable, TEXT("Depth solving capability is unavailable for this Performance."), TEXT("Do not request DepthFootage, or enable the depth capability."));
    }
    if (ResolvedType == EDataInputType::DepthFootage && Footage->DepthSequences.IsEmpty())
    {
        return UE::MetaHumanAnimatorScripting::Private::MakePerformanceErrorResult(EMetaHumanPerformanceErrorCode::InputUnavailable, TEXT("DepthFootage requires at least one depth sequence (such as an iPhone TrueDepth or stereo depth stream)."), TEXT("Provide footage with at least one depth sequence, or select MonoFootage or Audio."));
    }
    if (ResolvedType == EDataInputType::DepthFootage && !IsValid(Params.Identity) && !IsValid(Performance->Identity))
    {
        return UE::MetaHumanAnimatorScripting::Private::MakePerformanceErrorResult(EMetaHumanPerformanceErrorCode::MissingIdentity, TEXT("DepthFootage requires a valid MetaHuman Identity."), TEXT("Provide Identity or configure one on the Performance."));
    }

    FString ResolvedCameraName;
    if (ResolvedType != EDataInputType::Audio && Params.CameraIndex != INDEX_NONE)
    {
        if (!IsValid(Footage) || !Footage->ImageSequences.IsValidIndex(Params.CameraIndex))
        {
            return UE::MetaHumanAnimatorScripting::Private::MakePerformanceErrorResult(EMetaHumanPerformanceErrorCode::InvalidCameraIndex, TEXT("CameraIndex must select a supplied footage view."), TEXT("Use an index from the Views array returned by InspectFootageForPerformance."));
        }

        ResolvedCameraName = UE::MetaHumanAnimatorScripting::Private::FindCameraNameForView(Footage, Params.CameraIndex);
        if (ResolvedCameraName.IsEmpty())
        {
            return UE::MetaHumanAnimatorScripting::Private::MakePerformanceErrorResult(EMetaHumanPerformanceErrorCode::InvalidCameraIndex, TEXT("CameraIndex does not identify a named footage view."), TEXT("Use an index from the Views array returned by InspectFootageForPerformance."));
        }
    }

    // Audio channel validation inspects whichever wave the solve will actually consume.
    if (Params.AudioChannelIndex != INDEX_NONE)
    {
        const USoundWave* AudioSource = nullptr;
        if (ResolvedType == EDataInputType::Audio)
        {
            // For Audio solving, if Performance->Audio is unset but footage has audio, ProcessPerformance
            // will wire Footage->AudioTracks[0] to Performance->Audio below before processing.
            if (IsValid(Performance->Audio))
            {
                AudioSource = Performance->Audio.Get();
            }
            else if (IsValid(Footage) && Footage->AudioTracks.IsValidIndex(0))
            {
                AudioSource = Footage->AudioTracks[0].Get();
            }
        }
        else if (IsValid(Footage) && Footage->AudioTracks.IsValidIndex(0))
        {
            // Footage solving (Mono/Depth): tongue solve consumes the first embedded footage track.
            AudioSource = Footage->AudioTracks[0].Get();
        }

        if (AudioSource == nullptr)
        {
            return UE::MetaHumanAnimatorScripting::Private::MakePerformanceErrorResult(EMetaHumanPerformanceErrorCode::InvalidAudioChannelIndex,
                TEXT("AudioChannelIndex was supplied but no audio source is available to select a channel from."),
                TEXT("Omit AudioChannelIndex, or configure audio on the Performance or its footage."));
        }
        if (Params.AudioChannelIndex < 0 || Params.AudioChannelIndex >= AudioSource->NumChannels)
        {
            return UE::MetaHumanAnimatorScripting::Private::MakePerformanceErrorResult(EMetaHumanPerformanceErrorCode::InvalidAudioChannelIndex,
                FString::Printf(TEXT("AudioChannelIndex %d is outside the source audio's channel range [0, %d]."), Params.AudioChannelIndex, AudioSource->NumChannels - 1),
                TEXT("Choose a channel index within that range, or omit AudioChannelIndex to use the default channel handling."));
        }
    }

    // Parity with GenerateAnimationFromFootage (which already gates this): ApplySolveOptions below can
    // enable body tracking, so the capability must be confirmed before anything is written.
    if (UE::MetaHumanAnimatorScripting::Private::ContainsOption(Params.EnableOptions, EMetaHumanPerformanceSolveOption::BodyTracking)
        && !UE::MetaHumanAnimatorScripting::Private::IsBodySolveAvailable())
    {
        return UE::MetaHumanAnimatorScripting::Private::MakePerformanceErrorResult(EMetaHumanPerformanceErrorCode::BodySolveUnavailable, TEXT("Body tracking was requested but the body tracker capability is unavailable."), TEXT("Do not request BodyTracking, or install the body tracker capability."));
    }

    // The range is half-open, so EndFrame == StartFrame selects no frames at all. Rejecting it here keeps a
    // zero-filled {0,0} from reaching StartPipeline, which would otherwise report the empty selection as an
    // opaque EStartPipelineErrorType::NoFrames after the mutation phase below had already reconfigured the asset.
    const bool bHasProcessingFrameRange = Params.ProcessingFrameRange.StartFrame != -1 || Params.ProcessingFrameRange.EndFrame != -1;
    if (bHasProcessingFrameRange)
    {
        if (Params.ProcessingFrameRange.StartFrame < 0 || Params.ProcessingFrameRange.EndFrame <= Params.ProcessingFrameRange.StartFrame)
        {
            return UE::MetaHumanAnimatorScripting::Private::MakePerformanceErrorResult(EMetaHumanPerformanceErrorCode::InvalidFrameRange,
                TEXT("ProcessingFrameRange bounds are half-open [StartFrame, EndFrame): StartFrame must be non-negative and EndFrame strictly greater than StartFrame. An empty range such as {0,0} processes no frames."),
                TEXT("Omit the range (leave the default {-1,-1}) to process the full source range."));
        }
    }

    FFrameRange EffectiveProcessingRange;
    if (bHasProcessingFrameRange)
    {
        EffectiveProcessingRange = Params.ProcessingFrameRange;
    }
    else
    {
        const TRange<FFrameNumber>& ProcessingLimitRange = Performance->GetProcessingLimitFrameRange();
        if (!ProcessingLimitRange.HasLowerBound() || !ProcessingLimitRange.HasUpperBound())
        {
            if (!Params.ExcludedFrameRanges.IsEmpty())
            {
                return UE::MetaHumanAnimatorScripting::Private::MakePerformanceErrorResult(
                    EMetaHumanPerformanceErrorCode::InvalidParams,
                    TEXT("The effective processing/source range could not be resolved."),
                    TEXT("Provide a valid source frame range before supplying ExcludedFrameRanges."),
                    TEXT("ExcludedFrameRanges"));
            }
        }
        else
        {
            EffectiveProcessingRange = UE::MetaHumanAnimatorScripting::Private::MakeFrameRange(ProcessingLimitRange);
        }
    }

    FString ExcludedFrameRangesError;
    if (!UE::MetaHumanAnimatorScripting::Private::ValidateExcludedFrameRanges(
            Params.ExcludedFrameRanges,
            EffectiveProcessingRange,
            ExcludedFrameRangesError))
    {
        return UE::MetaHumanAnimatorScripting::Private::MakePerformanceErrorResult(
            EMetaHumanPerformanceErrorCode::InvalidParams,
            ExcludedFrameRangesError,
            TEXT("Correct ExcludedFrameRanges so every inclusive range is valid, inside the effective processing/source range, and non-overlapping."),
            TEXT("ExcludedFrameRanges"));
    }

    const FString DepthOverridesError = UE::MetaHumanAnimatorScripting::Private::ValidateDepthOverrides(Params, ResolvedType);
    if (!DepthOverridesError.IsEmpty())
    {
        return UE::AsyncFunctionResult::MakeErrorResult<UMetaHumanPerformanceProcessingAsyncResult>(DepthOverridesError);
    }

    // All gates passed: every following statement mutates Performance, and none of them can fail before
    // StartPipeline, so a rejected call above never leaves the asset partially reconfigured.
    UMetaHumanPerformanceProcessingAsyncResult* Result = NewObject<UMetaHumanPerformanceProcessingAsyncResult>();
    Result->AddToRoot();
    Result->Footage = Footage;
    Result->AttachPerformance(Performance);

    if (ResolvedType == EDataInputType::Audio && !IsValid(Performance->Audio) && UE::MetaHumanAnimatorScripting::Private::HasUsableAudioTrack(Footage))
    {
        // Must precede SetInputType: if the asset is already Audio, SetAudio invokes ApplySourceDataChange
        // to recompute source ranges and reset exclusions for the newly assigned wave. If the asset is
        // transitioning to Audio, SetAudio stores the track without updating ranges, and the subsequent
        // SetInputType invokes ApplySourceDataChange to derive ranges from this wave. An audio asset already
        // configured on the Performance is never overwritten.
        Performance->SetAudio(Footage->AudioTracks[0]);
    }
    if (Params.InputType != EMetaHumanPerformanceInputType::Unknown && ResolvedType != Performance->InputType)
    {
        Performance->SetInputType(ResolvedType);
    }
    if (IsValid(Params.Identity))
    {
        Performance->SetIdentity(Params.Identity);
    }
    if (ResolvedType == EDataInputType::DepthFootage && IsValid(Params.Tracker))
    {
        Performance->SetDefaultTracker(Params.Tracker);
    }
    if (ResolvedType == EDataInputType::DepthFootage && IsValid(Params.Solver))
    {
        Performance->SetDefaultSolver(Params.Solver);
    }
    if (ResolvedType != EDataInputType::Audio && Params.CameraIndex != INDEX_NONE)
    {
        Performance->Camera = ResolvedCameraName;
    }

    UE::MetaHumanAnimatorScripting::Private::ApplySolveOptions(Performance, Params, true);

    if (bHasProcessingFrameRange)
    {
        Performance->SetProcessingRange(Params.ProcessingFrameRange.StartFrame, Params.ProcessingFrameRange.EndFrame);
    }

    if (Params.bClearExcludedFrameRanges)
    {
        Performance->UserExcludedFrames.Empty();
    }
    if (!Params.ExcludedFrameRanges.IsEmpty())
    {
        Performance->UserExcludedFrames = Params.ExcludedFrameRanges;
    }
    if (Params.AudioChannelIndex != INDEX_NONE)
    {
        Performance->SetAudioChannelIndex(Params.AudioChannelIndex);
    }

    Performance->SetBlockingProcessing(false);
    Result->SetStartTimeSeconds(FPlatformTime::Seconds());
#if WITH_EDITOR
    Performance->OnStageProcessingFinished().AddUObject(Result, &UMetaHumanPerformanceProcessingAsyncResult::HandleStageFinished);
    Performance->OnProcessingFinished().AddUObject(Result, &UMetaHumanPerformanceProcessingAsyncResult::HandleProcessingFinished);
#endif
    Result->AttachNotifier(FMetaHumanPerformanceNotifier::Attach(Performance));
    const EStartPipelineErrorType StartError = Performance->StartPipeline(true);
	
	if (StartError == EStartPipelineErrorType::None)
	{
		Result->StartNotifier();
	}
	else
	{
		Result->ResetNotifier();

        Result->Fail(EMetaHumanPerformanceErrorCode::PipelineStartFailed,
            FString::Printf(TEXT("Performance pipeline could not start. StartPipeline returned %d."), static_cast<int32>(StartError)),
            TEXT("Check Params for the reported condition, then retry."));
    }
    return Result;
}

FMetaHumanPerformanceProcessingReadiness UMetaHumanAnimatorScriptingSubsystem::GetProcessingReadiness(UMetaHumanPerformance* Performance)
{
	using namespace UE::MetaHumanAnimatorScripting::Private;

	FMetaHumanPerformanceProcessingReadiness Readiness;
	if (!ValidateAssetArgument(Performance, TEXT("Performance"), false))
	{
		return Readiness;
	}
	check(Performance);

	Readiness.bCanProcess = Performance->CanProcess();
	if (!Readiness.bCanProcess)
	{
		Readiness.Reason = Performance->GetCannotProcessTooltipText().ToString();
		if (Readiness.Reason.IsEmpty())
		{
			Readiness.Reason = TEXT("The Performance cannot be processed with its current settings.");
		}
	}
	return Readiness;
}

TArray<FMetaHumanPerformanceHeadPose> UMetaHumanAnimatorScriptingSubsystem::GetHeadPoses(UMetaHumanPerformance* Performance, int32 StartFrame, int32 EndFrame)
{
	using namespace UE::MetaHumanAnimatorScripting::Private;

	TArray<FMetaHumanPerformanceHeadPose> HeadPoses;
	if (!ValidateAssetArgument(Performance, TEXT("Performance"), false))
	{
		return HeadPoses;
	}
	check(Performance);

	const int64 FrameCount = Performance->AnimationData.Num();
	const int64 End = EndFrame == -1 ? FrameCount : EndFrame;
	if (StartFrame < 0 || StartFrame > FrameCount)
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("StartFrame"), FString::Printf(
			TEXT("StartFrame %d is outside the animation, which has %lld frames. Pass a frame from 0 to %lld."), StartFrame, FrameCount, FrameCount));
		return HeadPoses;
	}
	if (End < StartFrame || End > FrameCount)
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("EndFrame"), FString::Printf(
			TEXT("EndFrame %d must be from StartFrame (%d) to the frame count (%lld), or -1 for the end of the animation."), EndFrame, StartFrame, FrameCount));
		return HeadPoses;
	}

	HeadPoses.Reserve(static_cast<int32>(End - StartFrame));
	for (int64 Frame = StartFrame; Frame < End; ++Frame)
	{
		const FTransform& Pose = Performance->AnimationData[Frame].Pose;

		FMetaHumanPerformanceHeadPose& HeadPose = HeadPoses.AddDefaulted_GetRef();
		HeadPose.FrameNumber = static_cast<int32>(Frame);
		// As UMetaHumanPerformance::HasValidAnimationPose tells a solved pose from an unprocessed frame's zero transform.
		HeadPose.bIsValid = Pose.IsValid();
		if (HeadPose.bIsValid)
		{
			HeadPose.Transform = Pose;
		}
	}
	return HeadPoses;
}

FMetaHumanPerformanceExportCapabilities UMetaHumanAnimatorScriptingSubsystem::GetExportCapabilities(UMetaHumanPerformance* Performance)
{
	using namespace UE::MetaHumanAnimatorScripting::Private;

	FMetaHumanPerformanceExportCapabilities Capabilities;
	if (!ValidateAssetArgument(Performance, TEXT("Performance"), false))
	{
		return Capabilities;
	}
	check(Performance);

	Capabilities.bCanExportFaceAnimation = UMetaHumanPerformanceExportUtils::CanExportFaceAnimation(Performance);
	Capabilities.bCanExportBodyAnimation = UMetaHumanPerformanceExportUtils::CanExportBodyAnimation(Performance);
	Capabilities.bCanExportHeadMovement = UMetaHumanPerformanceExportUtils::CanExportHeadMovement(Performance);
	// CanExportVideoTrack and CanExportDepthTrack read the footage's sequences without checking there is footage.
	const bool bHasFootage = IsValid(Performance->FootageCaptureData);
	Capabilities.bCanExportVideoTrack = bHasFootage && UMetaHumanPerformanceExportUtils::CanExportVideoTrack(Performance);
	Capabilities.bCanExportDepthTrack = bHasFootage && UMetaHumanPerformanceExportUtils::CanExportDepthTrack(Performance);
	Capabilities.bCanExportAudioTrack = UMetaHumanPerformanceExportUtils::CanExportAudioTrack(Performance);
	Capabilities.bCanExportLensDistortion = UMetaHumanPerformanceExportUtils::CanExportLensDistortion(Performance);

	// CanExportIdentity reads the Identity's Face without checking there is one.
	const bool bIdentityHasFace = !Performance->Identity || Performance->Identity->FindPartOfClass<UMetaHumanIdentityFace>() != nullptr;
	Capabilities.bCanExportIdentity = bIdentityHasFace && UMetaHumanPerformanceExportUtils::CanExportIdentity(Performance);

	return Capabilities;
}

TArray<FString> UMetaHumanAnimatorScriptingSubsystem::GetAnimationCurveNames(UMetaHumanPerformance* Performance)
{
	using namespace UE::MetaHumanAnimatorScripting::Private;

	TArray<FString> CurveNames;
	if (!ValidateAssetArgument(Performance, TEXT("Performance"), false))
	{
		return CurveNames;
	}
	check(Performance);

	CurveNames = Performance->GetAnimationCurveNames().Array();
	CurveNames.Sort();
	return CurveNames;
}

TArray<FString> UMetaHumanAnimatorScriptingSubsystem::GetCurvesMissingFromSkeleton(UMetaHumanPerformance* Performance, UObject* TargetSkeletonOrSkeletalMesh)
{
	using namespace UE::MetaHumanAnimatorScripting::Private;

	TArray<FString> MissingCurves;
	if (!ValidateAssetArgument(Performance, TEXT("Performance"), false)
		|| !ValidateAssetArgument(TargetSkeletonOrSkeletalMesh, TEXT("TargetSkeletonOrSkeletalMesh"), false))
	{
		return MissingCurves;
	}
	check(Performance && TargetSkeletonOrSkeletalMesh);

	if (!TargetSkeletonOrSkeletalMesh->IsA<USkeleton>() && !TargetSkeletonOrSkeletalMesh->IsA<USkeletalMesh>())
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("TargetSkeletonOrSkeletalMesh"), FString::Printf(
			TEXT("'%s' is a %s. Pass a Skeleton or a Skeletal Mesh."), *TargetSkeletonOrSkeletalMesh->GetName(), *TargetSkeletonOrSkeletalMesh->GetClass()->GetName()));
		return MissingCurves;
	}

	// The check an Animation Sequence export makes before it records the curves.
	UMetaHumanPerformanceExportAnimationSettings* Settings = NewObject<UMetaHumanPerformanceExportAnimationSettings>(GetTransientPackage());
	Settings->TargetSkeletonOrSkeletalMesh = TargetSkeletonOrSkeletalMesh;
	if (!Settings->GetTargetSkeleton())
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("TargetSkeletonOrSkeletalMesh"), FString::Printf(
			TEXT("Skeletal Mesh '%s' has no Skeleton. Pass a Skeleton, or a Skeletal Mesh with one."), *TargetSkeletonOrSkeletalMesh->GetName()));
		return MissingCurves;
	}

	Settings->IsTargetSkeletonCompatible(Performance->GetAnimationCurveNames(), MissingCurves);
	MissingCurves.Sort();
	return MissingCurves;
}
