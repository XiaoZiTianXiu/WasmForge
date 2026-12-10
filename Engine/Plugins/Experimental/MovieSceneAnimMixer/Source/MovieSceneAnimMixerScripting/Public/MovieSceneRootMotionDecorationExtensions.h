// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Kismet/BlueprintFunctionLibrary.h"
#include "AsyncFunctionResult/AsyncFunctionResult.h"
#include "ToolsetCore/ToolsetProvider.h"
#include "Math/Transform.h"
#include "MovieSceneBoneMatchData.h"
#include "Systems/MovieSceneRootMotionSystem.h"

#include "MovieSceneRootMotionDecorationExtensions.generated.h"

class UAsyncFunctionResultVoid;
class UMovieSceneAnimationMixerTrack;
class UMovieSceneRootMotionSettingsDecoration;
class UMovieSceneSection;

#define UE_API MOVIESCENEANIMMIXERSCRIPTING_API

/** The bone match stored on a Root Motion Settings decoration. Frames are in the sequence's display rate. */
USTRUCT(BlueprintType)
struct FMovieSceneBoneMatchScriptingData
{
	GENERATED_BODY()

	/** False when the decoration has no bone match key; every other field is then default. */
	UPROPERTY(BlueprintReadOnly, Category = "Bone Matching")
	bool bHasBoneMatch = false;

	UPROPERTY(BlueprintReadOnly, Category = "Bone Matching")
	FName BoneName;

	UPROPERTY(BlueprintReadOnly, Category = "Bone Matching")
	TObjectPtr<UMovieSceneSection> ReferenceSection;

	UPROPERTY(BlueprintReadOnly, Category = "Bone Matching")
	EBoneMatchTimeMode MatchTimeMode = EBoneMatchTimeMode::AtCurrentTime;

	UPROPERTY(BlueprintReadOnly, Category = "Bone Matching")
	bool bMatchLocationX = false;

	UPROPERTY(BlueprintReadOnly, Category = "Bone Matching")
	bool bMatchLocationY = false;

	UPROPERTY(BlueprintReadOnly, Category = "Bone Matching")
	bool bMatchLocationZ = false;

	UPROPERTY(BlueprintReadOnly, Category = "Bone Matching")
	bool bMatchRotationX = false;

	UPROPERTY(BlueprintReadOnly, Category = "Bone Matching")
	bool bMatchRotationY = false;

	UPROPERTY(BlueprintReadOnly, Category = "Bone Matching")
	bool bMatchRotationZ = false;

	UPROPERTY(BlueprintReadOnly, Category = "Bone Matching")
	EBoneMatchRotationReference RotationReference = EBoneMatchRotationReference::MatchedBone;

	/** Offset applied to the section's root motion at runtime: root = raw root * MatchTransform. */
	UPROPERTY(BlueprintReadOnly, Category = "Bone Matching")
	FTransform MatchTransform = FTransform::Identity;

	/** Frame the match was computed at. */
	UPROPERTY(BlueprintReadOnly, Category = "Bone Matching")
	double MatchFrame = 0.0;

	UPROPERTY(BlueprintReadOnly, Category = "Bone Matching")
	bool bIsValid = false;

	/** Set when the match needs recomputing, e.g. its evaluation was empty or the section moved. */
	UPROPERTY(BlueprintReadOnly, Category = "Bone Matching")
	bool bIsDirty = false;
};

/**
 * Every input a bone match is computed from, as the real match computation sees it, plus its result.
 *
 * "Underlying" is everything below the target section at the match time, capped at its row, with root
 * motion conversion applied. "Section" is the target section alone without conversion. Root transforms
 * are root motion; "RelativeToRoot" transforms walk the matched bone up to the root of the pose after
 * root motion extraction; "CS" transforms combine the two. Frames are in the sequence's display rate.
 */
USTRUCT(BlueprintType)
struct FMovieSceneBoneMatchDiagnostics
{
	GENERATED_BODY()

	/** True when both evaluations produced a pose and a match was computed. */
	UPROPERTY(BlueprintReadOnly, Category = "Bone Matching")
	bool bIsValid = false;

	UPROPERTY(BlueprintReadOnly, Category = "Bone Matching")
	double MatchFrame = 0.0;

	UPROPERTY(BlueprintReadOnly, Category = "Bone Matching")
	FTransform MatchTransform = FTransform::Identity;

	UPROPERTY(BlueprintReadOnly, Category = "Bone Matching")
	bool bUnderlyingValid = false;

