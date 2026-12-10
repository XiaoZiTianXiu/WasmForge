// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimMixerBakeEvaluation.h"
#include "EntitySystem/MovieSceneEntitySystemLinker.h"
#include "EntitySystem/MovieSceneEntitySystemRunner.h"
#include "EntitySystem/MovieSceneInstanceRegistry.h"
#include "EntitySystem/MovieSceneSequenceInstance.h"
#include "Evaluation/MovieScenePlayback.h"
#include "MovieSceneAnimationMixerTrack.h"
#include "MovieSceneTransformTypes.h"
#include "Misc/Optional.h"
#include "StructUtils/InstancedStruct.h"
#include "Systems/MovieSceneMixerBakeTargetSystem.h"

namespace UE::MovieScene::AnimMixerBakeEvaluation
{

// Returns a new ID for a bake target put on a track.
int32 NextBakeScopeID();

/**
 * Maps times in a sequence's own space to the root-space times a bake must run in, since the runner
 * only accepts update requests for root instances. The breadcrumb trail is taken at the current
 * playhead, so a local time with several root solutions resolves to the nearest one.
 */
struct FBakeTimeSpace
{
	/** Reads its transform from the compiled hierarchy, so a sequence the playhead is not currently
	 *  inside still maps. */
	static FBakeTimeSpace Make(UMovieSceneEntitySystemLinker* Linker, const FBakeSequenceRef& SequenceRef);

	/** Always a root instance. */
	FInstanceHandle GetBakeInstanceHandle() const
	{
		return RootInstanceHandle;
	}

	/** False for a sequence that has not been evaluated yet. */
	bool IsValid() const
	{
		return bIsValid && RootInstanceHandle.IsValid();
	}

	/** Unset when the time is not reachable from the root, which happens when it falls outside a
	 *  loop or a clamp somewhere in the sub-sequence chain. */
	TOptional<FFrameTime> ToRootTime(FFrameTime LocalTime) const;

	/** The first instant of the sequence its parent section plays. Unset when the whole sequence
	 *  plays. */
	TOptional<FFrameTime> GetFirstPlayedTime() const
	{
		if (PlayedLocalRange.IsEmpty() || !PlayedLocalRange.HasLowerBound())
		{
			return TOptional<FFrameTime>();
		}
		return FFrameTime(PlayedLocalRange.GetLowerBoundValue());
	}

private:
	void HarvestBreadcrumbs(FInstanceRegistry* Registry);

	FInstanceHandle RootInstanceHandle;
	FMovieSceneSequenceTransform RootToLocal;
	FMovieSceneInverseSequenceTransform LocalToRoot;

	/** Trail taken at the current playhead, so a time with several solutions picks the nearest one. */
	FMovieSceneTransformBreadcrumbs Breadcrumbs;

	/** How much of the sequence its parent section plays, in the sequence's own space. */
	TRange<FFrameNumber> PlayedLocalRange = TRange<FFrameNumber>::Empty();
	bool bIsValid = false;
	bool bIsRootSequence = false;
};

// Saves the mixer track's target and bake system state on construction, and restores them and
// re-evaluates at the original time on destruction.
struct FBakeEvaluationScope
{
	UE_NONCOPYABLE(FBakeEvaluationScope);

	UMovieSceneEntitySystemLinker* Linker;
	FInstanceHandle InstanceHandle;
	UMovieSceneAnimationMixerTrack* MixerTrack;
	UMovieSceneMixerBakeTargetSystem* BakeSystem;
	FMovieSceneEntitySystemRunner* Runner;
	FMovieSceneContext OriginalContext;
	TInstancedStruct<FMovieSceneMixedAnimationTarget> OriginalTarget;
	TSharedPtr<FTransform> CaptureTarget;
	TSharedPtr<FTransform> CaptureAccumTarget;
	TSharedPtr<FMovieSceneMixerRootMotionCapture> CaptureRootMotionTarget;

	// The filter on the bake target, unset until the first SetFilter.
	TOptional<FBakeFilter> CurrentFilter;

	FBakeEvaluationScope(
		UMovieSceneEntitySystemLinker* InLinker,
		FInstanceHandle InInstanceHandle,
		UMovieSceneAnimationMixerTrack* InMixerTrack,
		const FBakeFilter& Filter);

	~FBakeEvaluationScope();

	// Puts a bake target carrying Filter on the track and re-imports, unless it already carries an
	// equal one. The filter reaches the mixer through entity import.
	void SetFilter(const FBakeFilter& Filter);

	// Clears the delta time, node state and captured results, and re-imports entities, so the next
	// sample starts as it would in a new scope.
	void ResetForIndependentSample();

	// Sets the gap to the next bake sample in the root sequence's time, so stateful nodes advance as
	// they would during playback instead of seeing no time pass.
	void SetSampleInterval(FFrameTime RootFrameStep);

	// Evaluates at a single time, capturing the bake result. Silent and jumped, so events and other
	// side effects are suppressed.
	FBakeResult FlushAtTime(FFrameTime Time);

private:
	// Invalidates the sequence instance's entity cache so the next import re-imports every entity.
	void InvalidateEntities();
};

// Takes several independent samples with the track's target swapped to a bake target once, restoring
// it when the session ends. Each sample starts from fresh node state; use EvaluateRange for samples
// that should carry state from one to the next.
class FBakeSession
{
public:
	FBakeSession(
		UMovieSceneEntitySystemLinker* InLinker,
		const FBakeSequenceRef& SequenceRef,
		UMovieSceneAnimationMixerTrack* InMixerTrack);

	FBakeSession(const FBakeSession&) = delete;
	FBakeSession& operator=(const FBakeSession&) = delete;

	// False when the sequence instance or track is gone; samples then return invalid results.
	bool IsValid() const;

	// As the free function EvaluateAtTime, sampled through this session's bake target.
	FBakeResult EvaluateAtTime(FFrameTime Time, const FBakeFilter& Filter = {});

	// As the free function EvaluateAtFirstPlayedTime, sampled through this session's bake target.
	FBakeResult EvaluateAtFirstPlayedTime(FFrameTime Time, const FBakeFilter& Filter = {});

private:
	FBakeResult SampleAtRootTime(TOptional<FFrameTime> RootTime, FFrameTime ResultTime, const FBakeFilter& Filter);

	UMovieSceneEntitySystemLinker* Linker;
	UMovieSceneAnimationMixerTrack* MixerTrack;
	FBakeTimeSpace TimeSpace;

	// Opened by the first sample.
	TOptional<FBakeEvaluationScope> Scope;
};

} // namespace UE::MovieScene::AnimMixerBakeEvaluation
