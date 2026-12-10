// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanAnimatorScriptingPerformanceAsyncResult.h"

#include "MetaHumanAnimatorScriptingPerformanceInternal.h"
#include "MetaHumanPerformance.h"
#include "Utils/MetaHumanPerformanceNotifier.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MetaHumanAnimatorScriptingPerformanceAsyncResult)

#define LOCTEXT_NAMESPACE "MetaHumanAnimatorScriptingPerformanceResult"

namespace UE::MetaHumanAnimatorScripting::Private
{

static EMetaHumanPerformanceStage ResolveStageLabel(const UMetaHumanPerformance* Performance, int32 BroadcastStageIndex)
{
    if (!IsValid(Performance))
    {
        return EMetaHumanPerformanceStage::Unknown;
    }

    if (Performance->InputType == EDataInputType::Audio)
    {
        return EMetaHumanPerformanceStage::AudioSolve;
    }

    if (Performance->InputType == EDataInputType::MonoFootage)
    {
        // Stage 1 is the realtime pipeline: the face solve when face tracking is on, with the body tracker's first pass
        // attached when body tracking is on and available. Every later stage is the body tracker's alone.
        if (Performance->bBodyTracking && UE::MetaHumanAnimatorScripting::Private::IsBodySolveAvailable())
        {
            if (BroadcastStageIndex == 1 && Performance->bFaceTracking)
            {
                return EMetaHumanPerformanceStage::FaceAndBodySolve;
            }
            return EMetaHumanPerformanceStage::BodySolve;
        }

        return Performance->bFaceTracking
            ? EMetaHumanPerformanceStage::FaceSolve
            : EMetaHumanPerformanceStage::Unknown;
    }

    if (Performance->SolveType == ESolveType::Preview)
    {
        if (BroadcastStageIndex == 2)
        {
            return EMetaHumanPerformanceStage::FaceSolve;
        }

        if (BroadcastStageIndex == 3)
        {
            return EMetaHumanPerformanceStage::AnimationFiltering;
        }
    }
    else
    {
        if (BroadcastStageIndex == 1)
        {
            return EMetaHumanPerformanceStage::FaceSolve;
        }

        if (BroadcastStageIndex == 2)
        {
            return EMetaHumanPerformanceStage::MeshPostProcessing;
        }

        if (BroadcastStageIndex == 3)
        {
            return EMetaHumanPerformanceStage::AnimationFiltering;
        }
    }

    // UMetaHumanPerformance::ProcessComplete (MetaHumanPerformance.cpp) sets PipelineStage to this same sentinel
    // to mean "skip all subsequent stages"; it carries no other meaning here.
    constexpr int32 FinalStageSentinel = 999;
    if (BroadcastStageIndex >= FinalStageSentinel)
    {
        if (Performance->SolveType == ESolveType::Preview && Performance->bSkipFiltering)
        {
            return EMetaHumanPerformanceStage::FaceSolve;
        }

        return Performance->bSkipFiltering
            ? EMetaHumanPerformanceStage::MeshPostProcessing
            : EMetaHumanPerformanceStage::AnimationFiltering;
    }

    return EMetaHumanPerformanceStage::Unknown;
}

/**
 * Classify a terminal pipeline exit status. Everything that is not Ok is a failure: the graph-construction
 * statuses and StartError mean the pipeline never ran, ProcessError and EndError mean it ran and failed, Aborted means
 * it was cancelled rather than failing, and the remainder are reported honestly as unknown rather than being
 * folded into a plausible-looking bucket.
 */
static EMetaHumanPerformanceErrorCode ClassifyPipelineExitStatus(UE::MetaHuman::Pipeline::EPipelineExitStatus InExitStatus)
{
    using EExitStatus = UE::MetaHuman::Pipeline::EPipelineExitStatus;

    switch (InExitStatus)
    {
        case EExitStatus::Ok:
            return EMetaHumanPerformanceErrorCode::None;

        // The graph was rejected before any frame was processed, so nothing started.
        case EExitStatus::OutOfScope:
        case EExitStatus::AlreadyRunning:
        case EExitStatus::NotInGameThread:
        case EExitStatus::InvalidNodeTypeName:
        case EExitStatus::InvalidNodeName:
        case EExitStatus::DuplicateNodeName:
        case EExitStatus::InvalidPinName:
        case EExitStatus::DuplicatePinName:
        case EExitStatus::InvalidConnection:
        case EExitStatus::AmbiguousConnection:
        case EExitStatus::Unconnected:
        case EExitStatus::LoopConnection:
        case EExitStatus::StartError:
        case EExitStatus::InsufficientThreadsForNodes:
            return EMetaHumanPerformanceErrorCode::PipelineStartFailed;

        // Cancellation, not failure: FPipelineProcess reports this from the same site that otherwise reports Ok
        // (IsAborted() ? Aborted : Ok), and UMetaHumanPerformance::CancelPipeline is the caller-visible route to it.
        // Kept separate from the error statuses below so the retry advice can differ.
        case EExitStatus::Aborted:
            return EMetaHumanPerformanceErrorCode::PipelineAborted;

        //~ TooFast's meaning is not established anywhere in MetaHumanPerformance, so it stays grouped with the
        //~ genuine processing errors rather than being reclassified on a guess.
        // The pipeline ran and then failed part way through.
        case EExitStatus::ProcessError:
        case EExitStatus::EndError:
        case EExitStatus::TooFast:
            return EMetaHumanPerformanceErrorCode::PipelineFailed;

        case EExitStatus::Unknown:
        default:
            return EMetaHumanPerformanceErrorCode::UnknownPipelineError;
    }
}

/** Whether the solve was configured to produce face animation (either from video footage tracking or audio-to-animation solve). */
static bool IsFaceProcessingExpected(const UMetaHumanPerformance* InPerformance)
{
    return IsValid(InPerformance)
        && (InPerformance->InputType == EDataInputType::DepthFootage
            || InPerformance->InputType == EDataInputType::Audio
            || (InPerformance->InputType == EDataInputType::MonoFootage && InPerformance->bFaceTracking));
}

static void GetNumberOfFramesWithFaceAnimationAndSummary(
    UMetaHumanPerformance* InPerformance,
    int32& OutNumberOfFrames,
    int64& OutNumConsideredFrames,
    FString& OutDiagnostics)
{
    OutNumberOfFrames = 0;
    OutNumConsideredFrames = 0;
    OutDiagnostics.Reset();

    if (!IsValid(InPerformance))
    {
        return;
    }

    constexpr float MissingFaceFractionThreshold = 0.5f;

    const int64 StartFrame = static_cast<int64>(InPerformance->StartFrameToProcess);
    const int64 EndFrame = static_cast<int64>(InPerformance->EndFrameToProcess);

    if (IsFaceProcessingExpected(InPerformance) && EndFrame > StartFrame)
    {
        int64 FramesWithoutFace = 0;

        const TRange<FFrameNumber>& ProcessingLimitFrameRange = InPerformance->GetProcessingLimitFrameRange();
        if (!ProcessingLimitFrameRange.HasLowerBound() || !ProcessingLimitFrameRange.HasUpperBound())
        {
            return;
        }

        const int64 ProcessingLimitStartFrame = static_cast<int64>(ProcessingLimitFrameRange.GetLowerBoundValue().Value);
        const int64 FirstAnimationDataIndex = StartFrame - ProcessingLimitStartFrame;
        const int64 NumRequestedFrames = EndFrame - StartFrame;

        for (int64 FrameIndex = 0; FrameIndex < NumRequestedFrames; ++FrameIndex)
        {
            const int32 FrameNumber = static_cast<int32>(StartFrame + FrameIndex);
            if (InPerformance->GetExcludedFrame(FrameNumber) != EFrameRangeType::None)
            {
                continue;
            }

            ++OutNumConsideredFrames;

            const int64 AnimationDataIndex = FirstAnimationDataIndex + FrameIndex;
            const bool bHasDataInArray = (AnimationDataIndex >= 0 && AnimationDataIndex < InPerformance->AnimationData.Num());
            if (bHasDataInArray && FrameHasFacialControls(InPerformance->AnimationData[AnimationDataIndex].AnimationData))
            {
                ++OutNumberOfFrames;
            }
            else
            {
                ++FramesWithoutFace;
            }
        }

        const float MissingFraction = OutNumConsideredFrames > 0
            ? static_cast<float>(FramesWithoutFace) / static_cast<float>(OutNumConsideredFrames)
            : 0.0f;
        if (MissingFraction > MissingFaceFractionThreshold)
        {
            if (InPerformance->InputType == EDataInputType::Audio)
            {
                OutDiagnostics = FString::Printf(TEXT("No facial animation curves were generated in %lld of %lld eligible processed frames (excluding user-defined exclusions) (%.1f %%) in range [%d, %d]."),
                    FramesWithoutFace,
                    OutNumConsideredFrames,
                    MissingFraction * 100.0f,
                    InPerformance->StartFrameToProcess,
                    InPerformance->EndFrameToProcess);
            }
            else
            {
                OutDiagnostics = FString::Printf(TEXT("No face was detected in %lld of %lld eligible processed frames (excluding user-defined exclusions) (%.1f %%) in range [%d, %d]. See https://dev.epicgames.com/documentation/metahuman/facial-performance-capture-guidelines for guidance on capture and processing."),
                    FramesWithoutFace,
                    OutNumConsideredFrames,
                    MissingFraction * 100.0f,
                    InPerformance->StartFrameToProcess,
                    InPerformance->EndFrameToProcess);
            }
        }
    }
}

static void GetNumberOfFramesWithBodyAnimationAndSummary(
    UMetaHumanPerformance* InPerformance,
    int32& OutNumberOfFrames,
    int64& OutNumConsideredFrames,
    FString& OutDiagnostics)
{
    OutNumberOfFrames = 0;
    OutNumConsideredFrames = 0;
    OutDiagnostics.Reset();

    if (!IsValid(InPerformance))
    {
        return;
    }

    const int64 StartFrame = static_cast<int64>(InPerformance->StartFrameToProcess);
    const int64 EndFrame = static_cast<int64>(InPerformance->EndFrameToProcess);
    const int64 NumRequestedFrames = EndFrame - StartFrame;
    if (NumRequestedFrames <= 0)
    {
        return;
    }

    const TRange<FFrameNumber>& ProcessingLimitFrameRange = InPerformance->GetProcessingLimitFrameRange();
    if (!ProcessingLimitFrameRange.HasLowerBound() || !ProcessingLimitFrameRange.HasUpperBound())
    {
        return;
    }

    const int64 ProcessingLimitStartFrame = static_cast<int64>(ProcessingLimitFrameRange.GetLowerBoundValue().Value);
    const int64 FirstAnimationDataIndex = StartFrame - ProcessingLimitStartFrame;

    for (int64 FrameIndex = 0; FrameIndex < NumRequestedFrames; ++FrameIndex)
    {
        const int32 FrameNumber = static_cast<int32>(StartFrame + FrameIndex);
        if (InPerformance->GetExcludedFrame(FrameNumber) != EFrameRangeType::None)
        {
            continue;
        }

        ++OutNumConsideredFrames;

        const int64 AnimationDataIndex = FirstAnimationDataIndex + FrameIndex;
        const bool bHasDataInArray = (AnimationDataIndex >= 0 && AnimationDataIndex < InPerformance->AnimationData.Num());
        if (bHasDataInArray && InPerformance->AnimationData[AnimationDataIndex].ContainsData(EFrameAnimationDataType::Body))
        {
            ++OutNumberOfFrames;
        }
    }

    const int64 FramesWithoutBodyAnimation = OutNumConsideredFrames - OutNumberOfFrames;
    const float InvalidFraction = OutNumConsideredFrames > 0
        ? static_cast<float>(FramesWithoutBodyAnimation) / static_cast<float>(OutNumConsideredFrames)
        : 0.0f;
    static constexpr float InvalidFractionThreshold = 0.5f;
    if (InvalidFraction > InvalidFractionThreshold)
    {
        OutDiagnostics = FString::Printf(
            TEXT("Body animation was invalid in %lld of %lld eligible processed frames (%.1f %%) in range [%d, %d]."),
            FramesWithoutBodyAnimation,
            OutNumConsideredFrames,
            InvalidFraction * 100.0f,
            InPerformance->StartFrameToProcess,
            InPerformance->EndFrameToProcess);
    }
}

}