	/** Underlying root motion after conversion to world space. */
	UPROPERTY(BlueprintReadOnly, Category = "Bone Matching")
	FTransform UnderlyingRootMotionTransform = FTransform::Identity;

	/** Underlying root motion before world conversion; the root the match aligns against. */
	UPROPERTY(BlueprintReadOnly, Category = "Bone Matching")
	FTransform UnderlyingAnimSpaceRoot = FTransform::Identity;

	UPROPERTY(BlueprintReadOnly, Category = "Bone Matching")
	FTransform UnderlyingAnimSpaceAccumulated = FTransform::Identity;

	UPROPERTY(BlueprintReadOnly, Category = "Bone Matching")
	FTransform UnderlyingBoneRelativeToRoot = FTransform::Identity;

	UPROPERTY(BlueprintReadOnly, Category = "Bone Matching")
	FTransform UnderlyingBoneCS = FTransform::Identity;

	UPROPERTY(BlueprintReadOnly, Category = "Bone Matching")
	bool bSectionValid = false;

	UPROPERTY(BlueprintReadOnly, Category = "Bone Matching")
	FTransform SectionRootCS = FTransform::Identity;

	UPROPERTY(BlueprintReadOnly, Category = "Bone Matching")
	FTransform SectionBoneRelativeToRoot = FTransform::Identity;

	UPROPERTY(BlueprintReadOnly, Category = "Bone Matching")
	FTransform SectionBoneCS = FTransform::Identity;
};

/** One mixer evaluation, as bone matching and root motion baking see it. Frames are in the sequence's display rate. */
USTRUCT(BlueprintType)
struct FMovieSceneMixerPoseScriptingResult
{
	GENERATED_BODY()

	/** False when nothing evaluated at that time with that filter, e.g. no section covers it. */
	UPROPERTY(BlueprintReadOnly, Category = "Animation Mixer")
	bool bIsValid = false;

	UPROPERTY(BlueprintReadOnly, Category = "Animation Mixer")
	double Frame = 0.0;

	/** Root motion after conversion, or in animation space when the conversion was skipped. */
	UPROPERTY(BlueprintReadOnly, Category = "Animation Mixer")
	FTransform RootMotionTransform = FTransform::Identity;

	/** Root motion before world conversion. Equal to RootMotionTransform when the conversion was skipped. */
	UPROPERTY(BlueprintReadOnly, Category = "Animation Mixer")
	FTransform AnimationSpaceRootMotion = FTransform::Identity;

	UPROPERTY(BlueprintReadOnly, Category = "Animation Mixer")
	FTransform AnimSpaceAccumulatedTransform = FTransform::Identity;

	/** The requested bones found in the pose, parallel to the transform arrays below. */
	UPROPERTY(BlueprintReadOnly, Category = "Animation Mixer")
	TArray<FName> BoneNames;

	/** Each bone walked up to the root of the pose after root motion extraction. */
	UPROPERTY(BlueprintReadOnly, Category = "Animation Mixer")
	TArray<FTransform> BoneTransformsRelativeToRoot;

	/** Each bone relative to root, composed with AnimationSpaceRootMotion. */
	UPROPERTY(BlueprintReadOnly, Category = "Animation Mixer")
	TArray<FTransform> BoneTransformsAnimSpace;

	/** Requested bones the pose does not contain. */
	UPROPERTY(BlueprintReadOnly, Category = "Animation Mixer")
	TArray<FName> MissingBoneNames;
};

/** Completes with the bone match diagnostics once the editor world has evaluated. */
UCLASS(MinimalAPI)
class UMovieSceneBoneMatchDiagnosticsAsyncResult : public UAsyncFunctionResult
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintReadOnly, Category = "Sequencer|AnimMixer")
	FMovieSceneBoneMatchDiagnostics Value;

	bool SetValue(FMovieSceneBoneMatchDiagnostics InValue)
	{
		return MaybeBroadcastSuccessfulCompletion(MoveTemp(InValue), Value);
	}
};

/** Completes with the mixer pose once the editor world has evaluated. */
UCLASS(MinimalAPI)
class UMovieSceneMixerPoseAsyncResult : public UAsyncFunctionResult
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintReadOnly, Category = "Sequencer|AnimMixer")
	FMovieSceneMixerPoseScriptingResult Value;

	bool SetValue(FMovieSceneMixerPoseScriptingResult InValue)
	{
		return MaybeBroadcastSuccessfulCompletion(MoveTemp(InValue), Value);
	}
};

