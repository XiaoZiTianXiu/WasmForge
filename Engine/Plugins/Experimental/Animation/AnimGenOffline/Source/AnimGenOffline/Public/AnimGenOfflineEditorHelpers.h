// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "AnimGenOfflineComponentLocator.h"
#include "StructUtils/InstancedStruct.h"
#include "Misc/FrameRate.h"
#include "Misc/FrameNumber.h"
#include "Containers/BitArray.h"
#include "Math/Range.h"
#include "Misc/Guid.h"
#include "Misc/Optional.h"
#include "Templates/SubclassOf.h"
#include "UObject/WeakObjectPtr.h"
#include "Widgets/Notifications/SNotificationList.h"

class ISequencer;
class USceneComponent;
class UMovieSceneSection;
class UMovieSceneFolder;
class UMovieScene;
class AActor;
class AAnimGenOfflineSplineActor;
class UAnimGenOfflineGeneratorSection;
class UMovieSceneAnimationMixerTrack;
class UWorld;
class UMovieScene3DAttachSection;
class USkeletalMeshComponent;
class UAnimGenOfflineGeneratorTrack;
class UAnimGenOfflineTrajectoryGenerator;
class UMovieScene3DAttachTrack;
class USkeletalMesh;
class USkeleton;
class UAnimSequence;
class UIKRetargeter;
class UAnimGenOfflinePoseGenerator;
class UControlRig;
class UMovieSceneControlRigParameterSection;
class UMovieSceneControlRigParameterTrack;
struct FAnimGenOfflineGeneratorChangeReport;
struct FAnimGenOfflineTargetPoseKeyframe;
struct FAnimGenOfflineFrameData;
struct FMovieSceneChannel;
struct FRigControlElement;

#define UE_API ANIMGENOFFLINE_API

namespace UE::AnimGenOffline
{
	// Duration in seconds of a freshly created Generated Animation section, shared by Add Character
	// and by manually adding a generator track or section in Sequencer.
	inline constexpr double DefaultGeneratorSectionDurationSeconds = 5.0;

	// Why a batch export leaves a Generated Animation section out. None means the section exports.
	enum class EAnimGenOfflineBatchExportSkipReason : uint8
	{
		None,
		ExcludedFromBatchExport,
		NotGenerated,
		RequiresMainMeshBake,
		NoOutputAsset,
	};

	// Requests dense per-frame component-space positions for named target bones from a retarget bake.
	// Resolved bones get one position per baked frame, so array lengths follow the bake's frame count
	// and not the caller's. Bones missing from the target skeleton produce empty position arrays, as
	// does every bone of a bake whose sequence has no sampled frames.
	struct FAnimGenOfflineRetargetBoneCapture
	{
		// Target skeleton bones to capture, filled by the caller.
		TArray<FName> BoneNames;

		// Per requested bone, one component-space position per baked frame. Parallel to BoneNames.
		TArray<TArray<FVector>> ComponentSpacePositions;
	};

	// Values the float channels of the binding's pose Control Rig sections evaluate to at a set of ticks, captured
	// before a control edit. Hold keys written during the edit read these instead of the already edited live channels.
	struct FControlRigChannelValues
	{
		struct FSectionValues
		{
			TWeakObjectPtr<UMovieSceneControlRigParameterSection> Section;
			FGuid Signature;
			TArray<FFrameNumber> Ticks;
			int32 NumChannels = 0;

			// One row of NumChannels values per tick, in channel proxy order. A cleared bit marks a channel
			// that evaluated to nothing at that tick.
			TArray<float> Values;
			TBitArray<> HasValue;
		};

		TArray<FSectionValues> Sections;

		// Locates the row Section evaluated at Tick. Returns null when the section or the tick was not captured.
		UE_API const FSectionValues* FindRow(const UMovieSceneControlRigParameterSection& Section, FFrameNumber Tick,
		                                     int32& OutRowIndex) const;

		void Reset()
		{
			Sections.Reset();
		}
	};

	class FAnimGenOfflineEditorHelpers
	{
	public:
		// Adds a Generated Animation section to a mixer track as the add menu of the layer does, with PoseGeneratorClass or the
		// default generator. It owns the actor only when a character of the binding does. Returns null when nothing was added.
		UE_API static UAnimGenOfflineGeneratorSection* AddMixerGeneratorSection(UMovieSceneAnimationMixerTrack& Track,
		                                                                        int32 RowIndex,
		                                                                        FFrameNumber StartFrame,
		                                                                        TSubclassOf<UAnimGenOfflinePoseGenerator> PoseGeneratorClass = nullptr);