namespace UE::MetaHumanAnimatorScripting::Private
{

/**
 * The number of stages processing runs, for its progress, as UMetaHumanPerformance::GetTotalPipelineStage counts them
 * (not exported); with body tracking, its worst case before the tracker has run once.
 */
static int32 EstimateTotalStages(const UMetaHumanPerformance* InPerformance)
{
    int32 StagesPerRange = 1;
    if (InPerformance->InputType == EDataInputType::MonoFootage && InPerformance->bBodyTracking)
    {
        StagesPerRange = 5;
    }
    else if (InPerformance->InputType == EDataInputType::DepthFootage)
    {
        StagesPerRange += (InPerformance->SolveType != ESolveType::Preview ? 1 : 0) + (!InPerformance->bSkipFiltering ? 1 : 0);
    }
    return StagesPerRange * FMath::Max(1, InPerformance->GetPipelineFrameRanges());
}

}

void UMetaHumanPerformanceProcessingAsyncResult::AttachNotifier(TSharedRef<FMetaHumanPerformanceNotifier> InNotifier)
{
    Notifier = InNotifier;
}

void UMetaHumanPerformanceProcessingAsyncResult::ResetNotifier()
{
	Notifier.Reset();
}

void UMetaHumanPerformanceProcessingAsyncResult::StartNotifier()
{
    if (Notifier.IsValid())
    {
		Notifier->StartShowing();
		Notifier->AttachButton(LOCTEXT("PerformanceCancel", "Cancel Process"), FSimpleDelegate::CreateUObject(this, &UMetaHumanPerformanceProcessingAsyncResult::CancelPerformance));
    }

#if WITH_EDITOR
    if (IsValid(Performance))
    {
        Performance->OnFrameProcessed().AddUObject(this, &UMetaHumanPerformanceProcessingAsyncResult::HandleFrameProcessed);
    }
#endif
    CancelTickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UMetaHumanPerformanceProcessingAsyncResult::TickCancel), 0.1f);
}

