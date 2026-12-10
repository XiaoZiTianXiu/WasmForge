// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Animation/AnimCurveTypes.h"
#include "Animation/AttributesRuntime.h"
#include "UAFDataRegistryTypes.h"
#include "MovieSceneSequenceID.h"
#include "EntitySystem/MovieSceneSequenceInstanceHandle.h"
#include "LODPose.h"
#include "Misc/FrameTime.h"
#include "UObject/ObjectKey.h"

class UMovieSceneEntitySystemLinker;
class UMovieSceneAnimationMixerTrack;
class USkeletalMeshComponent;

namespace UE::MovieScene { struct FInstanceHandle; }
struct FMovieSceneMixerRootMotionCapture;

namespace UE::MovieScene::AnimMixerBakeEvaluation
{
// Names the sequence a set of bake times is expressed in.
//
// A sub-sequence only has a live instance while the playhead is inside the section that plays it, so
// the sequence is named by ID and paired with the root, which always exists. That lets a bake run
// with the playhead parked anywhere.
struct FBakeSequenceRef
{
	FRootInstanceHandle RootInstanceHandle;
	FMovieSceneSequenceID SequenceID = MovieSceneSequenceID::Root;

	bool IsValid() const
	{
		return RootInstanceHandle.IsValid();
	}
};

// Filter for controlling which mixer entries are included during bake evaluation.
struct FBakeFilter
{
	// If non-empty, only include entries whose EntityOwner matches
	TSet<FObjectKey> IncludeOnlySections;

	// Entries whose EntityOwner matches are excluded
	TSet<FObjectKey> ExcludeSections;

	// If >= 0, only entries with priority >= this value are included
	int32 MinPriority = -1;

	// If >= 0, only entries with priority <= this value are included
	int32 MaxPriority = -1;

	// When true, the ConvertRootMotionToWorldSpaceTask is omitted from the
	// evaluation program. The resulting RootMotionTransform will be in
	// animation space rather than world space.
	bool bSkipRootMotionConversion = false;

	// When set, the conversion task writes the pre-conversion animation-space
	// root here. Populated automatically by FBakeEvaluationScope.
	TSharedPtr<FTransform> CaptureAnimSpaceRoot;

	// When set, the conversion task writes the accumulated/initial-root transform the
	// offset is applied relative to here. Populated automatically by FBakeEvaluationScope.
	TSharedPtr<FTransform> CaptureAnimSpaceAccumulated;

	// When set, the conversion task writes how the anchored root reaches the rendered root, and where the root
	// renders, here. Populated automatically by FBakeEvaluationScope.
	TSharedPtr<FMovieSceneMixerRootMotionCapture> CaptureRootMotion;

	bool operator==(const FBakeFilter& Other) const
	{
		return IncludeOnlySections.Num() == Other.IncludeOnlySections.Num()
			&& IncludeOnlySections.Includes(Other.IncludeOnlySections)
			&& ExcludeSections.Num() == Other.ExcludeSections.Num()
			&& ExcludeSections.Includes(Other.ExcludeSections)
			&& MinPriority == Other.MinPriority
			&& MaxPriority == Other.MaxPriority
			&& bSkipRootMotionConversion == Other.bSkipRootMotionConversion
			&& CaptureAnimSpaceRoot == Other.CaptureAnimSpaceRoot
			&& CaptureAnimSpaceAccumulated == Other.CaptureAnimSpaceAccumulated
			&& CaptureRootMotion == Other.CaptureRootMotion;
	}
};

struct FBakeResult
{
	FFrameTime Time;
	FTransform RootMotionTransform = FTransform::Identity;
	FTransform AnimationSpaceRootMotion = FTransform::Identity;
	FTransform AnimSpaceAccumulatedTransform = FTransform::Identity;
	// How a change in the anchored animation-space root's translation moves the rendered root at Time, as a row-vector
	// matrix (see FMovieSceneMixerRootMotionCapture). Identity when the conversion was skipped.
	FMatrix AnimRootToWorld = FMatrix::Identity;
	// RootMotionTransform where it renders (see FMovieSceneMixerRootMotionCapture::ToRenderedRoot).
	FTransform RenderedRootTransform = FTransform::Identity;
	// Whether the root renders through the skeletal mesh component rather than as the world-space root.
	bool bComponentSpaceRoot = false;
	UE::UAF::FLODPoseHeap Pose;
	FBlendedHeapCurve Curves;
	UE::Anim::FHeapAttributeContainer Attributes;

	// Pose holds a raw pointer to the reference pose this handle owns, and the data registry drops
	// its own handle whenever the mesh's required bones change. Keep one here so a result stays
	// readable for as long as the caller holds it.
	UE::UAF::FDataHandle RefPoseHandle;

	bool IsValid() const { return Pose.IsValid(); }
};

#if WITH_DEV_AUTOMATION_TESTS
// Counts bake targets put on a track, one per scope and per filter change within a session.
MOVIESCENEANIMMIXER_API int32 GetBakeScopeCounterForTesting();
#endif

// Evaluate the mixer at a single time, capturing results through the bake target system.
// Temporarily swaps the track's target, sets a bake filter on the mixer system, then re-evaluates the
// ECS and restores original state.
// Time is in the space of the sequence SequenceRef names. A time the root never reaches yields a
// default-constructed result, so check IsValid() before using the pose.
MOVIESCENEANIMMIXER_API FBakeResult EvaluateAtTime(
	UMovieSceneEntitySystemLinker* Linker,
	const FBakeSequenceRef& SequenceRef,
	UMovieSceneAnimationMixerTrack* MixerTrack,
	FFrameTime Time,
	const FBakeFilter& Filter = {});

// As EvaluateAtTime, but a Time before the part of the sequence its parent section plays bakes the
// first instant that does play. For anchoring an accumulated-offset seed when a trimmed sub-section
// leaves the start of a section unplayed. Prefer EvaluateAtTime where a substituted pose would be
// silently wrong.
MOVIESCENEANIMMIXER_API FBakeResult EvaluateAtFirstPlayedTime(
	UMovieSceneEntitySystemLinker* Linker,
	const FBakeSequenceRef& SequenceRef,
	UMovieSceneAnimationMixerTrack* MixerTrack,
	FFrameTime Time,
	const FBakeFilter& Filter = {});

// Evaluate the mixer at regular intervals from StartTime (inclusive) for NumSamples.
// More efficient than calling EvaluateAtTime in a loop because save/restore only happens once around
// the entire batch. The result array always has one entry per sample; samples the root never reaches
// come back default-constructed.
MOVIESCENEANIMMIXER_API TArray<FBakeResult> EvaluateRange(
	UMovieSceneEntitySystemLinker* Linker,
	const FBakeSequenceRef& SequenceRef,
	UMovieSceneAnimationMixerTrack* MixerTrack,
	FFrameTime StartTime,
	FFrameTime FrameStep,
	int32 NumSamples,
	const FBakeFilter& Filter = {});

} // namespace UE::MovieScene::AnimMixerBakeEvaluation