		UE_API static bool SampleTrajectory(ISequencer& Sequencer,
		                                    const UAnimGenOfflineGeneratorSection& Section,
		                                    TArray<FTransform>& OutTransforms,
		                                    FFrameRate TargetFrameRate);

		// Updates generated actor motion without changing persistent rig authoring transforms.
		// Legacy bindings key their transform track directly. Attach-driven actors retain their own motion.
		UE_API static bool ApplyTrajectoryToActorTransformTrack(UAnimGenOfflineGeneratorSection& Section,
		                                                        ISequencer& Sequencer,
		                                                        const FAnimGenOfflineFrameData* FrameDataOverride = nullptr);

		// Clears this section's generated actor motion without changing persistent rig authoring curves.
		// Legacy bindings remove position and rotation keys inside the section range.
		UE_API static void RemoveActorTrajectoryKeys(UAnimGenOfflineGeneratorSection& Section);

		UE_API static void SetFolderExpansion(const ISequencer& Sequencer,
		                                      UMovieSceneFolder* Folder,
		                                      bool bExpand);

		UE_API static void ScrollIntoOutlinerView(const ISequencer& Sequencer,
		                                          const FGuid& BindingGuid);

		UE_API static void ExpandBindingInOutliner(const ISequencer& Sequencer,
		                                           const FGuid& BindingGuid,
		                                           bool bExpand = true,
		                                           bool bRecursive = true);

		UE_API static void SetCategoryGroupExpansionInOutliner(const ISequencer& Sequencer,
		                                                       const FGuid& BindingGuid,
		                                                       const FText& CategoryGroupText,
		                                                       bool bExpand);

		UE_API static void SelectBindingInOutliner(ISequencer& Sequencer,
		                                           const FGuid& BindingGuid,
		                                           bool bResetSelectionBefore = true,
		                                           bool bThrob = false);

		UE_API static USkeletalMeshComponent* FindSkeletalMeshComponent(const UMovieSceneSection* Section,
		                                                                ISequencer& Sequencer);

		// True when the skeletons are the same asset, listed in either compatibility list, or the character
		// skeleton contains every generation bone with the same parent and ref pose. Extra bones are ignored.
		UE_API static bool AreSkeletonsCompatible(const USkeleton* CharacterSkeleton, const USkeleton* GenerationSkeleton);

		// True when the section's retargeter can retarget animations authored on the
		// generation skeleton: its source skeleton is that skeleton or compatible with it.
		UE_API static bool DoesRetargeterSupportGenerationSkeleton(UAnimGenOfflineGeneratorSection& Section,
		                                                           const USkeleton* GenerationSkeleton);

		// The pose generator's generation mesh, or null when the generator does not dictate one.
		UE_API static USkeletalMesh* GetGenerationSkeletalMesh(UAnimGenOfflineGeneratorSection& Section);

		// The skeleton of the pose generator's generation mesh, or null when the
		// generator does not dictate one.
		UE_API static USkeleton* GetGenerationSkeleton(UAnimGenOfflineGeneratorSection& Section);

		// True when the bound character mesh can play the section's generated animations: skeletons are
		// compatible, the retargeter source matches the generation skeleton, or no generation mesh is set.
		UE_API static bool IsCharacterMeshCompatibleWithGenerator(ISequencer& Sequencer,
		                                                          UAnimGenOfflineGeneratorSection& Section);

		// Returns the generation mesh when swapping the bound character's mesh is applicable: its skeleton
		// is incompatible with the bound component's and no IK Retargeter bridges to it. Else nullptr.
		UE_API static USkeletalMesh* GetPendingCharacterMeshForGenerator(ISequencer& Sequencer,
		                                                                 UAnimGenOfflineGeneratorSection& Section);

		// Swaps the bound character's skeletal mesh, on the live component and for spawnables on the object template. Returns
		// true on change. Pose targets stored for another skeleton are dropped and added to the switch report of the section.
		UE_API static bool UpdateCharacterMesh(ISequencer& Sequencer,
		                                       UAnimGenOfflineGeneratorSection& Section,
		                                       USkeletalMesh* NewMesh);

		// Logs what a pose generator switch carried over and dropped. With bShowNotification a switch that dropped
		// something also shows one notification that lists the drops.
		UE_API static void ReportGeneratorSwitch(const UAnimGenOfflineGeneratorSection& Section,
		                                         const FAnimGenOfflineGeneratorChangeReport& Report,
		                                         bool bShowNotification);

