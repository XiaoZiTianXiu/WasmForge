// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/Optional.h"

#include "Containers/Array.h"
#include "Misc/FrameNumber.h"
#include "Misc/FrameTime.h"
#include "Math/Transform.h"
#include "UObject/WeakObjectPtr.h"
#include "Templates/UniquePtr.h"

class ISequencer;
class UObject;
class UControlRig;
class URigHierarchy;
class USkeletalMesh;
class UAnimGenOfflineGeneratorSection;
class UMovieSceneControlRigParameterTrack;
class UMovieSceneSequence;
class UMovieSceneTrack;
struct FGuid;
struct FSoftObjectPath;
class FText;

namespace UE::AnimGenOffline
{
	// Reuse between generated-pose previews while the rig, mesh, binding, and topology remain unchanged.
	struct ANIMGENOFFLINE_API FControlRigPoseImportState
	{
		bool IsValid(const UControlRig& Rig, const USkeletalMesh& SkeletalMesh) const;

		TWeakObjectPtr<const UControlRig> ControlRig;
		TWeakObjectPtr<const USkeletalMesh> Mesh;
		TWeakObjectPtr<const URigHierarchy> Hierarchy;
		TWeakObjectPtr<UObject> BoundObject;
		uint32 TopologyVersion = 0;
	};

	enum class EControlRigPoseSource : uint8
	{
		Authored,
		Generated,
		Current
	};

	// Temporary sampling overrides restore evaluation and the playhead without transacting authoring data.
	class ANIMGENOFFLINE_API FScopedControlRigPoseSource
	{
	public:
		FScopedControlRigPoseSource(ISequencer& InSequencer, const FGuid& Binding, EControlRigPoseSource Source);
		~FScopedControlRigPoseSource();
		FScopedControlRigPoseSource(const FScopedControlRigPoseSource&) = delete;
		FScopedControlRigPoseSource& operator=(const FScopedControlRigPoseSource&) = delete;

	private:
		struct FTrackState
		{
			TWeakObjectPtr<UMovieSceneTrack> Track;
			bool bDisabled = false;
			bool bLocallyDisabled = false;
		};

		ISequencer& Sequencer;
		FFrameTime OriginalTime;
		TArray<FTrackState, TInlineAllocator<4>> Tracks;
	};

	// Reads loaded rig metadata on the game thread and optionally compares copied hierarchy data on a worker.
	class ANIMGENOFFLINE_API FAnimGenOfflineControlRigCompatibilityValidator
	{
	public:
		FAnimGenOfflineControlRigCompatibilityValidator(UObject& LoadedRigAsset, USkeletalMesh& Mesh, bool bRunAsync = false);
		~FAnimGenOfflineControlRigCompatibilityValidator();
		/** Bounds game-thread work by count and time, checking the time limit every 32 operations. */
		void Tick(int32 MaximumOperations = MAX_int32, double MaximumSeconds = 0.001);
		/** Allows reuse only for the same loaded rig asset and mesh. */
		bool MatchesInputs(const UObject& LoadedRigAsset, const USkeletalMesh& Mesh) const;
		void Cancel();
		bool IsComplete() const;
		bool IsSuccessful() const;
		bool IsMetadataUnavailable() const;
		/** True when observed inputs changed after validation started. */
		bool IsInvalidated() const;
		/** Unset results indicate that the relevant metadata has not been verified. */
		TOptional<bool> GetBackwardsSolveSupport() const;
		TOptional<bool> GetHierarchyCompatibility() const;
		const FText& GetError() const;

	private:
		struct FImplementation;
		TUniquePtr<FImplementation> Implementation;
	};

