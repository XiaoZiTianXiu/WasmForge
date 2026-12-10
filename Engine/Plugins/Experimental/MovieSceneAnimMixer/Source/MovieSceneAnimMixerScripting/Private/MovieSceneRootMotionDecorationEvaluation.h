// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "MovieSceneBoneMatchData.h"
#include "UObject/NameTypes.h"

class ISequencer;
class UMovieSceneAnimationMixerTrack;
class UMovieSceneSection;
class USkeletalMeshComponent;
struct FMovieSceneBoneMatchDiagnostics;
struct FMovieSceneMixerPoseScriptingResult;

class UMovieSceneRootMotionSettingsDecoration;
enum class EMovieSceneRootMotionTransformMode : uint8;

/**
 * Root-motion evaluations that report failure through OutError instead of logging or raising, so both the
 * synchronous script functions and the asynchronous tool functions can choose how to surface it.
 */
namespace UE::MovieSceneAnimMixerScripting::Private
{
	/**
	 * The write operations assume non-null arguments and that the caller has already checked access. They return
	 * false, with the reason in OutError, when the section is not on a mixer track, no Sequencer is focused on the
	 * section's sequence, or the evaluation produced nothing usable; nothing is changed in that case.
	 */
	bool TrySetBoneMatch(
		UMovieSceneRootMotionSettingsDecoration* Settings,
		UMovieSceneSection* TargetSection,
		FName BoneName,
		UMovieSceneSection* ReferenceSection,
		EBoneMatchTimeMode TimeMode,
		bool bMatchLocationX,
		bool bMatchLocationY,
		bool bMatchLocationZ,
		bool bMatchRotationX,
		bool bMatchRotationY,
		bool bMatchRotationZ,
		EBoneMatchRotationReference RotationReference,
		FString& OutError);

	bool TryClearBoneMatch(
		UMovieSceneRootMotionSettingsDecoration* Settings,
		UMovieSceneSection* Section,
		FString& OutError);

	bool TryRecenterRootTransform(
		UMovieSceneRootMotionSettingsDecoration* Settings,
		UMovieSceneSection* Section,
		FString& OutError);

	/**
	 * Returns false, with the reason in OutError, when the root could not be moved: a section outside a mixer track, no
	 * Sequencer focused on the section's sequence, a section that does not evaluate at the playhead, or a move the offset
	 * cannot make, which leaves the decoration unchanged.
	 */
	bool TryMoveRoot(
		UMovieSceneRootMotionSettingsDecoration* Settings,
		UMovieSceneSection* Section,
		const FVector& WorldTranslation,
		FString& OutError);

	/** The skeletal mesh the track's binding resolves to in the sequence Sequencer has focused, or null. */
	USkeletalMeshComponent* FindBoundSkeletalMesh(ISequencer& Sequencer, UMovieSceneAnimationMixerTrack* Track);

	/** Unlike the other write operations, works without a Sequencer; one showing the sequence is told to rebuild. */
	bool TrySetRootTransformMode(
		UMovieSceneRootMotionSettingsDecoration* Settings,
		EMovieSceneRootMotionTransformMode Mode,
		FString& OutError);

	/**
	 * Returns false, with the reason in OutError, when the match could not be evaluated: missing inputs, a section
	 * outside a mixer track, or no Sequencer focused on the section's sequence. Returns true once the match was
	 * evaluated, including when OutDiagnostics.bIsValid is false.
	 */
	bool TryComputeBoneMatchDiagnostics(
		UMovieSceneSection* TargetSection,
		FName BoneName,
		UMovieSceneSection* ReferenceSection,
		EBoneMatchTimeMode TimeMode,
		bool bMatchLocationX,
		bool bMatchLocationY,
		bool bMatchLocationZ,
		bool bMatchRotationX,
		bool bMatchRotationY,
		bool bMatchRotationZ,
		EBoneMatchRotationReference RotationReference,
		FMovieSceneBoneMatchDiagnostics& OutDiagnostics,
		FString& OutError);

	/**
	 * Returns false, with the reason in OutError, when the pose could not be evaluated: a track outside a sequence
	 * or no Sequencer focused on the track's sequence. Returns true once the pose was evaluated, including when
	 * OutPose.bIsValid is false.
	 */
	bool TryEvaluateMixerPose(
		UMovieSceneAnimationMixerTrack* Track,
		double Frame,
		const TArray<FName>& BoneNames,
		const TArray<UMovieSceneSection*>& IncludeOnlySections,
		const TArray<UMovieSceneSection*>& ExcludeSections,
		int32 MaxRow,
		bool bSkipRootMotionConversion,
		FMovieSceneMixerPoseScriptingResult& OutPose,
		FString& OutError);
}