		/**
		 * Refreshes retargeted data or queues generation after a mesh swap and flags incompatible Control Rigs.
		 * Returns false when the mesh is unchanged or no usable mesh is bound.
		 */
		UE_API static bool RefreshForCharacterMeshChange(ISequencer& Sequencer,
		                                                 UAnimGenOfflineGeneratorSection& Section);

		/**
		 * Regenerates a section whose bake predates the always-on retarget IK pass. The pass also feeds the
		 * reverse leg that builds the model's constraints, so a full background regeneration is requested
		 * where the generator supports one and the stored frame data is re-baked otherwise. Returns true
		 * only when the animation was refreshed in place, so a queued regeneration reports false and leaves
		 * the preview alone until it lands.
		 */
		UE_API static bool RefreshForLegacyRetargetBake(ISequencer& Sequencer,
		                                                UAnimGenOfflineGeneratorSection& Section);

		UE_API static AActor* FindActorForSection(const UAnimGenOfflineGeneratorSection& Section,
		                                          ISequencer& Sequencer);

		// Collects the Control Rig parameter tracks that drive the actor bound to BindingGuid, including
		// tracks that live on component child bindings of that actor.
		/** Returns the explicit animation component binding, or the original binding for legacy characters. */
		UE_API static FGuid GetAnimationTargetBinding(ISequencer& Sequencer, const FGuid& CharacterBinding);

		UE_API static void FindControlRigTracksForBinding(ISequencer& Sequencer,
		                                                  const FGuid& BindingGuid,
		                                                  TArray<UMovieSceneControlRigParameterTrack*>& OutTracks);

		// The managed authoring rig, or the legacy layered rig of an unconverted character.
		UE_API static UMovieSceneControlRigParameterTrack* FindPoseControlRigTrack(const UAnimGenOfflineGeneratorSection& Section,
			ISequencer& Sequencer);

		// Adds or associates a normal Control Rig and starts in generated animation viewing mode.
		UE_API static void SetupControlRigForBinding(ISequencer& Sequencer,
		                                                    const FGuid& BindingGuid,
		                                                    const FSoftObjectPath& ControlRigAssetPath = FSoftObjectPath(),
		                                                    bool bShowNotification = true,
		                                                    bool bReplaceEmptyRigTracks = false);

		// Records live control values and continuous rotations without changing channel defaults.
		UE_API static void RecordControlRigPose(ISequencer& Sequencer, UMovieSceneControlRigParameterSection& RigSection, FFrameNumber Tick);

		// Keys the full rig pose. ModifiedControlRig can resolve its owning track during an actor binding rebuild.
		UE_API static bool KeyAllControlRigControls(ISequencer& Sequencer,
		                                                   const FGuid& BindingGuid,
		                                                   FFrameNumber KeyTick,
		                                                   UControlRig* ModifiedControlRig = nullptr);

		// Keys every animatable control of the binding's pose Control Rigs at each tick with the values their
		// channels evaluate to there, pinning the pose. Channels with a row in PreEditValues key the captured value.
		UE_API static bool KeyAllControlRigControlsAtEvaluatedTimes(ISequencer& Sequencer,
		                                                                   const FGuid& BindingGuid,
		                                                                   TConstArrayView<FFrameNumber> KeyTicks,
		                                                                   const FControlRigChannelValues* PreEditValues = nullptr);

		// Captures the float channel values of the tracks' pose Control Rig sections at KeyTicks into InOutValues.
		// bBaseLayerOnly selects pin destinations. Unchanged captures are skipped unless bForce, returning true when run.
		UE_API static bool CaptureControlRigChannelValues(TConstArrayView<UMovieSceneControlRigParameterTrack*> ControlRigTracks,
		                                                         TConstArrayView<FFrameNumber> KeyTicks,
		                                                         bool bForce,
		                                                         FControlRigChannelValues& InOutValues, bool bBaseLayerOnly = false);

		// Visits every channel of the section's animatable, unmasked controls through the control channel
		// ranges, so the section weight, space, and constraint channels are never visited.
		UE_API static void VisitAnimatableControlChannels(UMovieSceneControlRigParameterSection& ControlRigSection,
		                                                  TArray<FRigControlElement*>& RigControlsScratch,
		                                                  TFunctionRef<void(FMovieSceneChannel&)> Visitor);