void UMetaHumanPerformanceProcessingAsyncResult::HandleFrameProcessed(int32 InFrame)
{
    if (bFinished || !IsValid(Performance))
    {
        return;
    }
    const int32 TotalStages = UE::MetaHumanAnimatorScripting::Private::EstimateTotalStages(Performance);
    const TArray<FFrameRange> Ranges = Performance->GetPipelineFrameRangesArray();
    const int32 RangeIndex = Performance->GetPipelineFrameRange();
    float StageFraction = 0.0f;
    if (Ranges.IsValidIndex(RangeIndex) && Ranges[RangeIndex].EndFrame > Ranges[RangeIndex].StartFrame)
    {
        StageFraction = FMath::Clamp(static_cast<float>(InFrame - Ranges[RangeIndex].StartFrame) / static_cast<float>(Ranges[RangeIndex].EndFrame - Ranges[RangeIndex].StartFrame), 0.0f, 1.0f);
    }
    // Completion sets it to 1; until then it stays short of it.
    GetProgressState()->Raise(FMath::Min((static_cast<float>(Value.StageReports.Num()) + StageFraction) / static_cast<float>(TotalStages), 0.99f));
}

bool UMetaHumanPerformanceProcessingAsyncResult::TickCancel(float InDeltaTime)
{
    if (!bFinished && !bCancelRequested && ShouldCancel())
    {
        bCancelRequested = true;
        CancelPerformance();
    }
    return !bFinished;
}