/**
 * Function library for root-motion operations that require evaluating the
 * sequence in the editor (bone matching, re-centering),
 * plus the Root Transform Mode and the Show Skeleton view toggle. The keep-state/
 * loop/space/source channel defaults and the Location/Rotation offset channels
 * are NOT here; they're reached generically through
 * UMovieSceneDecorationContainerExtensions::GetDecorationChannels. To move the root
 * by a world-space translation, use MoveRootAsync, which sets the Location offset as
 * the viewport drag does. Set the mode
 * with SetRootTransformModeAsync rather than its channel, so Sequencer shows the
 * channels the new mode uses.
 *
 * These helpers operate against the currently-active sequencer instance
 * (ULevelSequenceEditorBlueprintLibrary::GetCurrentSequencer).
 *
 * The section's owning sequence must be the one currently FOCUSED in Sequencer.
 * Sections inside a subsequence are supported, but drill into it first - the bake
 * uses the playhead, which is in the focused sequence's local space.
 *
 * Settings must be the decoration hosted by the Section passed alongside it; a
 * mismatched pair is rejected with an error and leaves both decorations unchanged.
 *
 * The functions that write return false on failure and report the reason through a
 * script error. Treat false as "check the log" rather than mapping it to a specific
 * cause. The *Async variants report the reason through the result's Error instead.
 */
UCLASS()
class UMovieSceneRootMotionDecorationExtensions : public UBlueprintFunctionLibrary, public IToolsetProvider
{
	GENERATED_BODY()

public:

	/**
	 * Configure and bake a bone match on the target section, as the right-click
	 * "Match Bone" dialog does. On success this sets TransformMode to BoneMatch on
	 * the Settings decoration passed in (not on TargetSection - see the note above
	 * about the pairing being the caller's responsibility) and propagates rematches
	 * to dependent bone-matched sections on the same mixer track.
	 *
	 * @param Settings         The Root Motion Settings decoration on TargetSection.
	 * @param TargetSection    The section whose root will be aligned.
	 * @param BoneName         Bone to align (e.g. "pelvis").
	 * @param ReferenceSection Reference section, required by the time modes that read it:
	 *                         AtStartOfReferenceSection, AtEndOfReferenceSection and
	 *                         InBetween (which uses the midpoint between the target's
	 *                         start and the reference's end). Ignored by AtCurrentTime,
	 *                         AtStartOfSelectedSection and AtEndOfSelectedSection.
	 *                         Python callers spell these AT_CURRENT_TIME,
	 *                         AT_START_OF_REFERENCE_SECTION, etc.
	 * @param TimeMode         When the match transform is evaluated.
	 * @param bMatchLocationX/Y/Z, bMatchRotationX/Y/Z
	 *                         Which axes participate. Defaults match the dialog
	 *                         (LocXY + RotZ).
	 * @param RotationReference What the rotation axes align: the matched bone, or the
	 *                         root motion so the section keeps the underlying heading
	 *                         while BoneName sets the location ("feet aligned, facing
	 *                         preserved").
	 *
	 * @return true on success. false covers both bad arguments and a failed match -
	 *         there is no separate error out-param, so check the log for which.
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|AnimMixer|RootMotion")
	static UE_API bool SetBoneMatch(
		UMovieSceneRootMotionSettingsDecoration* Settings,
		UMovieSceneSection* TargetSection,
		FName BoneName,
		UMovieSceneSection* ReferenceSection,
		EBoneMatchTimeMode TimeMode,
		bool bMatchLocationX = true,
		bool bMatchLocationY = true,
		bool bMatchLocationZ = false,
		bool bMatchRotationX = false,
		bool bMatchRotationY = false,
		bool bMatchRotationZ = true,
		EBoneMatchRotationReference RotationReference = EBoneMatchRotationReference::MatchedBone);

	/**
	 * Clear the bone match on this decoration. If TransformMode was BoneMatch,
	 * reverts it to Asset.
	 *
	 * Dependent sections whose own match was computed relative to this one are
	 * rematched, the same way SetBoneMatch propagates - clearing a match that others
	 * derive from would otherwise leave them holding stale transforms.
	 *
	 * Clearing a decoration that has no prior match succeeds, but still pushes an undo
	 * entry and dirties the package - it is not a free no-op.
	 *
	 * @return true on success; false on failure, with the reason logged.
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|AnimMixer|RootMotion")
	static UE_API bool ClearBoneMatch(
		UMovieSceneRootMotionSettingsDecoration* Settings,
		UMovieSceneSection* Section);

	/**
	 * Bake the current playhead's root transform into Settings.RootOriginLocation,
	 * mirroring the right-click "Re-center Root Transform" menu. Lets the keyed
	 * offset rotate around the playhead pose rather than the asset's origin.
	 *
	 * Evaluates the section in isolation at the focused sequence's local playhead
	 * time with bSkipRootMotionConversion=true.
	 *
	 * @return true on success; false on failure, with the reason logged. The most common
	 *         failure is a bake that produced no usable pose; in that case the transaction
	 *         is cancelled and RootOriginLocation is left unchanged rather than being
	 *         overwritten with an identity-derived value.
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|AnimMixer|RootMotion")
	static UE_API bool RecenterRootTransform(
		UMovieSceneRootMotionSettingsDecoration* Settings,
		UMovieSceneSection* Section);

	/**
	 * Read the bone match stored on this decoration: its settings, the MatchTransform applied at runtime,
	 * and whether it is valid. Does not evaluate anything and needs no active sequencer.
	 */
	UFUNCTION(BlueprintPure, Category = "Sequencer|AnimMixer|RootMotion", meta=(AICallable, AIAccessMode="Read"))
	static UE_API FMovieSceneBoneMatchScriptingData GetBoneMatch(UMovieSceneRootMotionSettingsDecoration* Settings);