		// Snaps the section's layered FK Control Rig onto the stored keyframe pose and keys it at GridTick. Scrub the playhead
		// to GridTick and evaluate first. Returns false for a non-FK layered rig or a keyframe not fitting the bound skeleton.
		UE_API static bool SnapLayeredControlRigToStoredPose(ISequencer& Sequencer,
		                                                     UAnimGenOfflineGeneratorSection& Section,
		                                                     const FAnimGenOfflineTargetPoseKeyframe& Keyframe,
		                                                     FFrameNumber GridTick);

		// Moves or copies pose Control Rig keys, resolving overlapping moves against the final set.
		// Stationary destination keys win unless bReplaceDestinationKeys is set.
		UE_API static bool MoveControlRigKeys(ISequencer& Sequencer,
		                                             const FGuid& BindingGuid,
		                                             TConstArrayView<TPair<FFrameNumber, FFrameNumber>> KeyMoves,
		                                             TConstArrayView<TPair<FFrameNumber, FFrameNumber>> KeyCopies = {},
		                                             bool bReplaceDestinationKeys = false);

		// Returns the existing binding for the actor in the focused sequence, or an invalid guid.
		// Pure lookup that never creates a binding, so it is safe to call during undo/redo.
		UE_API static FGuid GetBindingGuidForActor(ISequencer& Sequencer,
		                                           AActor* Actor);

		/** Samples the configured Main Mesh frame and validates fixed offsets throughout the range. */
		UE_API static bool SampleCharacterTransforms(const UAnimGenOfflineGeneratorSection& Section, ISequencer& Sequencer, const FFrameRate& FrameRate,
			const TArray<FFrameNumber>& FrameNumbers, TArray<FTransform>& OutTransforms, FText& OutError);

		/** Setting bMuteGeneratorTracks false preserves the caller's pose source while sampling Main Mesh frames. */
		UE_API static bool SampleCharacterTransforms(const UAnimGenOfflineGeneratorSection& Section, ISequencer& Sequencer, const FFrameRate& FrameRate,
			const TArray<FFrameNumber>& FrameNumbers, TArray<FTransform>& OutTransforms, FText& OutError, bool bMuteGeneratorTracks);

		/** Converts generated component trajectories into actor keys relative to evaluated attachment sockets. */
		UE_API static bool BuildCharacterActorTransforms(const UAnimGenOfflineGeneratorSection& Section, ISequencer& Sequencer,
			const FAnimGenOfflineFrameData& FrameData, TArray<FTransform>& OutTransforms, FText& OutError);

		UE_API static bool SampleCharacterBoneTransforms(const UAnimGenOfflineGeneratorSection& Section, ISequencer& Sequencer, const FFrameRate& FrameRate,
			const TArray<FFrameNumber>& FrameNumbers, TArray<FTransform>& OutBoneTransforms, TArray<FName>& OutBoneNames,
			bool bMuteGeneratorTracks, TArray<FTransform>* OutComponentTransforms, FText& OutError);

		UE_API static void SampleActorTransforms(AActor* Actor,
		                                         ISequencer& Sequencer,
		                                         const FFrameRate& FrameRate,
		                                         const TArray<FFrameNumber>& FrameNumbers,
		                                         TArray<FTransform>& OutTransforms);

		// Setting bMuteGeneratorTracks false preserves the caller's pose source while sampling the actor frames.
		// OutTransforms comes back empty when no actor is bound at one of the frames, such as a despawned spawnable.
		UE_API static void SampleActorTransforms(AActor* Actor,
		                                         ISequencer& Sequencer,
		                                         const FFrameRate& FrameRate,
		                                         const TArray<FFrameNumber>& FrameNumbers,
		                                         TArray<FTransform>& OutTransforms,
		                                         bool bMuteGeneratorTracks);

		/** Ticks the spline rails the actor is attached to, outermost first, since a rail only moves its attached actor when it ticks. */
		UE_API static void UpdateAttachParentRails(const AActor& Actor);

		// World-space bone transforms for MeshComp at each frame. OutBoneTransforms is flat, sized
		// Frames*NumBones, indexed [Frame*NumBones + Bone]. Names in OutBoneNames. Muting the generator
		// track excludes the generated animation from the pose. Keep it unmuted when a layered Control Rig
		// poses on top of the generated animation, so the captured pose matches what the user sees.
		// OutActorTransforms, when non-null, receives the actor's world transform at each frame, saving
		// callers that need both a second scrub through SampleActorTransforms.
		UE_API static void SampleActorBoneTransforms(AActor* Actor,
		                                             USkeletalMeshComponent* MeshComp,
		                                             ISequencer& Sequencer,
		                                             const FFrameRate& FrameRate,
		                                             const TArray<FFrameNumber>& FrameNumbers,
		                                             TArray<FTransform>& OutBoneTransforms,
		                                             TArray<FName>& OutBoneNames,
		                                             bool bMuteGeneratorTracks = true,
		                                             TArray<FTransform>* OutActorTransforms = nullptr);

