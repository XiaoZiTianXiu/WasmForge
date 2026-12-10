// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Misc/FrameNumber.h"

#define UE_API ANIMGENOFFLINE_API

class ISequencer;
class UAnimGenOfflineGeneratorSection;
enum class EAnimGenOfflineEffector : uint8;
struct FMovieSceneAudioTriggerChannel;

namespace UE::AnimGenOffline
{
	// Which keyframes a reconcile pass refreshes. Both modes resample new keys and keys flagged for
	// recapture on the section, existing captures are reused so target poses survive regeneration.
	enum class ETargetSampleMode : uint8
	{
		// Generation-time pass, ignores the playhead.
		Full,

		// Live preview pass. The key under the playhead captures the pose the user sees when that key is
		// new or flagged for recapture, unless a managed Control Rig is previewing without being edited.
		Incremental
	};

	// Reconcile the section's target-pose keyframes into the section's TargetPoseData, in UE world space.
	// Covers every frame flagged by the generator's target pose channel or any of its effector channels,
	// since all targets at a frame share one captured pose. Returns false on a hard failure (no actor or
	// mesh). bRefreshActorTransforms false skips re-sampling the per-key actor transforms and their
	// retarget, valid for pose-only edits (Control Rig posing). Full mode always refreshes them.
	UE_API bool ReconcileTargetPoses(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section, ETargetSampleMode Mode,
	                                 bool bRefreshActorTransforms = true);

	// Explicit generated capture samples both bones and their anchor from the generated evaluation source.
	UE_API bool ReconcileTargetPoses(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section, ETargetSampleMode Mode,
	                                 bool bRefreshActorTransforms, bool bCaptureGeneratedPose);

	// Records the keys at KeyTicks as known to the last reconcile, so the next reconcile keeps the stored target of their frame
	// and captures nothing new. Covers pose and effector channels, or the target transform channel with bTransformKeys.
	UE_API void MarkTargetKeysAsReconciled(UAnimGenOfflineGeneratorSection& Section, TConstArrayView<FFrameNumber> KeyTicks,
	                                       bool bTransformKeys = false);

	// Keys the authoring Control Rig at newly created target pose and effector keys. Target Transform keys never
	// pin the rig. ChangedFrames limits the scan. Call in the originating transaction so pin and key undo together.
	UE_API bool KeyControlRigPinsForNewTargetKeys(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section,
	                                               TConstArrayView<FFrameNumber> ChangedFrames);

	// Collects the grid ticks of the target-pose keyframes directly before and after each tick in SubjectTicks,
	// for keying the authoring Control Rig there. Empty while the Enable Target Pose Stamping setting is off.
	UE_API void CollectNeighborTargetPoseStampTicks(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section,
	                                                TConstArrayView<FFrameNumber> SubjectTicks,
	                                                TArray<FFrameNumber>& OutNeighborTicks);

	// Collects the grid ticks of all the section's target-pose keyframes, every frame a neighbor stamp can key.
	// Empty while the Enable Target Pose Stamping setting is off.
	UE_API void CollectTargetPoseStampTicks(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section,
	                                        TArray<FFrameNumber>& OutTicks);

	// Adds a target-pose key, flagged for recapture, at the grid frame of every tick in KeyTicks that no
	// target channel keys yet. Call during the originating transaction so both key sets undo together.
	UE_API bool AddTargetPoseKeysForTicks(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section,
	                                      TConstArrayView<FFrameNumber> KeyTicks);

	// One key move in the focused sequence's tick resolution, as reported by the authoring Control Rig key diff.
	struct FAnimGenOfflineKeyMove
	{
		FFrameNumber FromTick;
		FFrameNumber ToTick;

		bool operator==(const FAnimGenOfflineKeyMove& Other) const
		{
			return FromTick == Other.FromTick && ToTick == Other.ToTick;
		}
	};

	// Moves the pose and effector keys on each move's FromTick grid frame to its ToTick, keeping their handles so the
	// next reconcile migrates the poses. A destination frame a channel already keys is overwritten with
	// bOverwriteDestinationKeys, otherwise that channel's move is skipped and reported through OutBlockedMoves.
	// Joins the caller's transaction.
	UE_API bool MoveTargetPoseKeysForTicks(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section,
	                                       TConstArrayView<FAnimGenOfflineKeyMove> Moves,
	                                       bool bOverwriteDestinationKeys = false,
	                                       TArray<FAnimGenOfflineKeyMove>* OutBlockedMoves = nullptr);

	// Adds a key on the generator's target pose channel at the playhead's grid frame, flagged for recapture, unless
	// that channel keys the frame already. Joins the caller's transaction. False off the grid or when nothing changed.
	UE_API bool AddTargetPoseKeyAtPlayhead(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section);

	// Keys a supported pose target channel by its stable ID and marks its shared pose for recapture.
	UE_API bool AddPoseTargetChannelKeyAtPlayhead(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section,
		FName ChannelId);

	// Places a planar target under the visible hips at root height, with facing relative to the reference pose.
	UE_API FTransform MakeVisualTargetTransform(const FTransform& RootWorldTransform,
		const FTransform& HipsWorldTransform, const FQuat& ReferenceHipsRotation);

	// Target transform variant of AddTargetPoseKeyAtPlayhead. The next reconcile captures the visible character.
	UE_API bool AddTargetTransformKeyAtPlayhead(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section);

	// End effector variant of AddTargetPoseKeyAtPlayhead, keying the channel the generator returns for Effector.
	UE_API bool AddEffectorTargetKeyAtPlayhead(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section,
	                                           EAnimGenOfflineEffector Effector);

	// Snaps the sequencer playhead onto the generator's sampling grid. OutPlayheadGridTick is the grid
	// frame in tick resolution. OutExistingChannelKeyTick is Channel's own key at that grid frame, which
	// decides whether a key has to be added. OutMergedKeyTick identifies the shared pose keyframe there
	// across all of the section's target channels, which is what the recapture mark keys off. Returns
	// false when the playhead is outside the section's sampling grid.
	UE_API bool FindTargetPoseKeyAtPlayhead(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section,
	                                        const FMovieSceneAudioTriggerChannel& Channel, FFrameNumber& OutPlayheadGridTick,
	                                        TOptional<FFrameNumber>& OutExistingChannelKeyTick,
	                                        TOptional<FFrameNumber>& OutMergedKeyTick);

	// Resolves the merged target-pose key a channel key tick belongs to, returning false when no merged key
	// carries the tick. OutGridTick is the key's grid frame, OutMergedKeyTick the stored keyframe's identity.
	UE_API bool FindTargetPoseKeyForTick(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section,
	                                     FFrameNumber KeyTick, FFrameNumber& OutGridTick, FFrameNumber& OutMergedKeyTick);

	// Captures new target transforms from the visible world pose without switching evaluation sources.
	// Stored targets remain fixed. Moved keys retain their transforms. OutNewKeyTicks receives newly created ticks.
	UE_API bool ReconcileTargetTransforms(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section, ETargetSampleMode Mode,
	                                      TArray<FFrameNumber>* OutNewKeyTicks = nullptr);
}

#undef UE_API