void UMetaHumanPerformanceProcessingAsyncResult::StopTracking()
{
#if WITH_EDITOR
    if (IsValid(Performance))
    {
        Performance->OnFrameProcessed().RemoveAll(this);
    }
#endif
    FTSTicker::RemoveTicker(CancelTickerHandle);
    CancelTickerHandle.Reset();
}

void UMetaHumanPerformanceProcessingAsyncResult::SetStartTimeSeconds(double InStartTimeSeconds)
{
    StartTimeSeconds = InStartTimeSeconds;
    StageStartTimeSeconds = InStartTimeSeconds;
}

void UMetaHumanPerformanceProcessingAsyncResult::SetStageStartTimeSeconds(double InStageStartTimeSeconds)
{
    StageStartTimeSeconds = InStageStartTimeSeconds;
}

void UMetaHumanPerformanceProcessingAsyncResult::AttachPerformance(UMetaHumanPerformance* InPerformance)
{
    Performance = InPerformance;
    if (IsValid(InPerformance))
    {
        InPerformance->AddToRoot();
    }
}

void UMetaHumanPerformanceProcessingAsyncResult::HandleStageFinished(int32 InStage)
{
    FMetaHumanPerformanceStageReport& Report = Value.StageReports.AddDefaulted_GetRef();
    Report.StageLabel = UE::MetaHumanAnimatorScripting::Private::ResolveStageLabel(Performance, InStage);
    if (IsValid(Performance))
    {
        const TArray<FFrameRange> PipelineRanges = Performance->GetPipelineFrameRangesArray();
        const int32 RangeIndex = Performance->GetPipelineFrameRange();
        if (PipelineRanges.IsValidIndex(RangeIndex))
        {
            Report.FrameRange = PipelineRanges[RangeIndex];
        }
    }
    Report.DurationSeconds = FPlatformTime::Seconds() - StageStartTimeSeconds;
    StageStartTimeSeconds = FPlatformTime::Seconds();
}