		UE_API static UWorld* GetSequencerWorld(const ISequencer& InSequencer);

		UE_API static TSharedPtr<ISequencer> GetLevelEditorSequencer();

		UE_API static UMovieSceneFolder* FindFolderForGuid(UMovieScene* MovieScene,
		                                                   const FGuid& Guid);

		struct UE_API FAnimGenOfflineCreateCharacterInput
		{
			FString FolderName = TEXT("New Character");
			USkeletalMesh* SkeletalMesh = nullptr;
			AActor* PreparedActor = nullptr;
			AActor* ExistingActor = nullptr;
			bool bAdoptExistingActor = false;
			FInstancedStruct CharacterSettings;
			UMovieSceneControlRigParameterTrack* RigTrackToAdopt = nullptr;
			FAnimGenOfflineComponentLocator MainMesh;
			FGuid ExistingActorBinding;
			FText Error;
			FColor SplineColor = FColor::White;
			bool bAutoExpandFolder = false;
			bool bAutoSelect = false;
			bool bUseSplinePointRotation = false;
			// When true, the main and spline actors are added as spawnables (MovieScene owns a template).
			// When false, they are added as possessables referencing the actors spawned into the world.
			bool bSpawnable = false;
			// When true, a spline actor is created and the character is attached to it, so it follows the
			// spline. When false, the character gets no spline, attach track, or rail position track.
			bool bCreateSpline = true;
			// When true, the character binding keeps a transform track.
			bool bAddTransformTrack = false;
			// When true, a persistent Control Rig is set up on the character to author poses separately from the
			// generated animation. See SetupControlRigForBinding.
			bool bSetupLayeredControlRig = false;
			// The control rig to add when bSetupLayeredControlRig is true. Empty falls back to an FK rig.
			FSoftObjectPath ControlRigAssetPath;
			// When set, this instance is reparented onto the generator section.
			TObjectPtr<UAnimGenOfflinePoseGenerator> PoseGenerator = nullptr;
			// Importers can request a default generator when no instance is supplied.
			bool bCreateDefaultPoseGenerator = true;
		};

		struct UE_API FAnimGenOfflineCreateCharacterOutput
		{
			TWeakObjectPtr<AActor> MainActor;
			TWeakObjectPtr<AAnimGenOfflineSplineActor> SplineActor;
			TWeakObjectPtr<UAnimGenOfflineGeneratorTrack> GeneratorTrack;
			TWeakObjectPtr<UAnimGenOfflineGeneratorSection> GeneratorSection;
			TWeakObjectPtr<UMovieScene3DAttachTrack> AttachTrack;
			TWeakObjectPtr<UMovieScene3DAttachSection> AttachSection;
			TWeakObjectPtr<UMovieSceneFolder> Folder;
			FGuid MainActorBinding;
			FGuid SplineActorBinding;
			// Mirrors the input's bCreateSpline, so IsValid only demands the spline members when a
			// spline was asked for.
			bool bCreatedSpline = false;

			bool IsValid() const
			{
				if (bCreatedSpline &&
					!(SplineActor.IsValid() && SplineActorBinding.IsValid() && AttachTrack.IsValid() && AttachSection.IsValid()))
				{
					return false;
				}
				return MainActor.IsValid() && MainActorBinding.IsValid() && GeneratorTrack.IsValid() && GeneratorSection.IsValid();
			}
		};

		// Frees a registered component from an attach parent that no longer holds it, such as the mount of a spline actor an undo
		// removed. The relative transform stays and becomes the world transform. Returns whether the component was freed.
		UE_API static bool ReleaseStaleAttachParent(USceneComponent& Component);

		/** How the tracks of a parent binding place its rail at the first frame of an attach section that ties another binding to it. */
		struct FSplineAttachStart
		{
			FGuid SplineBinding;
			FGuid AttachedBinding;
			TRange<FFrameNumber> AttachRange;

			// Unset when the parent binding has no track for the value, and the rail then keeps what its actor holds.
			TOptional<float> PositionOnRail;
			TOptional<float> FacingYawOffset;
		};