	/**
	 * Run the bone match computation SetBoneMatch uses, with the same arguments, and return every input it
	 * used alongside the resulting MatchTransform - without changing anything. Use it to see why a match
	 * produced the transform it did. Same sequencer requirements as SetBoneMatch.
	 *
	 * @return Diagnostics with bIsValid false when the computation could not run or either evaluation was
	 *         empty; the reason is logged.
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|AnimMixer|RootMotion")
	static UE_API FMovieSceneBoneMatchDiagnostics ComputeBoneMatchDiagnostics(
		UMovieSceneSection* TargetSection,
		FName BoneName,
		UMovieSceneSection* ReferenceSection,
		EBoneMatchTimeMode TimeMode,
		bool bMatchLocationX = true,
		bool bMatchLocationY = true,
		bool bMatchLocationZ = false,
		bool bMatchRotationX = false,
		bool bMatchRotationY = false,
		bool bMatchRotationZ = true,
		EBoneMatchRotationReference RotationReference = EBoneMatchRotationReference::MatchedBone);

	/**
	 * Evaluate the mixer at a frame and return its root motion and the requested bones, through the same
	 * bake bone matching and root motion caching use. Nothing is changed; the current frame is restored.
	 * The track's sequence must be the one focused in the active sequencer.
	 *
	 * @param Frame                Frame in the sequence's display rate.
	 * @param IncludeOnlySections  When non-empty, only these sections contribute.
	 * @param ExcludeSections      These sections do not contribute.
	 * @param MaxRow               When >= 0, only sections on this row or below contribute - bone matching
	 *                             passes the target's row with the target excluded to get the pose it
	 *                             matches against.
	 * @param bSkipRootMotionConversion  Leave root motion in animation space instead of converting it.
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|AnimMixer|RootMotion")
	static UE_API FMovieSceneMixerPoseScriptingResult EvaluateMixerPose(
		UMovieSceneAnimationMixerTrack* Track,
		double Frame,
		const TArray<FName>& BoneNames,
		const TArray<UMovieSceneSection*>& IncludeOnlySections,
		const TArray<UMovieSceneSection*>& ExcludeSections,
		int32 MaxRow = -1,
		bool bSkipRootMotionConversion = false);

	/** SetBoneMatch with completion after the editor world has evaluated the resulting state. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	static UE_API UAsyncFunctionResultVoid* SetBoneMatchAsync(
		UMovieSceneRootMotionSettingsDecoration* Settings,
		UMovieSceneSection* TargetSection,
		FName BoneName,
		UMovieSceneSection* ReferenceSection,
		EBoneMatchTimeMode TimeMode,
		bool bMatchLocationX = true,
		bool bMatchLocationY = true,
		bool bMatchLocationZ = false,
		bool bMatchRotationX = false,
		bool bMatchRotationY = false,
		bool bMatchRotationZ = true,
		EBoneMatchRotationReference RotationReference = EBoneMatchRotationReference::MatchedBone);

	/** ClearBoneMatch with completion after the editor world has evaluated the resulting state. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	static UE_API UAsyncFunctionResultVoid* ClearBoneMatchAsync(
		UMovieSceneRootMotionSettingsDecoration* Settings,
		UMovieSceneSection* Section);

	/** RecenterRootTransform with completion after the editor world has evaluated the resulting state. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	static UE_API UAsyncFunctionResultVoid* RecenterRootTransformAsync(
		UMovieSceneRootMotionSettingsDecoration* Settings,
		UMovieSceneSection* Section);

	/**
	 * Move the section's root at the playhead by a world-space translation, as dragging its root control in the viewport
	 * and letting go does: the decoration's Location offset is set at the playhead, keying a channel that already has
	 * keys and setting the default of one that has none. A decoration in the Asset Root Transform Mode, which ignores
	 * the offset, is switched to Offset, as the drag does. Fails, leaving the decoration unchanged, when the offset
	 * cannot move the root that far; completes after the editor world has evaluated the result.
	 */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	static UE_API UAsyncFunctionResultVoid* MoveRootAsync(
		UMovieSceneRootMotionSettingsDecoration* Settings,
		UMovieSceneSection* Section,
		FVector WorldTranslation);