void UMetaHumanPerformanceProcessingAsyncResult::HandleProcessingFinished(TSharedPtr<const UE::MetaHuman::Pipeline::FPipelineData> InPipelineData)
{
    // The pipeline broadcasts this delegate for both success and failure, so the exit status is the
    // only thing that distinguishes them. Treating the callback itself as success reports every
    // pipeline failure to the caller as a completed solve.
    const UE::MetaHuman::Pipeline::EPipelineExitStatus ExitStatus = InPipelineData.IsValid()
        ? InPipelineData->GetExitStatus()
        : UE::MetaHuman::Pipeline::EPipelineExitStatus::Unknown;

    EMetaHumanPerformanceErrorCode ClassifiedCode = UE::MetaHumanAnimatorScripting::Private::ClassifyPipelineExitStatus(ExitStatus);
    // Canceling can make a node fail its start, such as the tongue solver, which solves the whole audio as it starts.
    // The pipeline reports that as a start error, but the cancel is what stopped it. Other failures stay failures.
    if (bCancelRequested && ClassifiedCode == EMetaHumanPerformanceErrorCode::PipelineStartFailed)
    {
        ClassifiedCode = EMetaHumanPerformanceErrorCode::PipelineAborted;
    }
    const bool bPipelineSucceeded = ClassifiedCode == EMetaHumanPerformanceErrorCode::None;

    // A pipeline that failed or was canceled completes the call with a classified error, which names the stage it
    // stopped in, the failing node, and the Performance it leaves behind with incomplete animation.
    if (!bPipelineSucceeded)
    {
        const FString NodeName = InPipelineData.IsValid() && !InPipelineData->GetErrorNodeName().IsEmpty()
            ? InPipelineData->GetErrorNodeName()
            : TEXT("Unknown");
        const FString NodeMessage = InPipelineData.IsValid() && !InPipelineData->GetErrorMessage().IsEmpty()
            ? InPipelineData->GetErrorMessage()
            : TEXT("Unknown");
        const int32 NodeCode = InPipelineData.IsValid() ? InPipelineData->GetErrorNodeCode() : 0;

        // The pipeline stops at its first failure, so the last stage that reported is the one it was in.
        const UEnum* StageEnum = StaticEnum<EMetaHumanPerformanceStage>();
        const FString StageName = (Value.StageReports.Num() > 0 && StageEnum != nullptr)
            ? StageEnum->GetNameStringByValue(static_cast<int64>(Value.StageReports.Last().StageLabel))
            : TEXT("Unknown");
        const FString PerformanceName = IsValid(Performance) ? Performance->GetPathName() : FString(TEXT("None"));

        const TCHAR* NextAction = nullptr;
        if (ClassifiedCode == EMetaHumanPerformanceErrorCode::PipelineStartFailed)
        {
            NextAction = TEXT("The pipeline was rejected before processing began, so no frames were solved. Report the node and code to the user; retrying with the same inputs fails identically.");
        }
        else if (ClassifiedCode == EMetaHumanPerformanceErrorCode::PipelineAborted)
        {
            NextAction = TEXT("Processing was canceled before it finished. Nothing is wrong with the inputs. The Performance was created and is preserved, but its animation is incomplete. Tell the user it was canceled. Do not retry or re-invoke this tool unless the user explicitly asks to run it again.");
        }
        else
        {
            NextAction = TEXT("Report the stage, node, and code to the user. The Performance was created and is preserved, but its animation is incomplete; retrying with the same inputs fails identically.");
        }

        Fail(ClassifiedCode,
            FString::Printf(TEXT("Stage=%s; Node=%s; Code=%d; Message=%s; Performance=%s."), *StageName, *NodeName, NodeCode, *NodeMessage, *PerformanceName),
            NextAction);
        return;
    }

    FMetaHumanPerformanceGenerationResult CompletedValue = Value;
    CompletedValue.AnimationDataStatus = IsValid(Performance) && Performance->ContainsAnimationDataType(EFrameAnimationDataType::Any)
        ? EMetaHumanPerformanceAnimationStatus::Produced
        : EMetaHumanPerformanceAnimationStatus::NoValidAnimationData;
    CompletedValue.TotalDurationSeconds = FPlatformTime::Seconds() - StartTimeSeconds;

    if (!IsValid(Performance))
    {
        Complete(MoveTemp(CompletedValue));
        return;
    }

    CompletedValue.PerformanceAssetPath = FSoftObjectPath(Performance.Get());
    CompletedValue.ResolvedInputType = Performance->InputType;
    FMetaHumanPerformanceDiagnostics& Diagnostics = CompletedValue.Diagnostics.Emplace();

    TArray<FString> DiagnosticsIssue;

    int64 NumEligibleFaceFrames = 0;
    FString& FaceAnimationSummary = DiagnosticsIssue.AddDefaulted_GetRef();
    UE::MetaHumanAnimatorScripting::Private::GetNumberOfFramesWithFaceAnimationAndSummary(
        Performance,
        Diagnostics.FramesWithAnimationData,
        NumEligibleFaceFrames,
        FaceAnimationSummary);

    int64 NumEligibleBodyFrames = 0;
    const bool bBodyProcessingExpected = Performance->InputType == EDataInputType::MonoFootage && Performance->bBodyTracking && UE::MetaHumanAnimatorScripting::Private::IsBodySolveAvailable();
    if (bBodyProcessingExpected)
    {
        FString& BodyAnimationSummary = DiagnosticsIssue.AddDefaulted_GetRef();
        UE::MetaHumanAnimatorScripting::Private::GetNumberOfFramesWithBodyAnimationAndSummary(
            Performance,
            Diagnostics.FramesWithBodyAnimationData,
            NumEligibleBodyFrames,
            BodyAnimationSummary);
    }

    if (Performance->InputType == EDataInputType::DepthFootage && !Performance->bSkipDiagnostics && UE::MetaHumanAnimatorScripting::Private::IsDepthSolveAvailable())
    {
        FText DepthAnimationSummary;

        // UMetaHumanPerformance owns the depth thresholds (face coverage, face width, scale-vs-Identity)
        // and reduces its per-frame DepthMapDiagnosticResults against them, so the reduced verdict and its
        // remedy text are reported here rather than the raw per-frame array.
        Diagnostics.bDepthDiagnosticsIndicateIssue = Performance->DiagnosticsIndicatesProcessingIssue(DepthAnimationSummary);
        if (!DepthAnimationSummary.IsEmptyOrWhitespace())
        {
            DiagnosticsIssue.Add(DepthAnimationSummary.ToString());
        }
    }

    // Each contributor above reserves its slot up front but may leave it empty when it has nothing to
    // report. Joining those empty slots would emit bare separator newlines and make Summary non-empty
    // for a clean solve, breaking the documented "empty means no warning was produced" contract.
    DiagnosticsIssue.RemoveAll([](const FString& Issue)
    {
        return Issue.TrimStartAndEnd().IsEmpty();
    });

    Diagnostics.Summary = FString::Join(DiagnosticsIssue, TEXT("\n"));

    // ContainsAnimationDataType(Any) above is satisfied by a single solved frame, so a solve that found a face on a
    // handful of frames is otherwise reported identically to a fully clean one. Where the face diagnostics ran they
    // hold the real per-frame count, so use it to separate a complete solve from a partial one. Only ever refines
    // Produced downward to PartiallyProduced here - NoValidAnimationData above already covers the "nothing at all"
    // case, including combined solves (e.g. MonoFootage with both face and body) where body alone still counts as
    // valid data.
    if (CompletedValue.AnimationDataStatus == EMetaHumanPerformanceAnimationStatus::Produced
        && UE::MetaHumanAnimatorScripting::Private::IsFaceProcessingExpected(Performance)
        && Performance->EndFrameToProcess > Performance->StartFrameToProcess
        && NumEligibleFaceFrames > 0
        && Diagnostics.FramesWithAnimationData < NumEligibleFaceFrames)
    {
        CompletedValue.AnimationDataStatus = EMetaHumanPerformanceAnimationStatus::PartiallyProduced;
    }
    // A body-only solve has no face counts, so its body counts decide in the same way.
    if (CompletedValue.AnimationDataStatus == EMetaHumanPerformanceAnimationStatus::Produced
        && !UE::MetaHumanAnimatorScripting::Private::IsFaceProcessingExpected(Performance)
        && bBodyProcessingExpected
        && NumEligibleBodyFrames > 0
        && Diagnostics.FramesWithBodyAnimationData < NumEligibleBodyFrames)
    {
        CompletedValue.AnimationDataStatus = EMetaHumanPerformanceAnimationStatus::PartiallyProduced;
    }

    Complete(MoveTemp(CompletedValue));
}