		/** A binding that lost the spline rail it was attached to, with the world transform its actor had where that attachment started. */
		struct FDetachedSplinePlacement
		{
			FGuid Binding;
			TRange<FFrameNumber> AttachRange;
			FTransform WorldTransform;

			// The rail actor the bound actor was attached to. It can outlive its binding, and the actor then has to let go of it.
			TWeakObjectPtr<AActor> RailActor;
		};

		/**
		 * Reads, for every attach section of the movie scene, where the rail position and facing yaw offset tracks of its parent
		 * binding put the rail at the first frame of that section. The result is what CollectPlacementsOfRemovedSpline needs once
		 * the parent binding and its tracks are gone, so it has to be read while they still exist.
		 * @param OutStarts Receives one entry per attach section. Existing entries are dropped.
		 */
		UE_API static void CollectSplineAttachStarts(const UMovieScene& MovieScene, TArray<FSplineAttachStart>& OutStarts);

		/**
		 * Collects a placement for every binding that an attach section ties to RemovedSplineBinding. Call it right after something
		 * other than DeleteBindingAndActor removed that binding from the focused movie scene, while its spline actor still exists.
		 * Each world transform is the transform the bound actor has relative to its parent, applied to the mount of the rail put
		 * where the attachment starts, so it does not depend on where the playhead is. Only a spline actor of this plugin that is
		 * driven by hand through its relative rail position is handled. Other rails get no placement and stay as they are.
		 * @param AttachStarts Rail states read by CollectSplineAttachStarts before the binding was removed.
		 * @param OutPlacements Receives the placements. Existing entries are kept.
		 */
		UE_API static void CollectPlacementsOfRemovedSpline(ISequencer& Sequencer, const FGuid& RemovedSplineBinding,
			TConstArrayView<FSplineAttachStart> AttachStarts, TArray<FDetachedSplinePlacement>& OutPlacements);

		/**
		 * Removes the attach sections that still point at RemovedSplineBinding and gives the placements to their bindings, so
		 * the actors stay where they stood on the spline. DeleteBindingAndActor does the same for a spline it deletes itself.
		 * Nothing happens when the binding exists again, or for a binding whose attach sections no longer point at it, which
		 * is what converting a binding between spawnable and possessable leaves behind.
		 */
		UE_API static void ApplyPlacementsOfRemovedSpline(ISequencer& Sequencer, const FGuid& RemovedSplineBinding,
			TConstArrayView<FDetachedSplinePlacement> Placements);

		// Frees every character with a Generated Animation section in the focused sequence from a stale attach parent.
		// Returns how many components were freed. A free or correctly attached character is left alone.
		UE_API static int32 ReleaseStaleCharacterAttachments(ISequencer& Sequencer);

		// Spawns a transient spline actor in World, binds it into the focused sequence and attaches
		// MainActorBinding to it. Returns false without touching the sequence when World is null.
		UE_API static bool CreateSplineActorAndAttach(ISequencer& Sequencer,
		                                              const FGuid& MainActorBinding,
		                                              UWorld* World,
		                                              const FString& ActorName,
		                                              UMovieScene3DAttachSection* AttachSection,
		                                              bool bUseSplinePointRotation,
		                                              FColor SplineColor);

		// Binds the actors into the focused sequence and builds the tracks the input asked for.
		// SplineActor is null when the character is created without a spline.
		UE_API static void AddCharacterToSequencer(ISequencer& Sequencer,
		                                           const FAnimGenOfflineCreateCharacterInput& Input,
		                                           AActor* MainActor,
		                                           AAnimGenOfflineSplineActor* SplineActor,
		                                           FAnimGenOfflineCreateCharacterOutput& Output,
		                                           FText* OutError = nullptr);

		UE_API static bool CreateCharacter(FAnimGenOfflineCreateCharacterInput& Input,
		                                   FAnimGenOfflineCreateCharacterOutput& Output);

		// Removes a binding with its bound actor and the constraint sections of other bindings that point at it. A binding whose
		// actor is not owned keeps the actor, the binding and its other tracks, and loses only its generated animation.
		UE_API static bool DeleteBindingAndActor(ISequencer& Sequencer,
		                                         UMovieScene& MovieScene,
		                                         const FGuid& BindingGuid);

		// Whether removing the binding may destroy its actor. False once the binding is tagged as adopted or holds a section
		// that does not own the actor, which is how a track added to an actor that was already there is marked.
		UE_API static bool OwnsBoundActor(const ISequencer& Sequencer, const UMovieScene& MovieScene, const FGuid& BindingGuid);

