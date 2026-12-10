// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Containers/Set.h"
#include "Misc/FrameTime.h"
#include "EntitySystem/MovieSceneEntityIDs.h"
#include "EntitySystem/MovieSceneSequenceInstanceHandle.h"
#include "AnimMixerBakeEvaluation.h"

class UMovieSceneEntitySystemLinker;
class UMovieSceneAnimationMixerTrack;
class UMovieSceneSection;

struct FMovieSceneBoneMatchData;

namespace UE::MovieScene::AnimMixerBoneMatching
{

struct FBoneMatchingContext
{
	UMovieSceneEntitySystemLinker* Linker = nullptr;
	AnimMixerBakeEvaluation::FBakeSequenceRef SequenceRef;
	UMovieSceneAnimationMixerTrack* MixerTrack = nullptr;

	// Sequencer playhead time, used when MatchTimeMode == AtCurrentTime
	FFrameTime CurrentTime;
};

// Every input ComputeBoneMatch derives from its two bakes, as it used them. "Root" transforms are the
// root motion; "bone relative to root" transforms are the matched bone walked up to the root of a pose
// whose root motion was extracted; "CS" transforms combine the two.
struct FBoneMatchDiagnostics
{
	FFrameTime MatchTime;

	// Everything below the target section, capped at its row, with root motion conversion applied.
	bool bUnderlyingValid = false;
	FTransform UnderlyingRootMotionTransform = FTransform::Identity;
	FTransform UnderlyingAnimSpaceRoot = FTransform::Identity;
	FTransform UnderlyingAnimSpaceAccumulated = FTransform::Identity;
	FTransform UnderlyingBoneRelativeToRoot = FTransform::Identity;
	FTransform UnderlyingBoneCS = FTransform::Identity;

	// The target section alone, without root motion conversion.
	bool bSectionValid = false;
	FTransform SectionRootCS = FTransform::Identity;
	FTransform SectionBoneRelativeToRoot = FTransform::Identity;
	FTransform SectionBoneCS = FTransform::Identity;
};

// Compute the bone match transform for a target section.
// Evaluates the ECS at the resolved match time to get both the underlying
// pose (everything except the target, capped at the target's priority) and
// the target section's isolated pose, then computes the selective per-axis
// match offset between them.
//
// Returns a copy of Settings with MatchTransform, bIsValid, and bIsDirty updated. When OutDiagnostics
// is set it receives the inputs the match was computed from, including when the bakes were empty.
MOVIESCENEANIMMIXER_API FMovieSceneBoneMatchData ComputeBoneMatch(
	UMovieSceneSection* TargetSection,
	const FMovieSceneBoneMatchData& Settings,
	const FBoneMatchingContext& Context,
	FBoneMatchDiagnostics* OutDiagnostics = nullptr);

// Transform of BoneName walked up the pose's parent chain to its root, as bone matching reads it.
// Returns identity if the pose is invalid or does not contain the bone.
MOVIESCENEANIMMIXER_API FTransform ExtractBoneComponentSpaceTransform(const UE::UAF::FLODPose& Pose, FName BoneName);

// Returns true when an edit to UpdatedSection could affect Other's bone match
// transform. Considers UpdatedSection's row index (must sit at or below Other's,
// to fall within ComputeBoneMatch's underlying-pose filter) and its start frame
// relative to MatchKeyTime. Always returns true when UpdatedSection is Other's
// explicit ReferenceSection.
MOVIESCENEANIMMIXER_API bool DoesSectionAffectBoneMatch(
	UMovieSceneSection* UpdatedSection,
	UMovieSceneSection* Other,
	FFrameNumber MatchKeyTime,
	UMovieSceneSection* OtherReferenceSection);

// Propagate bone match rebakes from UpdatedSection to every bone-matched section
// on the mixer track whose underlying pose depends on it. Recurses through the
// dependency chain using Visited to prevent cycles.
MOVIESCENEANIMMIXER_API void PropagateRematch(
	UMovieSceneSection* UpdatedSection,
	const FBoneMatchingContext& Context,
	TSet<UMovieSceneSection*>& Visited);

} // namespace UE::MovieScene::AnimMixerBoneMatching