	class ANIMGENOFFLINE_API FAnimGenOfflineControlRigAuthoring
	{
	public:
		static UMovieSceneControlRigParameterTrack* FindTrack(ISequencer& Sequencer, const FGuid& Binding);
		// Finds an existing rig on a generated character without changing its authoring association.
		static UMovieSceneControlRigParameterTrack* FindAvailableTrack(ISequencer& Sequencer, const FGuid& Binding);
		static bool IsManagedTrack(const UMovieSceneControlRigParameterTrack* Track);
		static bool OwnsTrack(const UMovieSceneControlRigParameterTrack* Track);
		static bool IsPoseTrack(const UMovieSceneControlRigParameterTrack* Track);
		static bool IsChangingEvaluation();
		static bool IsEditing(ISequencer& Sequencer, const FGuid& Binding);
		static bool IsEditingGeneratedPose(ISequencer& Sequencer, const FGuid& Binding);
		// Whether a target pose capture reads the pose the character shows: it has no authoring rig, or that rig is being edited.
		static bool IsCapturingLivePose(ISequencer& Sequencer, const FGuid& Binding);
		static bool BeginGeneratedPoseEdit(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section, FText& OutError);
		static void FinishGeneratedPoseEdit(ISequencer& Sequencer, const FGuid& Binding);
		static void UpdateGeneratedPoseEdit(ISequencer& Sequencer, const FGuid& Binding);
		static bool UpdateGeneratedPoseControls(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section,
			TArray<FTransform>& PoseScratch, FText& OutError, FControlRigPoseImportState& ImportState);
		static uint64 GetModeSerial(ISequencer& Sequencer, const FGuid& Binding);

		// Switches the pose and actor transform sources without changing authored keys, defaults, or section activation.
		static bool SetEditing(ISequencer& Sequencer, const FGuid& Binding, bool bEditing);

		/**
		 * Sets the rest bones of the mesh a rig is bound to on that rig again, when the rig was initialized since the last call.
		 * A rig reports an initialization when it next evaluates, which Sequencer does right after it initializes a rig.
		 *
		 * Sequencer initializes a rig each time its track starts to evaluate, and builds its controls against the skeleton of
		 * the rig asset. On a character with other proportions the controls then sit off its joints and cannot reproduce its
		 * poses. Setting the bones of the mesh again afterwards builds the controls for the character.
		 *
		 * This runs the construction of the rig, which resets its control values, so the caller evaluates Sequencer again
		 * when it returns true. An FK rig and a rig that is not bound to a skeletal mesh component are left alone. The first
		 * call for a rig always acts, since nothing is known about that rig yet.
		 *
		 * @param ControlRig The rig Sequencer evaluates for the character.
		 * @return True when the bones were set and the rig was constructed again.
		 */
		static bool UseBoundMeshRestPose(UControlRig& ControlRig);
		static bool ValidateRigForMesh(const FSoftObjectPath& RigPath, USkeletalMesh& Mesh, FText& OutError);
		// Project asset reference rules can forbid a sequence from using a rig, which the engine enforces when the
		// rig track is added. Empty and unloaded rigs pass here.
		static bool IsRigReferenceAllowed(const UMovieSceneSequence* Sequence, const FSoftObjectPath& RigPath, FText& OutError);
		static bool AdoptTrack(ISequencer& Sequencer, const FGuid& Binding, UMovieSceneControlRigParameterTrack& Track, FText& OutError);
		// Compatibility checks are optional when accepting an explicitly selected or already resolved character rig.
		static bool Setup(ISequencer& Sequencer, const FGuid& Binding, const FSoftObjectPath& RigPath,
			FText& OutError, bool bReplaceEmptyRigTracks = false, bool bValidateCompatibility = true);
		static bool KeyGeneratedPoses(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section,
			TConstArrayView<FFrameNumber> Ticks, bool bOnlyUnkeyedFrames, FText& OutError);
		static bool AddKeyFromGeneratedPose(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section, FText& OutError,
			bool bBeginEditing = false);

		// Keys the authoring rig at each grid tick with the stored target pose of that frame, so the rig shows what is stored.
		// The stored poses stay as they are. OutMaxPositionErrors gets the largest bone distance in cm per tick after the write.
		static bool KeyStoredTargetPoses(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section,
			TConstArrayView<FFrameNumber> Ticks, FText& OutError, TArray<double>* OutMaxPositionErrors = nullptr);
		static void CompleteGeneration(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section,
			bool bViewResult, uint64 ExpectedModeSerial);

	private:
		static bool AssociateExistingTrack(ISequencer& Sequencer, const FGuid& Binding);

		// Applies one pose per tick to the authoring rig through its backward solve and keys the controls there.
		// The poses are sampled from the generated animation, or taken from the stored target poses of the section.
		static bool KeyPoses(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section,
			TConstArrayView<FFrameNumber> Ticks, bool bOnlyUnkeyedFrames, bool bFromStoredTargets, FText& OutError);
		static bool SetEditingInternal(ISequencer& Sequencer, const FGuid& Binding, bool bEditing, bool bTransact);
	};
}