		// Sets whether a section that was just added owns the actor of its binding. It does only when another generated
		// animation section of the binding owns it, so an Add Character character keeps owning its actor.
		UE_API static void InitializeActorOwnershipOfAddedSection(UAnimGenOfflineGeneratorSection& NewSection);

		// Removes one generated animation section, and its generator track with the tracks that track owns once it is empty.
		// The actor, the binding and what the user made stay. The caller opens the transaction and refreshes Sequencer.
		UE_API static bool RemoveGeneratedAnimationSection(ISequencer& Sequencer, UMovieScene& MovieScene,
		                                                   UAnimGenOfflineGeneratorSection& Section, bool& bOutRemovedTrack);

		UE_API static void CollectAllGeneratorSectionsForBinding(const ISequencer& Sequencer,
		                                                         const FGuid& BindingGuid,
		                                                         TArray<UAnimGenOfflineGeneratorSection*>& OutSections);

		UE_API static void CollectAllGeneratorSections(const ISequencer& Sequencer,
		                                               TArray<UAnimGenOfflineGeneratorSection*>& OutSections);

		UE_API static void CollectAllExportableGeneratorSections(const ISequencer& Sequencer,
		                                                         TArray<UAnimGenOfflineGeneratorSection*>& OutSections);

		UE_API static int32 CalcNumGeneratorSections(const ISequencer& Sequencer);

		// True as soon as one generator section is found, allocating nothing. Prefer this over comparing
		// CalcNumGeneratorSections against zero, since widget visibility bindings re-ask every tick.
		UE_API static bool HasAnyGeneratorSection(const ISequencer& Sequencer);

		// One global setting to display for the generators in a sequence: its registered ID plus the
		// display names of the generators listing it. Consumed by the Sequencer toolbar dropdown.
		struct FDisplayedGlobalSetting
		{
			FName SettingId;
			FString UsedByNames;

			bool operator==(const FDisplayedGlobalSetting& Other) const
			{
				return SettingId == Other.SettingId && UsedByNames == Other.UsedByNames;
			}
		};

		// The global settings the pose generators in the open sequence list, in first-seen order so each
		// generator's settings stay grouped. An ID shared across generators appears once.
		UE_API static void CollectDisplayedGlobalSettings(const ISequencer& Sequencer,
		                                                  TArray<FDisplayedGlobalSetting>& OutSettings);

		// Generates every outdated generator section in the focused sequence, see GenerateAnimations.
		UE_API static void GenerateAllAnimations(ISequencer& Sequencer);

		// Generates the outdated sections (GetNeedsRegenerate) among Sections. Synchronous generators run inline behind
		// a modal dialog in one transaction, async ones queue on the generation manager, which reports the whole batch.
		UE_API static void GenerateAnimations(ISequencer& Sequencer, TConstArrayView<UAnimGenOfflineGeneratorSection*> Sections);

		// Runs the Generate All Animations command (Sequencer toolbar button and key chord): generates all while the manager
		// is idle, cancels every queued and running generation while it is busy. Guards on the CanExecute check itself.
		UE_API static void ExecuteGenerateAllAnimationsCommand(ISequencer& Sequencer);

		// Whether the Generate All Animations command can run: the manager is busy (the command then
		// cancels) or the open sequence contains at least one generator section to generate.
		UE_API static bool CanExecuteGenerateAllAnimationsCommand(const ISequencer& Sequencer);

		// Batch exports every exportable Generated Animation section of the open sequence and reports the result.
		// The report names the sections left out for a missing output asset, since those need the user to act.
		UE_API static void ExportAllAnimations(const ISequencer& Sequencer);

		// The first condition that keeps a batch export from exporting the section, checked in the enum's order.
		UE_API static EAnimGenOfflineBatchExportSkipReason GetBatchExportSkipReason(const UAnimGenOfflineGeneratorSection& Section);

		// Opens the Select Output Animation Asset dialog and stores the chosen asset as the section's export output.
		// Returns false when the dialog is cancelled, which leaves the section unchanged. Game thread only.
		UE_API static bool PromptForExportOutputAsset(UAnimGenOfflineGeneratorSection& Section);

		// Content folder the export dialogs last saved into, which is where the next one opens. This is dialog
		// state and no export reads it, so it is unsynchronized and both accessors are game thread only.
		static FString GetLastExportFolder();
		static void SetLastExportFolder(const FString& FolderPath);