	/** The decoration's Root Transform Mode. Does not need an active sequencer. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Read"))
	static UE_API EMovieSceneRootMotionTransformMode GetRootTransformMode(UMovieSceneRootMotionSettingsDecoration* Settings);

	/**
	 * Set the decoration's Root Transform Mode, as the section's Root Transform menu does, so Sequencer rebuilds the
	 * channels the decoration shows. BoneMatch is refused: SetBoneMatchAsync sets it together with the match.
	 * Does not need an active sequencer; completes after the editor world has ticked.
	 */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	static UE_API UAsyncFunctionResultVoid* SetRootTransformModeAsync(UMovieSceneRootMotionSettingsDecoration* Settings, EMovieSceneRootMotionTransformMode Mode);

	/**
	 * Whether the animation mixer edit mode draws the skeleton of the section this decoration is on, as Root
	 * Transform > Visualization > Show Skeleton does. Editor view state, not saved with the sequence.
	 */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Read"))
	static UE_API bool GetShowSkeleton(UMovieSceneRootMotionSettingsDecoration* Settings);

	/** Show or hide the section's skeleton in the viewport. See GetShowSkeleton. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	static UE_API void SetShowSkeleton(UMovieSceneRootMotionSettingsDecoration* Settings, bool bShowSkeleton);

	/**
	 * ComputeBoneMatchDiagnostics, evaluated after the next editor world tick so edits made just before the call
	 * are reflected. Changes nothing. A match that
	 * was evaluated but could not be computed still completes, with bIsValid false and the partial evaluation
	 * that explains it. The result fails for missing arguments, inaccessible sections, or when no Sequencer is
	 * focused on the section's sequence.
	 */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Read"))
	static UE_API UMovieSceneBoneMatchDiagnosticsAsyncResult* ComputeBoneMatchDiagnosticsAsync(
		UMovieSceneSection* TargetSection,
		FName BoneName,
		UMovieSceneSection* ReferenceSection,
		EBoneMatchTimeMode TimeMode,
		bool bMatchLocationX = true,
		bool bMatchLocationY = true,
		bool bMatchLocationZ = false,
		bool bMatchRotationX = false,
		bool bMatchRotationY = false,
		bool bMatchRotationZ = true,
		EBoneMatchRotationReference RotationReference = EBoneMatchRotationReference::MatchedBone);

	/**
	 * EvaluateMixerPose, evaluated after the next editor world tick so edits made just before the call are
	 * reflected. Changes nothing. An empty evaluation
	 * still completes, with bIsValid false. The result fails for a missing or inaccessible track, or when no
	 * Sequencer is focused on the track's sequence.
	 */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Read"))
	static UE_API UMovieSceneMixerPoseAsyncResult* EvaluateMixerPoseAsync(
		UMovieSceneAnimationMixerTrack* Track,
		double Frame,
		const TArray<FName>& BoneNames,
		const TArray<UMovieSceneSection*>& IncludeOnlySections,
		const TArray<UMovieSceneSection*>& ExcludeSections,
		int32 MaxRow = -1,
		bool bSkipRootMotionConversion = false);

};

#undef UE_API