void UMetaHumanPerformanceProcessingAsyncResult::Complete(FMetaHumanPerformanceGenerationResult InValue)
{
    if (bFinished)
    {
        return;
    }
    bFinished = true;
    Notifier.Reset();
    StopTracking();
#if WITH_EDITOR
    if (IsValid(Performance))
    {
        Performance->OnStageProcessingFinished().RemoveAll(this);
        Performance->OnProcessingFinished().RemoveAll(this);
    }
#endif
    GetProgressState()->Set(1.0f);
    MaybeBroadcastSuccessfulCompletion(MoveTemp(InValue), Value);
    if (IsValid(Performance))
    {
        Performance->RemoveFromRoot();
    }
    RemoveFromRoot();
}

void UMetaHumanPerformanceProcessingAsyncResult::Fail(EMetaHumanPerformanceErrorCode InErrorCode, const FString& InDetail, const FString& InNextAction, const FString& InFieldName)
{
    if (bFinished)
    {
        return;
    }
    bFinished = true;
    Notifier.Reset();
    StopTracking();
#if WITH_EDITOR
    if (IsValid(Performance))
    {
        Performance->OnStageProcessingFinished().RemoveAll(this);
        Performance->OnProcessingFinished().RemoveAll(this);
    }
#endif
    SetError(UE::MetaHumanAnimatorScripting::Private::MakePerformanceError(InErrorCode, InDetail, InNextAction, InFieldName));
    if (IsValid(Performance))
    {
        Performance->RemoveFromRoot();
    }
    RemoveFromRoot();
}

void UMetaHumanPerformanceProcessingAsyncResult::CancelPerformance()
{
	if (bFinished)
	{
		return;
	}

	if (IsValid(Performance))
	{
		Performance->CancelPipeline();
	}
}

#undef LOCTEXT_NAMESPACE