		UE_API static void RearrangeActors(ISequencer& Sequencer,
		                                   const TArray<AActor*>& ActorsToReposition,
		                                   const TArray<FGuid>& MainActorGuids,
		                                   float Padding);

		UE_API static void SetFocusOnSequencerWindow(const ISequencer& Sequencer);

		UE_API static void ZoomSequencerToPlayRange(ISequencer& Sequencer,
		                                            bool bAnimateViewTransition);

		UE_API static TSharedPtr<SNotificationItem> ShowNotification(const FText& Text,
		                                    const FText& SubText,
		                                    SNotificationItem::ECompletionState CompletionState = SNotificationItem::CS_None,
		                                    float Duration = 8.0f,
		                                    FSimpleDelegate HyperLinkDelegate = FSimpleDelegate(),
		                                    FText HyperLinkText = FText(),
		                                    bool bShowDismissButton = false);

		UE_API static bool OpenAssetInEditor(const FString& AssetPath);

		UE_API static bool OpenAssetInEditor(const UObject* Asset);

		UE_API static bool ExportAnimationSequence(UAnimGenOfflineGeneratorSection& Section, bool bLastFrameIsClosingKey = false);

		UE_API static void ClearAnimation(UAnimGenOfflineGeneratorSection& Section);

		// BoneCapture, when set, receives the retargeted component-space positions of each requested
		// bone that resolves on the target skeleton, one per baked frame, e.g. to relocate the
		// foot-contact markers onto the character. Unresolved bones keep empty position arrays.
		// The capture is only meaningful on a true return. Every failure exits before the capture is
		// touched, so a reused capture struct then still holds the previous bake's contents.
		UE_API static bool RetargetAnimSequence(UAnimSequence* AnimSequence, UIKRetargeter* Retargeter,
		                                        FAnimGenOfflineRetargetBoneCapture* BoneCapture = nullptr,
		                                        USkeletalMesh* ActualSourceMesh = nullptr,
		                                        USkeletalMesh* ActualTargetMesh = nullptr);

		// Assign near-lossless bone compression before the sequence is populated so generated motion
		// previews and exports without the key-reduction artifacts of the default ACL settings.
		UE_API static void ApplyHighFidelityCompressionSettings(UAnimSequence& AnimSequence);

		// Generates the animation for a section and shows success/failure notifications.
		// Also applies the rewind, zoom and focus editor settings on success.
		UE_API static void GenerateAnimation(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section);

		// Apply the rewind, play range, focus and zoom editor settings for freshly generated content
		// spanning PlayRange. Shared by single-section generates and the generation manager's batches.
		UE_API static void ApplyPostGenerationViewSettings(ISequencer& Sequencer, const TRange<FFrameNumber>& PlayRange);

		// Apply the rewind, play range, focus and zoom editor settings and show the success
		// notification. Shared by the synchronous path and the asynchronous generation manager.
		UE_API static void ShowGenerationSucceeded(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section);

		// Show the generation failure notification with a link to the log.
		UE_API static void ShowGenerationFailed();

		// Exports the section's animation sequence and shows success/failure notifications. A section with no
		// output asset asks for one first, and cancelling that dialog cancels the export.
		UE_API static void ExportAnimationWithNotification(UAnimGenOfflineGeneratorSection& Section);

		// Generates the trajectory spline for a section with its trajectory generator, or with GeneratorOverride when given.
		// Creates the spline actor and attach setup when missing. Returns false with OutError set when nothing was generated.
		UE_API static bool GenerateTrajectory(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section,
			UAnimGenOfflineTrajectoryGenerator* GeneratorOverride, FText& OutError);

		// Generates the trajectory spline for a section, creating the spline actor and attach setup when
		// missing, and shows success/failure notifications. Overwrites all keyframes in the trajectory track.
		UE_API static void GenerateTrajectoryWithNotification(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section);

		// Clears the section's generated animation and shows a notification.
		UE_API static void ClearAnimationWithNotification(UAnimGenOfflineGeneratorSection& Section);

		// Clears the generated animations of the given sections in one transaction and shows one notification.
		UE_API static void ClearAnimationsWithNotification(TConstArrayView<UAnimGenOfflineGeneratorSection*> Sections);

		// Makes VariationIndex active and re-bakes it into the anim sequence in a transaction. Does nothing
		// when dependencies are missing or invalid. On failure, restores the previous index and notifies.
		UE_API static void SetActiveVariation(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section, int32 VariationIndex);
	};
} // namespace UE::AnimGenOffline

#undef UE_API
