// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimMixerBakeEvaluation.h"

#include "AnimMixerBakeSession.h"
#include "Evaluation/MovieSceneSequenceHierarchy.h"
#include "HAL/ThreadSafeCounter.h"
#include "Systems/MovieSceneRootMotionSystem.h"

namespace UE::MovieScene::AnimMixerBakeEvaluation
{

static FThreadSafeCounter GBakeScopeIDCounter;

int32 NextBakeScopeID()
{
	return GBakeScopeIDCounter.Increment();
}

#if WITH_DEV_AUTOMATION_TESTS
int32 GetBakeScopeCounterForTesting()
{
	return GBakeScopeIDCounter.GetValue();
}
#endif

/**
 * A bake evaluates through the loop and cross-section anchors in the track's accumulated-offset cache, which an edit
 * marks out of date until the next rebuild. Rebuild a dirty cache before baking, as the mixer system does after a
 * normal evaluation, so a bake sees the sequence as it is. Skipped while a bake is already active, as the mixer
 * system skips it: the rebuild bakes, and its scopes would save and restore the outer bake's target. The rebuild
 * clears the dirty flag before it bakes, so its own bakes do not rebuild again. Also skipped when the sequence does
 * not resolve, where the rebuild could not bake and would leave an empty cache marked current.
 */
static void RebuildDirtyAnchors(UMovieSceneEntitySystemLinker* Linker, const FBakeSequenceRef& SequenceRef, UMovieSceneAnimationMixerTrack* MixerTrack)
{
	if (!Linker || !MixerTrack || !MixerTrack->HasDirtyAccumulatedOffsetCache() || !FBakeTimeSpace::Make(Linker, SequenceRef).IsValid())
	{
		return;
	}
	if (const UMovieSceneMixerBakeTargetSystem* BakeSystem = Linker->FindSystem<UMovieSceneMixerBakeTargetSystem>())
	{
		if (BakeSystem->bBakeActive)
		{
			return;
		}
	}
	MixerTrack->RebuildDirtyAccumulatedOffsetCache(Linker, SequenceRef);
}

FBakeTimeSpace FBakeTimeSpace::Make(
	UMovieSceneEntitySystemLinker* Linker,
	const FBakeSequenceRef& SequenceRef)
{
	FBakeTimeSpace Result;

	const FRootInstanceHandle RootInstanceHandle = SequenceRef.RootInstanceHandle;

	FInstanceRegistry* Registry = Linker ? Linker->GetInstanceRegistry() : nullptr;
	if (!Registry || !RootInstanceHandle.IsValid() || !Registry->IsHandleValid(RootInstanceHandle))
	{
		return Result;
	}

	Result.RootInstanceHandle = RootInstanceHandle;
	Result.bIsValid = true;

	if (SequenceRef.SequenceID == MovieSceneSequenceID::Root)
	{
		Result.bIsRootSequence = true;
		return Result;
	}

	const FSequenceInstance& RootInstance = Registry->GetInstance(RootInstanceHandle);
	const FMovieSceneSequenceHierarchy* Hierarchy = RootInstance.GetSharedPlaybackState()->GetHierarchy();
	const FMovieSceneSubSequenceData* SubData = Hierarchy ? Hierarchy->FindSubData(SequenceRef.SequenceID) : nullptr;
	if (!SubData)
	{
		return FBakeTimeSpace();
	}

	Result.RootToLocal = SubData->RootToSequenceTransform;
	Result.LocalToRoot = Result.RootToLocal.Inverse();
	Result.PlayedLocalRange = SubData->PlayRange.Value;

	Result.HarvestBreadcrumbs(Registry);
	return Result;
}

void FBakeTimeSpace::HarvestBreadcrumbs(FInstanceRegistry* Registry)
{
	// Transforming the current root time forwards leaves behind the trail that identifies which
	// loop iteration the sequence is currently on, which is what lets the inverse pick between
	// solutions.
	const FFrameTime CurrentRootTime = Registry->GetContext(RootInstanceHandle).GetTime();
	FTransformTimeParams HarvestParams;
	HarvestParams.HarvestBreadcrumbs(Breadcrumbs);
	RootToLocal.TransformTime(CurrentRootTime, HarvestParams);
}

TOptional<FFrameTime> FBakeTimeSpace::ToRootTime(FFrameTime LocalTime) const
{
	if (!bIsValid)
	{
		return TOptional<FFrameTime>();
	}
	if (bIsRootSequence)
	{
		return LocalTime;
	}

	// The inverse knows nothing about how much of the sub-sequence its parent section plays, and a
	// time outside that range bakes empty, which reads as a valid identity transform.
	FFrameTime EffectiveTime = LocalTime;

	if (!PlayedLocalRange.IsEmpty())
	{
		if (PlayedLocalRange.HasLowerBound() && LocalTime.FrameNumber < PlayedLocalRange.GetLowerBoundValue())
		{
			return TOptional<FFrameTime>();
		}
		else if (PlayedLocalRange.HasUpperBound() && LocalTime.FrameNumber >= PlayedLocalRange.GetUpperBoundValue())
		{
			// The range is half-open but a whole-range bake samples its end bound, so hold the last
			// played instant rather than leaving the final key on the reference pose.
			if (LocalTime.FrameNumber > PlayedLocalRange.GetUpperBoundValue())
			{
				return TOptional<FFrameTime>();
			}
			EffectiveTime = FFrameTime(PlayedLocalRange.GetUpperBoundValue() - 1);
		}
	}

	return LocalToRoot.TryTransformTime(EffectiveTime, Breadcrumbs);
}

FBakeEvaluationScope::FBakeEvaluationScope(
	UMovieSceneEntitySystemLinker* InLinker,
	FInstanceHandle InInstanceHandle,
	UMovieSceneAnimationMixerTrack* InMixerTrack,
	const FBakeFilter& Filter)
	: Linker(InLinker)
	, InstanceHandle(InInstanceHandle)
	, MixerTrack(InMixerTrack)
{
	Runner = &Linker->GetRunner().Get();
	check(Runner);

	// Save original context
	FInstanceRegistry* Registry = Linker->GetInstanceRegistry();
	OriginalContext = Registry->GetContext(InstanceHandle);

	// Save original target, then swap to a bake target carrying the filter.
	OriginalTarget = MixerTrack->MixedAnimationTarget;

	SetFilter(Filter);

	// Activate the bake target system
	BakeSystem = Linker->FindSystem<UMovieSceneMixerBakeTargetSystem>();
	if (!BakeSystem)
	{
		BakeSystem = Linker->LinkSystem<UMovieSceneMixerBakeTargetSystem>();
	}
	check(BakeSystem);
	BakeSystem->bBakeActive = true;
	BakeSystem->BakedResults.Reset();

	// Reset so the bake does not inherit node state from playback or from the previous bake.
	ResetForIndependentSample();
}

FBakeEvaluationScope::~FBakeEvaluationScope()
{
	// Deactivate bake
	BakeSystem->bBakeActive = false;
	BakeSystem->BakeDeltaTime = 0.0f;
	BakeSystem->ResetNodeEvaluators();

	// Restore original target
	MixerTrack->MixedAnimationTarget = OriginalTarget;

	// Force full entity re-import so entities pick up the restored original target
	InvalidateEntities();

	// Re-evaluate at the original time to restore current-frame state.
	// This uses the full flush (including Finalization) since we need the
	// original target systems to re-apply to the mesh.
	Runner->QueueUpdate(OriginalContext, InstanceHandle);
	Runner->Flush();
}

void FBakeEvaluationScope::SetFilter(const FBakeFilter& Filter)
{
	if (CurrentFilter.IsSet() && CurrentFilter.GetValue() == Filter)
	{
		return;
	}
	CurrentFilter = Filter;

	FMovieSceneMixerBakeTarget BakeTarget;
	BakeTarget.ScopeID = NextBakeScopeID();
	BakeTarget.Filter = Filter;

	// When the bake includes root motion conversion, capture the
	// animation-space root alongside the world-space result.
	CaptureTarget.Reset();
	CaptureAccumTarget.Reset();
	CaptureRootMotionTarget.Reset();
	if (!Filter.bSkipRootMotionConversion)
	{
		CaptureTarget = MakeShared<FTransform>(FTransform::Identity);
		BakeTarget.Filter.CaptureAnimSpaceRoot = CaptureTarget;

		CaptureAccumTarget = MakeShared<FTransform>(FTransform::Identity);
		BakeTarget.Filter.CaptureAnimSpaceAccumulated = CaptureAccumTarget;

		CaptureRootMotionTarget = MakeShared<FMovieSceneMixerRootMotionCapture>();
		BakeTarget.Filter.CaptureRootMotion = CaptureRootMotionTarget;
	}

	MixerTrack->MixedAnimationTarget =
		TInstancedStruct<FMovieSceneMixedAnimationTarget>::Make<FMovieSceneMixerBakeTarget>(MoveTemp(BakeTarget));

	InvalidateEntities();
}

void FBakeEvaluationScope::ResetForIndependentSample()
{
	BakeSystem->BakeDeltaTime = 0.0f;
	BakeSystem->ResetNodeEvaluators();
	BakeSystem->BakedResults.Reset();
	InvalidateEntities();
}

void FBakeEvaluationScope::InvalidateEntities()
{
	FInstanceRegistry* Registry = Linker->GetInstanceRegistry();
	if (Registry->IsHandleValid(InstanceHandle))
	{
		FSequenceInstance& Instance = Registry->MutateInstance(InstanceHandle);
		Instance.InvalidateCachedData();
	}
}

void FBakeEvaluationScope::SetSampleInterval(FFrameTime RootFrameStep)
{
	BakeSystem->BakeDeltaTime = OriginalContext.GetFrameRate().AsSeconds(RootFrameStep);
}

FBakeResult FBakeEvaluationScope::FlushAtTime(FFrameTime Time)
{
	FFrameRate FrameRate = OriginalContext.GetFrameRate();
	FMovieSceneEvaluationRange Range(Time, FrameRate);
	FMovieSceneContext BakeContext(Range, EMovieScenePlayerStatus::Jumping);
	BakeContext.SetHasJumped(true);
	BakeContext.SetIsSilent(true);

	int32 ResultIndexBefore = BakeSystem->BakedResults.Num();

	// The capture buffers live for the whole scope, so a sample whose conversion task never runs
	// would otherwise read back whatever the previous sample wrote.
	const FTransform NotWrittenSentinel(FQuat::Identity, FVector(TNumericLimits<double>::Max()));
	if (CaptureTarget)
	{
		*CaptureTarget = NotWrittenSentinel;
	}
	if (CaptureAccumTarget)
	{
		*CaptureAccumTarget = NotWrittenSentinel;
	}
	if (CaptureRootMotionTarget)
	{
		*CaptureRootMotionTarget = FMovieSceneMixerRootMotionCapture();
	}

	Runner->QueueUpdate(BakeContext, InstanceHandle);
	Runner->Flush();

	FBakeResult Result;
	Result.Time = Time;
	if (BakeSystem->BakedResults.Num() > ResultIndexBefore)
	{
		UMovieSceneMixerBakeTargetSystem::FBakedResult& Baked = BakeSystem->BakedResults.Last();
		Result.RootMotionTransform = Baked.RootMotionTransform;
		Result.RefPoseHandle = MoveTemp(Baked.RefPoseHandle);
		Result.Pose = MoveTemp(Baked.Pose);
		Result.Curves = MoveTemp(Baked.Curves);
		Result.Attributes = MoveTemp(Baked.Attributes);
	}

	// When capture is active, the conversion task wrote the pre-conversion
	// value. Otherwise (bSkipRootMotionConversion), the result is already
	// in animation space.
	if (CaptureTarget && !CaptureTarget->Equals(NotWrittenSentinel))
	{
		Result.AnimationSpaceRootMotion = *CaptureTarget;
	}
	else
	{
		Result.AnimationSpaceRootMotion = Result.RootMotionTransform;
	}

	if (CaptureAccumTarget && !CaptureAccumTarget->Equals(NotWrittenSentinel))
	{
		Result.AnimSpaceAccumulatedTransform = *CaptureAccumTarget;
	}

	if (CaptureRootMotionTarget && CaptureRootMotionTarget->bWritten)
	{
		Result.AnimRootToWorld = CaptureRootMotionTarget->AnimRootToWorld;
		Result.RenderedRootTransform = CaptureRootMotionTarget->ToRenderedRoot(Result.RootMotionTransform);
		Result.bComponentSpaceRoot = CaptureRootMotionTarget->bComponentSpaceRoot;
	}
	else
	{
		Result.RenderedRootTransform = Result.RootMotionTransform;
	}

	return Result;
}

FBakeSession::FBakeSession(
	UMovieSceneEntitySystemLinker* InLinker,
	const FBakeSequenceRef& SequenceRef,
	UMovieSceneAnimationMixerTrack* InMixerTrack)
	: Linker(InLinker)
	, MixerTrack(InMixerTrack)
	, TimeSpace(FBakeTimeSpace::Make(InLinker, SequenceRef))
{
	RebuildDirtyAnchors(InLinker, SequenceRef, InMixerTrack);
}

bool FBakeSession::IsValid() const
{
	return Linker && MixerTrack && TimeSpace.IsValid();
}

FBakeResult FBakeSession::EvaluateAtTime(FFrameTime Time, const FBakeFilter& Filter)
{
	return SampleAtRootTime(TimeSpace.ToRootTime(Time), Time, Filter);
}

FBakeResult FBakeSession::EvaluateAtFirstPlayedTime(FFrameTime Time, const FBakeFilter& Filter)
{
	const TOptional<FFrameTime> FirstPlayed = TimeSpace.GetFirstPlayedTime();
	const FFrameTime EffectiveTime = (FirstPlayed.IsSet() && Time < FirstPlayed.GetValue())
		? FirstPlayed.GetValue()
		: Time;

	return SampleAtRootTime(TimeSpace.ToRootTime(EffectiveTime), EffectiveTime, Filter);
}

FBakeResult FBakeSession::SampleAtRootTime(TOptional<FFrameTime> RootTime, FFrameTime ResultTime, const FBakeFilter& Filter)
{
	if (!IsValid() || !RootTime.IsSet())
	{
		return FBakeResult{ ResultTime };
	}

	if (!Scope.IsSet())
	{
		Scope.Emplace(Linker, TimeSpace.GetBakeInstanceHandle(), MixerTrack, Filter);
	}
	else
	{
		Scope->SetFilter(Filter);
	}

	Scope->ResetForIndependentSample();

	FBakeResult Result = Scope->FlushAtTime(RootTime.GetValue());
	Result.Time = ResultTime;
	return Result;
}

static FBakeResult EvaluateAtTimeIn(
	UMovieSceneEntitySystemLinker* Linker,
	const FBakeTimeSpace& TimeSpace,
	UMovieSceneAnimationMixerTrack* MixerTrack,
	FFrameTime Time,
	const FBakeFilter& Filter)
{
	const TOptional<FFrameTime> RootTime = TimeSpace.ToRootTime(Time);
	if (!Linker || !MixerTrack || !TimeSpace.IsValid() || !RootTime.IsSet())
	{
		return FBakeResult{ Time };
	}

	FBakeEvaluationScope Scope(Linker, TimeSpace.GetBakeInstanceHandle(), MixerTrack, Filter);

	FBakeResult Result = Scope.FlushAtTime(RootTime.GetValue());

	// Report back in the caller's space so sample times stay comparable to the times it asked for.
	Result.Time = Time;
	return Result;
}

FBakeResult EvaluateAtTime(
	UMovieSceneEntitySystemLinker* Linker,
	const FBakeSequenceRef& SequenceRef,
	UMovieSceneAnimationMixerTrack* MixerTrack,
	FFrameTime Time,
	const FBakeFilter& Filter)
{
	RebuildDirtyAnchors(Linker, SequenceRef, MixerTrack);
	return EvaluateAtTimeIn(
		Linker,
		FBakeTimeSpace::Make(Linker, SequenceRef),
		MixerTrack, Time, Filter);
}


FBakeResult EvaluateAtFirstPlayedTime(
	UMovieSceneEntitySystemLinker* Linker,
	const FBakeSequenceRef& SequenceRef,
	UMovieSceneAnimationMixerTrack* MixerTrack,
	FFrameTime Time,
	const FBakeFilter& Filter)
{
	RebuildDirtyAnchors(Linker, SequenceRef, MixerTrack);
	const FBakeTimeSpace TimeSpace =
		FBakeTimeSpace::Make(Linker, SequenceRef);
	const TOptional<FFrameTime> FirstPlayed = TimeSpace.GetFirstPlayedTime();

	const FFrameTime EffectiveTime = (FirstPlayed.IsSet() && Time < FirstPlayed.GetValue())
		? FirstPlayed.GetValue()
		: Time;

	return EvaluateAtTimeIn(Linker, TimeSpace, MixerTrack, EffectiveTime, Filter);
}

static TArray<FBakeResult> EvaluateRangeIn(
	UMovieSceneEntitySystemLinker* Linker,
	const FBakeTimeSpace& TimeSpace,
	UMovieSceneAnimationMixerTrack* MixerTrack,
	FFrameTime StartTime,
	FFrameTime FrameStep,
	int32 NumSamples,
	const FBakeFilter& Filter)
{
	TArray<FBakeResult> Results;

	if (!Linker || !MixerTrack || !TimeSpace.IsValid() || NumSamples <= 0)
	{
		return Results;
	}

	Results.Reserve(NumSamples);

	FBakeEvaluationScope Scope(Linker, TimeSpace.GetBakeInstanceHandle(), MixerTrack, Filter);

	// The step is in the sequence's own time, while the nodes advance on root time. A sub-sequence
	// playing at a rate, or on a different tick resolution, covers a different amount of root time per
	// step, so the interval is measured between the root times of consecutive samples.
	TOptional<FFrameTime> PreviousRootTime;

	// The interval last measured, for a sample whose neighbour falls outside the played range and so
	// has no root time to measure against. The step itself is in local time and would be the wrong unit.
	TOptional<FFrameTime> LastRootInterval;

	FFrameTime CurrentTime = StartTime;
	for (int32 SampleIndex = 0; SampleIndex < NumSamples; ++SampleIndex)
	{
		const TOptional<FFrameTime> RootTime = TimeSpace.ToRootTime(CurrentTime);
		if (RootTime.IsSet())
		{
			// The first sample has nothing behind it, so it takes the interval to the one ahead.
			const TOptional<FFrameTime> IntervalEnd = PreviousRootTime.IsSet() ? RootTime : TimeSpace.ToRootTime(CurrentTime + FrameStep);
			const FFrameTime IntervalStart = PreviousRootTime.IsSet() ? PreviousRootTime.GetValue() : RootTime.GetValue();
			if (IntervalEnd.IsSet())
			{
				LastRootInterval = IntervalEnd.GetValue() - IntervalStart;
			}
			Scope.SetSampleInterval(LastRootInterval.IsSet() ? LastRootInterval.GetValue() : FrameStep);

			FBakeResult& Result = Results.Add_GetRef(Scope.FlushAtTime(RootTime.GetValue()));
			Result.Time = CurrentTime;
		}
		else
		{
			// Keep the array aligned with the requested samples so callers can index by sample.
			Results.Add(FBakeResult{ CurrentTime });
		}
		PreviousRootTime = RootTime;
		CurrentTime += FrameStep;
	}

	return Results;
}

TArray<FBakeResult> EvaluateRange(
	UMovieSceneEntitySystemLinker* Linker,
	const FBakeSequenceRef& SequenceRef,
	UMovieSceneAnimationMixerTrack* MixerTrack,
	FFrameTime StartTime,
	FFrameTime FrameStep,
	int32 NumSamples,
	const FBakeFilter& Filter)
{
	RebuildDirtyAnchors(Linker, SequenceRef, MixerTrack);
	return EvaluateRangeIn(
		Linker, FBakeTimeSpace::Make(Linker, SequenceRef),
		MixerTrack, StartTime, FrameStep, NumSamples, Filter);
}


} // namespace UE::MovieScene::AnimMixerBakeEvaluation
