// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineTargetPoseSampling.h"
#include "AnimGenOfflineEditorHelpers.h"
#include "AnimGenOfflineControlRigAuthoring.h"
#include "AnimGenOfflineEditorSettings.h"
#include "AnimGenOfflineGeneratorSection.h"
#include "AnimGenOfflineHelpers.h"
#include "AnimGenOfflineLog.h"
#include "AnimGenOfflinePoseGenerator.h"
#include "AnimGenOfflineRetargeting.h"
#include "MovieSceneToolHelpers.h"
#include "AnimGenOfflineTargetPoseData.h"
#include "Channels/MovieSceneAudioTriggerChannel.h"
#include "Components/SkeletalMeshComponent.h"
#include "Curves/KeyHandle.h"
#include "Editor.h"
#include "Engine/SkeletalMesh.h"
#include "GameFramework/Actor.h"
#include "ISequencer.h"
#include "MovieScene.h"
#include "MovieSceneSequence.h"
#include "ReferenceSkeleton.h"
#include "ScopedTransaction.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

#define LOCTEXT_NAMESPACE "AnimGenOfflineTargetPoseSampling"

namespace UE::AnimGenOffline
{
	FTransform MakeVisualTargetTransform(const FTransform& RootWorldTransform,
		const FTransform& HipsWorldTransform, const FQuat& ReferenceHipsRotation)
	{
		const FVector HipsPosition = HipsWorldTransform.GetTranslation();
		const FQuat FacingRotation = (HipsWorldTransform.GetRotation() * ReferenceHipsRotation.Inverse()).GetNormalized();
		return FTransform(FRotator(0.0, FacingRotation.Rotator().Yaw, 0.0),
			FVector(HipsPosition.X, HipsPosition.Y, RootWorldTransform.GetTranslation().Z));
	}

	namespace
	{
		bool KeyControlRigPins(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section,
			TConstArrayView<FFrameNumber> Ticks)
		{
			if (FAnimGenOfflineControlRigAuthoring::FindTrack(Sequencer, Section.GetBindingGuid()) &&
				!FAnimGenOfflineControlRigAuthoring::IsEditing(Sequencer, Section.GetBindingGuid()) &&
				!FAnimGenOfflineControlRigAuthoring::IsEditingGeneratedPose(Sequencer, Section.GetBindingGuid()))
			{
				FText Error;
				if (!FAnimGenOfflineControlRigAuthoring::KeyGeneratedPoses(Sequencer, Section, Ticks, true, Error))
				{
					UE_LOGF(LogAnimGenOffline, Warning, "Could not pin generated Control Rig poses: %ls", *Error.ToString());
					return false;
				}
				return true;
			}
			return FAnimGenOfflineEditorHelpers::KeyAllControlRigControlsAtEvaluatedTimes(
				Sequencer, Section.GetBindingGuid(), Ticks);
		}

		bool SampleVisibleTargetTransforms(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section,
			AActor& Actor, const TArray<FFrameNumber>& FrameNumbers, TArray<FTransform>& OutTransforms)
		{
			OutTransforms.Reset();
			USkeletalMeshComponent* MeshComponent = FAnimGenOfflineEditorHelpers::FindSkeletalMeshComponent(&Section, Sequencer);
			const USkeletalMesh* Mesh = MeshComponent ? MeshComponent->GetSkeletalMeshAsset() : nullptr;
			if (!MeshComponent || !Mesh || Mesh->GetRefSkeleton().GetNum() == 0)
			{
				return false;
			}
			const FReferenceSkeleton& Skeleton = Mesh->GetRefSkeleton();
			const UAnimGenOfflinePoseGenerator* Generator = Section.GetPoseGenerator();
			const FName GenerationHips = Generator ? Generator->GetEffectorBoneName(EAnimGenOfflineEffector::Hips) : NAME_None;
			const FName CharacterHips = ResolveCharacterBoneName(Section, Sequencer, GenerationHips);
			const int32 HipsIndex = Skeleton.FindBoneIndex(CharacterHips);
			const int32 PlacementBoneIndex = HipsIndex != INDEX_NONE ? HipsIndex : 0;
			FTransform ReferenceHips = Skeleton.GetRefBonePose()[PlacementBoneIndex];
			for (int32 ParentIndex = Skeleton.GetParentIndex(PlacementBoneIndex); ParentIndex != INDEX_NONE;
				ParentIndex = Skeleton.GetParentIndex(ParentIndex))
			{
				ReferenceHips = ReferenceHips * Skeleton.GetRefBonePose()[ParentIndex];
			}
			const FQuat ReferenceRotation = ReferenceHips.GetRotation();
			const auto ReadVisibleTransform = [MeshComponent, PlacementBoneIndex, ReferenceRotation](FTransform& OutTransform)
			{
				MeshComponent->HandleExistingParallelEvaluationTask(true, true);
				const TArray<FTransform>& Pose = MeshComponent->GetComponentSpaceTransforms();
				if (!Pose.IsValidIndex(PlacementBoneIndex))
				{
					return false;
				}
				const FTransform ComponentTransform = MeshComponent->GetComponentTransform();
				const FTransform RootWorldTransform = Pose[0] * ComponentTransform;
				const FTransform HipsWorldTransform = Pose[PlacementBoneIndex] * ComponentTransform;
				if (RootWorldTransform.ContainsNaN() || HipsWorldTransform.ContainsNaN())
				{
					return false;
				}
				OutTransform = MakeVisualTargetTransform(RootWorldTransform, HipsWorldTransform, ReferenceRotation);
				return true;
			};
			OutTransforms.SetNum(FrameNumbers.Num());
			if (FrameNumbers.Num() == 1 && Sequencer.GetLocalTime().Time == FFrameTime(FrameNumbers[0])
				&& ReadVisibleTransform(OutTransforms[0]))
			{
				return true;
			}
			if (Section.HasExplicitMainMesh())
			{
				const UMovieScene* MovieScene = Section.GetMovieScene();
				TArray<FTransform> WorldPoses;
				TArray<FName> BoneNames;
				FText Error;
				if (!MovieScene || !FAnimGenOfflineEditorHelpers::SampleCharacterBoneTransforms(Section, Sequencer,
					MovieScene->GetTickResolution(), FrameNumbers, WorldPoses, BoneNames, false, nullptr, Error) ||
					!BoneNames.IsValidIndex(PlacementBoneIndex) || WorldPoses.Num() != FrameNumbers.Num() * BoneNames.Num())
				{
					OutTransforms.Reset();
					return false;
				}
				for (int32 FrameIndex = 0; FrameIndex < FrameNumbers.Num(); ++FrameIndex)
				{
					const int32 PoseOffset = FrameIndex * BoneNames.Num();
					OutTransforms[FrameIndex] = MakeVisualTargetTransform(WorldPoses[PoseOffset],
						WorldPoses[PoseOffset + PlacementBoneIndex], ReferenceRotation);
				}
				return true;
			}
			const FScopedControlRigPoseSource PoseSource(Sequencer, Section.GetBindingGuid(), EControlRigPoseSource::Current);
			const int32 PreviousLOD = MeshComponent->GetForcedLOD();
			MeshComponent->SetForcedLOD(1);
			MeshComponent->UpdateLODStatus();
			bool bSampledAllFrames = true;
			MovieSceneToolHelpers::RunSequencerTask(&Sequencer, Actor.GetWorld(), FrameNumbers,
				[MeshComponent, &ReadVisibleTransform, &OutTransforms, &bSampledAllFrames](int32 FrameIndex)
				{
					MeshComponent->TickAnimation(0.0f, false);
					MeshComponent->RefreshBoneTransforms();
					MeshComponent->RefreshFollowerComponents();
					MeshComponent->FinalizeBoneTransform();
					bSampledAllFrames &= ReadVisibleTransform(OutTransforms[FrameIndex]);
				});
			MeshComponent->SetForcedLOD(PreviousLOD);
			MeshComponent->UpdateLODStatus();
			if (!bSampledAllFrames)
			{
				OutTransforms.Reset();
			}
			return bSampledAllFrames;
		}

		// One grid-snapped target keyframe: its source channel tick, its frame index relative to the
		// section start, and the frame number on the sampling grid.
		struct FTargetKey
		{
			int32 KeyTick = 0;
			int32 FrameIndex = 0;
			FFrameNumber FrameNumber;
		};

		// Sequencer lets a key or the playhead sit at the section's exclusive end, which snaps one past the
		// last grid frame. Fold it onto the last frame so the authored target is not dropped and its data deleted.
		int32 FoldExclusiveEndFrameIndex(int32 FrameIndex, int32 NumFrames)
		{
			return FrameIndex == NumFrames ? NumFrames - 1 : FrameIndex;
		}

		int32 GetGridFrameIndex(FFrameTime Time, TConstArrayView<FFrameNumber> FrameNumbers,
			FFrameRate TickResolution, FFrameRate TargetFrameRate)
		{
			if (FrameNumbers.IsEmpty())
			{
				return INDEX_NONE;
			}
			const FFrameTime RelativeTime = Time - FFrameTime(FrameNumbers[0]);
			const int32 FrameIndex = FFrameRate::TransformTime(RelativeTime, TickResolution, TargetFrameRate).RoundToFrame().Value;
			return FoldExclusiveEndFrameIndex(FrameIndex, FrameNumbers.Num());
		}

		// Grid frame index of a channel key tick, or INDEX_NONE when the tick snaps outside the grid.
		int32 TickToGridFrameIndex(int32 Tick, TConstArrayView<FFrameNumber> FrameNumbers,
			FFrameRate TickResolution, FFrameRate TargetFrameRate)
		{
			const int32 FrameIndex = GetGridFrameIndex(
				FFrameTime(FFrameNumber(Tick)), FrameNumbers, TickResolution, TargetFrameRate);
			return FrameNumbers.IsValidIndex(FrameIndex) ? FrameIndex : INDEX_NONE;
		}

		// Snap a trigger channel's keys onto the target frame grid. Keys outside the grid are skipped and
		// keys that snap to the same grid frame collapse onto the first (input is time-sorted).
		void BuildTargetKeys(const FMovieSceneAudioTriggerChannel& Channel,
		                     const TArray<FFrameNumber>& AllFrameNumbers,
		                     FFrameRate TickResolution,
		                     FFrameRate TargetFrameRate,
		                     TArray<FTargetKey>& OutKeys)
		{
			OutKeys.Reset();

			const int32 NumFrames = AllFrameNumbers.Num();
			if (NumFrames == 0)
			{
				return;
			}

			const TArrayView<const FFrameNumber> KeyTimes = Channel.GetTimes();
			OutKeys.Reserve(KeyTimes.Num());
			for (const FFrameNumber& KeyTime : KeyTimes)
			{
				const int32 FrameIndex = GetGridFrameIndex(
					FFrameTime(KeyTime), AllFrameNumbers, TickResolution, TargetFrameRate);
				if (FrameIndex < 0 || FrameIndex >= NumFrames)
				{
					continue;
				}

				if (OutKeys.Num() > 0 && OutKeys.Last().FrameIndex == FrameIndex)
				{
					continue;
				}

				OutKeys.Add(FTargetKey{KeyTime.Value, FrameIndex, AllFrameNumbers[FrameIndex]});
			}
		}

		// One grid frame flagged by at least one of a section's target channels, carrying every channel
		// tick that snapped to it plus what the frame constrains.
		struct FMergedTargetKey
		{
			int32 FrameIndex = 0;
			FFrameNumber FrameNumber;

			// Identity of the merged keyframe, taken from the target pose channel when it keyed this frame.
			int32 KeyTick = 0;

			// Distinct ticks across all channels. Sized for the target pose channel plus every effector.
			TArray<int32, TInlineAllocator<6>> SourceTicks;

			EAnimGenOfflineEffector Effectors = EAnimGenOfflineEffector::None;
			bool bIsFullBodyTarget = false;

			// Set when one of the ticks belongs to a key created since the last reconcile, possibly re-created
			// over a deleted one. Moved keys keep their handle and do not count, so their pose migrates instead.
			bool bHasNewKey = false;
		};

		// Channel roles keying the section's recorded key memory (tick by stable key handle). Stable
		// across generator re-instancing, which recreates the channel objects but keeps their keys.
		constexpr uint8 TargetPoseChannelRole = 0;
		constexpr uint8 TargetTransformChannelRole = 1;

		// Derived from the effector's flag bit rather than any iteration order, which callers of
		// GetEffectorValues must not depend on.
		uint8 GetEffectorChannelRole(EAnimGenOfflineEffector Effector)
		{
			return 2 + static_cast<uint8>(FMath::CountTrailingZeros(static_cast<uint32>(Effector)));
		}

		// One key that sits at another tick than the last reconcile recorded for its handle.
		struct FMovedChannelKey
		{
			FKeyHandle KeyHandle;
			int32 PreviousTick = 0;
			int32 CurrentTick = 0;
		};

		// Diff of one channel's keys against the last reconcile, derived from stable key handles so a moved
		// key stays distinguishable from a created one.
		struct FChannelKeyDiff
		{
			// Ticks of keys whose handle the last reconcile did not record: genuinely created keys.
			TSet<int32> NewKeyTicks;

			// Current tick to the tick the same key held at the last reconcile, for keys that moved.
			TMap<int32, int32> MovedTickRemap;

			// The moved keys themselves, for callers that need to know which handle moved where.
			TArray<FMovedChannelKey> MovedKeys;

			// Ticks of keys that sit where the last reconcile recorded them. A key moved onto one of these
			// ticks merges into the unmoved key's frame, whose stored pose stays the identity.
			TSet<int32> UnmovedTicks;

			void Reset()
			{
				NewKeyTicks.Reset();
				MovedTickRemap.Reset();
				MovedKeys.Reset();
				UnmovedTicks.Reset();
			}
		};

		// One key that moved onto a grid frame another key still holds unmoved, so the two keys are stacked there.
		struct FStackedTargetKeyMove
		{
			FMovieSceneAudioTriggerChannel* Channel = nullptr;
			uint8 ChannelRole = 0;
			FKeyHandle KeyHandle;
			int32 PreviousTick = 0;
			int32 CurrentTick = 0;
			int32 FrameIndex = 0;
		};

		/**
		 * Gathers the keys Channel currently holds under ChannelRole into OutNextKeysPerRole, tick by stable
		 * key handle, and diffs them against the recorded set into OutDiff. A role never recorded before
		 * produces an empty diff, so a fresh session records the existing keys without flagging every one as
		 * newly created. The stored record is read only, so a failed reconcile does not consume a recreated
		 * key's detection before its pose is captured. Commit the next map on success.
		 */
		void ReadRecordedChannelKeys(const TMap<uint8, TMap<FKeyHandle, int32>>& RecordedKeysPerRole, uint8 ChannelRole,
		                             FMovieSceneAudioTriggerChannel& Channel,
		                             TMap<uint8, TMap<FKeyHandle, int32>>& OutNextKeysPerRole,
		                             FChannelKeyDiff& OutDiff)
		{
			const TMap<FKeyHandle, int32>* PreviousKeys = RecordedKeysPerRole.Find(ChannelRole);

			OutDiff.Reset();
			const TArrayView<const FFrameNumber> KeyTimes = Channel.GetTimes();
			TMap<FKeyHandle, int32>& NextKeys = OutNextKeysPerRole.FindOrAdd(ChannelRole);
			NextKeys.Reset();
			NextKeys.Reserve(KeyTimes.Num());
			for (int32 KeyIndex = 0; KeyIndex < KeyTimes.Num(); ++KeyIndex)
			{
				const int32 KeyTick = KeyTimes[KeyIndex].Value;
				const FKeyHandle KeyHandle = Channel.GetHandle(KeyIndex);
				NextKeys.Add(KeyHandle, KeyTick);
				if (!PreviousKeys)
				{
					continue;
				}

				const int32* PreviousTick = PreviousKeys->Find(KeyHandle);
				if (!PreviousTick)
				{
					OutDiff.NewKeyTicks.Add(KeyTick);
				}
				else if (*PreviousTick != KeyTick)
				{
					OutDiff.MovedTickRemap.Add(KeyTick, *PreviousTick);
					OutDiff.MovedKeys.Add(FMovedChannelKey{KeyHandle, *PreviousTick, KeyTick});
				}
				else
				{
					OutDiff.UnmovedTicks.Add(KeyTick);
				}
			}
		}

		// Fold the keys read during a successful reconcile into the stored record, one role at a time so the
		// roles the other reconcile owns are left intact.
		void CommitRecordedChannelKeys(TMap<uint8, TMap<FKeyHandle, int32>>& RecordedKeysPerRole,
		                               TMap<uint8, TMap<FKeyHandle, int32>>& NextKeysPerRole)
		{
			for (TPair<uint8, TMap<FKeyHandle, int32>>& RolePair : NextKeysPerRole)
			{
				RecordedKeysPerRole.FindOrAdd(RolePair.Key) = MoveTemp(RolePair.Value);
			}
		}

		// Snap the target pose channel and every effector channel onto the grid, then merge them per grid
		// frame so each frame is sampled once no matter how many channels flagged it. Sorted by frame index.
		// Pure channel-time math, no sequencer evaluation, so calling it for every channel is cheap.
		// With both key maps set, keys whose handle PreviousKeysPerRole did not hold are marked new, keys at
		// a changed tick land in OutMovedTickRemap, and the current keys fill OutNextKeysPerRole.
		// Keys moved onto a frame another key holds unmoved are stacked. OutStackedMoves lists them, and with
		// bHoldStackedMovers they stay recorded at their previous tick so a later pass can still tell them apart
		// from the key they landed on. ForcedMoveTicks name destination ticks whose move keeps its remap even
		// though an unmoved key shares the tick, for a stacked key that is overwriting the one it landed on.
		void BuildMergedTargetKeys(UAnimGenOfflinePoseGenerator& Generator,
		                           const TArray<FFrameNumber>& AllFrameNumbers,
		                           FFrameRate TickResolution,
		                           FFrameRate TargetFrameRate,
		                           TArray<FMergedTargetKey>& OutKeys,
		                           const TMap<uint8, TMap<FKeyHandle, int32>>* PreviousKeysPerRole = nullptr,
		                           TMap<uint8, TMap<FKeyHandle, int32>>* OutNextKeysPerRole = nullptr,
		                           TMap<int32, int32>* OutMovedTickRemap = nullptr,
		                           TArray<FStackedTargetKeyMove>* OutStackedMoves = nullptr,
		                           bool bHoldStackedMovers = false,
		                           TConstArrayView<int32> ForcedMoveTicks = {})
		{
			OutKeys.Reset();
			if (OutStackedMoves)
			{
				OutStackedMoves->Reset();
			}

			TArray<FTargetKey> ChannelKeys;
			TMap<int32, int32> FrameIndexToKeyIndex;
			FChannelKeyDiff ChannelKeyDiff;
			TSet<int32> UnmovedTicks;
			TSet<int32> UnmovedFrameIndices;
			TSet<int32> PoseMovedTicks;
			TSet<int32> PoseUnmovedTicks;
			TArray<FStackedTargetKeyMove> MoveCandidates;

			auto MergeChannel = [PreviousKeysPerRole, OutNextKeysPerRole, OutMovedTickRemap, OutStackedMoves, bHoldStackedMovers,
				&AllFrameNumbers, TickResolution, TargetFrameRate, &OutKeys, &ChannelKeys, &FrameIndexToKeyIndex, &ChannelKeyDiff,
				&UnmovedTicks, &UnmovedFrameIndices, &PoseMovedTicks, &PoseUnmovedTicks, &MoveCandidates](FMovieSceneAudioTriggerChannel& Channel,
				EAnimGenOfflineEffector Effector, bool bIsFullBodyChannel, uint8 ChannelRole)
			{
				// The memory covers every key, including off-grid ones, so keys sliding into the grid on a
				// section resize do not read as newly created.
				if (PreviousKeysPerRole && OutNextKeysPerRole)
				{
					ReadRecordedChannelKeys(*PreviousKeysPerRole, ChannelRole, Channel,
						*OutNextKeysPerRole, ChannelKeyDiff);
				}
				else
				{
					ChannelKeyDiff.Reset();
				}

				BuildTargetKeys(Channel, AllFrameNumbers, TickResolution, TargetFrameRate, ChannelKeys);
				for (const FTargetKey& ChannelKey : ChannelKeys)
				{
					int32& KeyIndex = FrameIndexToKeyIndex.FindOrAdd(ChannelKey.FrameIndex, INDEX_NONE);
					if (KeyIndex == INDEX_NONE)
					{
						KeyIndex = OutKeys.Num();
						FMergedTargetKey& AddedKey = OutKeys.AddDefaulted_GetRef();
						AddedKey.FrameIndex = ChannelKey.FrameIndex;
						AddedKey.FrameNumber = ChannelKey.FrameNumber;
						AddedKey.KeyTick = ChannelKey.KeyTick;
					}

					FMergedTargetKey& MergedKey = OutKeys[KeyIndex];

					// Channels keyed at the same tick share one entry, so a deletion on one of them leaves the
					// identity intact for the others.
					MergedKey.SourceTicks.AddUnique(ChannelKey.KeyTick);
					if (bIsFullBodyChannel)
					{
						MergedKey.bIsFullBodyTarget = true;
					}
					else
					{
						MergedKey.Effectors |= Effector;
					}

					if (ChannelKeyDiff.NewKeyTicks.Contains(ChannelKey.KeyTick))
					{
						MergedKey.bHasNewKey = true;
					}
				}

				if (OutMovedTickRemap)
				{
					// First writer wins: the pose channel merges first, so its move owns the pre-move identity
					// when several channels' keys moved onto the same tick.
					for (const TPair<int32, int32>& MovedTick : ChannelKeyDiff.MovedTickRemap)
					{
						if (!OutMovedTickRemap->Contains(MovedTick.Key))
						{
							OutMovedTickRemap->Add(MovedTick.Key, MovedTick.Value);
						}
					}
					UnmovedTicks.Append(ChannelKeyDiff.UnmovedTicks);
					if (bIsFullBodyChannel)
					{
						for (const TPair<int32, int32>& MovedTick : ChannelKeyDiff.MovedTickRemap)
						{
							PoseMovedTicks.Add(MovedTick.Key);
						}
						PoseUnmovedTicks.Append(ChannelKeyDiff.UnmovedTicks);
					}
				}

				// Stacking is decided per grid frame once every channel is in, so remember the moves and the
				// frames the unmoved keys hold until then.
				if (OutStackedMoves || bHoldStackedMovers)
				{
					for (const FMovedChannelKey& MovedKey : ChannelKeyDiff.MovedKeys)
					{
						MoveCandidates.Add(FStackedTargetKeyMove{&Channel, ChannelRole, MovedKey.KeyHandle,
							MovedKey.PreviousTick, MovedKey.CurrentTick,
							TickToGridFrameIndex(MovedKey.CurrentTick, AllFrameNumbers, TickResolution, TargetFrameRate)});
					}
					for (const int32 UnmovedTick : ChannelKeyDiff.UnmovedTicks)
					{
						const int32 UnmovedFrameIndex = TickToGridFrameIndex(
							UnmovedTick, AllFrameNumbers, TickResolution, TargetFrameRate);
						if (UnmovedFrameIndex != INDEX_NONE)
						{
							UnmovedFrameIndices.Add(UnmovedFrameIndex);
						}
					}
				}
			};

			// The target pose channel goes first so its tick wins as the identity, which keeps existing
			// full-body keyframes matching their stored pose once effector channels start contributing.
			if (FMovieSceneAudioTriggerChannel* PoseChannel = Generator.GetTargetPoseChannel())
			{
				MergeChannel(*PoseChannel, EAnimGenOfflineEffector::None, true, TargetPoseChannelRole);
			}

			if (Generator.GetSupportsEndEffectorTargets())
			{
				for (const EAnimGenOfflineEffector Effector : GetEffectorValues())
				{
					if (FMovieSceneAudioTriggerChannel* EffectorChannel = Generator.GetEffectorTargetChannel(Effector))
					{
						MergeChannel(*EffectorChannel, Effector, false, GetEffectorChannelRole(Effector));
					}
				}
			}

			// A key dragged onto a tick any channel still keys unmoved merges into that key's frame, which
			// keeps its own stored pose. Dropping the remap stops the move from overwriting that pose, unless
			// the caller forces the tick because the moved key is taking the frame over, or a pose key landed
			// on a tick only effector keys hold, since a full body target outranks an effector's captured pose.
			if (OutMovedTickRemap)
			{
				for (const int32 UnmovedTick : UnmovedTicks)
				{
					const bool bPoseKeyTakesOver = PoseMovedTicks.Contains(UnmovedTick) && !PoseUnmovedTicks.Contains(UnmovedTick);
					if (!bPoseKeyTakesOver && !ForcedMoveTicks.Contains(UnmovedTick))
					{
						OutMovedTickRemap->Remove(UnmovedTick);
					}
				}
			}

			// A stacked key is still recorded at the tick it came from while held, so it reads as the same move on
			// every following pass until the stacking is resolved, instead of becoming a second unmoved key there.
			for (const FStackedTargetKeyMove& Candidate : MoveCandidates)
			{
				if (Candidate.FrameIndex == INDEX_NONE || !UnmovedFrameIndices.Contains(Candidate.FrameIndex) ||
					ForcedMoveTicks.Contains(Candidate.CurrentTick))
				{
					continue;
				}
				if (OutStackedMoves)
				{
					OutStackedMoves->Add(Candidate);
				}
				if (!bHoldStackedMovers)
				{
					continue;
				}
				if (OutNextKeysPerRole)
				{
					if (TMap<FKeyHandle, int32>* NextKeys = OutNextKeysPerRole->Find(Candidate.ChannelRole))
					{
						NextKeys->Add(Candidate.KeyHandle, Candidate.PreviousTick);
					}
				}
				if (OutMovedTickRemap)
				{
					OutMovedTickRemap->Remove(Candidate.CurrentTick);
				}
			}

			OutKeys.Sort([](const FMergedTargetKey& Left, const FMergedTargetKey& Right)
				{
					return Left.FrameIndex < Right.FrameIndex;
				});
		}

		// Grid frame index of the sequencer playhead, or INDEX_NONE outside the section grid. Used to
		// refresh only the keyframe the user is actively posing during an incremental resample.
		int32 GetPlayheadFrameIndex(ISequencer& Sequencer,
		                            const TArray<FFrameNumber>& AllFrameNumbers,
		                            FFrameRate TickResolution,
		                            FFrameRate TargetFrameRate)
		{
			if (AllFrameNumbers.Num() == 0)
			{
				return INDEX_NONE;
			}

			// Local time, since the grid is built from the section range in the focused movie scene's space.
			return GetGridFrameIndex(Sequencer.GetLocalTime().Time, AllFrameNumbers, TickResolution, TargetFrameRate);
		}

		// Resolve the section's sampling grid. Returns false when there is no movie scene or the section
		// range is degenerate. OutAllFrameNumbers is empty when the range produces no grid frames.
		// bLogErrors false is for query paths where neither condition is an error worth reporting.
		bool PrepareReconcileGrid(ISequencer& Sequencer,
		                          UAnimGenOfflineGeneratorSection& Section,
		                          FFrameRate TargetFrameRate,
		                          const TCHAR* Context,
		                          TArray<FFrameNumber>& OutAllFrameNumbers,
		                          FFrameRate& OutTickResolution,
		                          bool bLogErrors = true)
		{
			OutAllFrameNumbers.Reset();

			const UMovieSceneSequence* Sequence = Sequencer.GetFocusedMovieSceneSequence();
			const UMovieScene* MovieScene = Sequence ? Sequence->GetMovieScene() : nullptr;
			if (!MovieScene)
			{
				if (bLogErrors)
				{
					UE_LOGFMT(LogAnimGenOffline, Error, "{Context} - No focused movie scene!", Context);
				}
				return false;
			}

			const TRange<FFrameNumber> SectionRange = Section.GetRange();
			if (SectionRange.IsDegenerate() || SectionRange.IsEmpty() || !SectionRange.HasLowerBound() || !SectionRange.HasUpperBound())
			{
				if (bLogErrors)
				{
					UE_LOGFMT(LogAnimGenOffline, Error, "{Context} - Section has invalid range!", Context);
				}
				return false;
			}

			OutTickResolution = MovieScene->GetTickResolution();
			FAnimGenOfflineHelpers::GenerateFrameNumbers(SectionRange, TargetFrameRate, OutTickResolution, OutAllFrameNumbers);
			return true;
		}

		// Resolve the actor to sample from and the playhead's grid frame. Only called once keys exist, so a
		// missing actor is a genuine error rather than an empty section.
		bool ResolveReconcileActor(ISequencer& Sequencer,
		                           UAnimGenOfflineGeneratorSection& Section,
		                           const TArray<FFrameNumber>& AllFrameNumbers,
		                           FFrameRate TickResolution,
		                           FFrameRate TargetFrameRate,
		                           ETargetSampleMode Mode,
		                           const TCHAR* Context,
		                           int32& OutPlayheadFrameIndex,
		                           AActor*& OutActor)
		{
			OutPlayheadFrameIndex = INDEX_NONE;
			OutActor = FAnimGenOfflineEditorHelpers::FindActorForSection(Section, Sequencer);
			if (!OutActor)
			{
				UE_LOGFMT(LogAnimGenOffline, Error, "{Context} - Cannot find actor for section!", Context);
				return false;
			}

			OutPlayheadFrameIndex = Mode == ETargetSampleMode::Incremental
				? GetPlayheadFrameIndex(Sequencer, AllFrameNumbers, TickResolution, TargetFrameRate)
				: INDEX_NONE;
			return true;
		}

		// Resolve the grid, the section's keys for a channel, and the actor for sampling. Returns false
		// when the section range is degenerate or no actor is bound. OutKeys is empty when there are none.
		bool PrepareReconcile(ISequencer& Sequencer,
		                      UAnimGenOfflineGeneratorSection& Section,
		                      const FMovieSceneAudioTriggerChannel& Channel,
		                      FFrameRate TargetFrameRate,
		                      ETargetSampleMode Mode,
		                      const TCHAR* Context,
		                      TArray<FTargetKey>& OutKeys,
		                      int32& OutPlayheadFrameIndex,
		                      AActor*& OutActor)
		{
			OutKeys.Reset();
			OutPlayheadFrameIndex = INDEX_NONE;
			OutActor = nullptr;

			TArray<FFrameNumber> AllFrameNumbers;
			FFrameRate TickResolution;
			if (!PrepareReconcileGrid(Sequencer, Section, TargetFrameRate, Context, AllFrameNumbers, TickResolution))
			{
				return false;
			}
			if (AllFrameNumbers.Num() == 0)
			{
				return true;
			}

			BuildTargetKeys(Channel, AllFrameNumbers, TickResolution, TargetFrameRate, OutKeys);
			if (OutKeys.Num() == 0)
			{
				return true;
			}

			if (!ResolveReconcileActor(Sequencer, Section, AllFrameNumbers, TickResolution, TargetFrameRate, Mode,
				Context, OutPlayheadFrameIndex, OutActor))
			{
				OutKeys.Reset();
				return false;
			}
			return true;
		}

		// Rig hold keys follow moved targets. A source frame still flagged by another target keeps its
		// hold while every moved destination receives a copy. Destinations in ReplacedFrameIndices belong to a
		// target key that overwrote the key there, so the arriving rig keys replace the hold keys they meet.
		void MoveControlRigKeysForMovedTargetKeys(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section,
		                                          const TMap<int32, int32>& MovedTickRemap,
		                                          const TSet<int32>& OccupiedFrameIndices,
		                                          const TSet<int32>& ReplacedFrameIndices,
		                                          const TArray<FFrameNumber>& AllFrameNumbers,
		                                          FFrameRate TickResolution, FFrameRate TargetFrameRate)
		{
			if (MovedTickRemap.Num() == 0 || AllFrameNumbers.Num() == 0)
			{
				return;
			}

			// MovedTickRemap maps a key's current tick to the tick it held at the last reconcile. A key
			// dragged outside the grid keeps its rig keys, so they are still in place when it returns.
			TArray<TPair<FFrameNumber, FFrameNumber>, TInlineAllocator<4>> RigKeyTransfers;
			for (const TPair<int32, int32>& Remap : MovedTickRemap)
			{
				const int32 NewFrameIndex = TickToGridFrameIndex(Remap.Key, AllFrameNumbers, TickResolution, TargetFrameRate);
				const int32 OldFrameIndex = TickToGridFrameIndex(Remap.Value, AllFrameNumbers, TickResolution, TargetFrameRate);
				if (NewFrameIndex == INDEX_NONE || OldFrameIndex == INDEX_NONE || NewFrameIndex == OldFrameIndex)
				{
					continue;
				}
				RigKeyTransfers.AddUnique(TPair<FFrameNumber, FFrameNumber>(
					AllFrameNumbers[OldFrameIndex], AllFrameNumbers[NewFrameIndex]));
			}
			RigKeyTransfers.Sort(
				[](const TPair<FFrameNumber, FFrameNumber>& Left, const TPair<FFrameNumber, FFrameNumber>& Right)
				{
					return Left.Key != Right.Key ? Left.Key < Right.Key : Left.Value < Right.Value;
				});

			TArray<TPair<FFrameNumber, FFrameNumber>, TInlineAllocator<4>> RigKeyMoves;
			TArray<TPair<FFrameNumber, FFrameNumber>, TInlineAllocator<4>> RigKeyCopies;
			for (int32 TransferIndex = 0; TransferIndex < RigKeyTransfers.Num();)
			{
				const FFrameNumber SourceFrame = RigKeyTransfers[TransferIndex].Key;
				const int32 SourceFrameIndex = TickToGridFrameIndex(
					SourceFrame.Value, AllFrameNumbers, TickResolution, TargetFrameRate);
				const bool bKeepSource = OccupiedFrameIndices.Contains(SourceFrameIndex);
				bool bAssignedMove = false;
				do
				{
					const TPair<FFrameNumber, FFrameNumber>& Transfer = RigKeyTransfers[TransferIndex];
					if (!bKeepSource && !bAssignedMove)
					{
						RigKeyMoves.Add(Transfer);
						bAssignedMove = true;
					}
					else
					{
						RigKeyCopies.Add(Transfer);
					}
					++TransferIndex;
				}
				while (TransferIndex < RigKeyTransfers.Num() && RigKeyTransfers[TransferIndex].Key == SourceFrame);
			}

			// Transfers onto an overwritten frame replace the hold keys there, all other transfers yield to them.
			TArray<TPair<FFrameNumber, FFrameNumber>, TInlineAllocator<4>> ReplacingRigKeyMoves;
			TArray<TPair<FFrameNumber, FFrameNumber>, TInlineAllocator<4>> ReplacingRigKeyCopies;
			for (int32 MoveIndex = RigKeyMoves.Num() - 1; MoveIndex >= 0; --MoveIndex)
			{
				const int32 DestinationFrameIndex = TickToGridFrameIndex(
					RigKeyMoves[MoveIndex].Value.Value, AllFrameNumbers, TickResolution, TargetFrameRate);
				if (ReplacedFrameIndices.Contains(DestinationFrameIndex))
				{
					ReplacingRigKeyMoves.Add(RigKeyMoves[MoveIndex]);
					RigKeyMoves.RemoveAt(MoveIndex);
				}
			}
			for (int32 CopyIndex = RigKeyCopies.Num() - 1; CopyIndex >= 0; --CopyIndex)
			{
				const int32 DestinationFrameIndex = TickToGridFrameIndex(
					RigKeyCopies[CopyIndex].Value.Value, AllFrameNumbers, TickResolution, TargetFrameRate);
				if (ReplacedFrameIndices.Contains(DestinationFrameIndex))
				{
					ReplacingRigKeyCopies.Add(RigKeyCopies[CopyIndex]);
					RigKeyCopies.RemoveAt(CopyIndex);
				}
			}

			bool bTransferredAnyKey = false;
			if (!RigKeyMoves.IsEmpty() || !RigKeyCopies.IsEmpty())
			{
				bTransferredAnyKey |= FAnimGenOfflineEditorHelpers::MoveControlRigKeys(
					Sequencer, Section.GetBindingGuid(), RigKeyMoves, RigKeyCopies);
			}
			if (!ReplacingRigKeyMoves.IsEmpty() || !ReplacingRigKeyCopies.IsEmpty())
			{
				bTransferredAnyKey |= FAnimGenOfflineEditorHelpers::MoveControlRigKeys(
					Sequencer, Section.GetBindingGuid(), ReplacingRigKeyMoves, ReplacingRigKeyCopies, /*bReplaceDestinationKeys*/ true);
			}
			if (bTransferredAnyKey)
			{
				// The reconcile pass never notifies on its own, so refresh the key rows for the moved rig keys.
				Sequencer.NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
			}
		}

		// Resolves stacked target keys once the edit that stacked them is committed: on each stacked key's channel the
		// keys held unmoved on the destination frame are deleted, so the arriving key is the only one left there. Keys
		// that take the frame's pose over, a pose key or any key landing on a frame without a pose key, are reported
		// through OutForcedMoveTicks and OutReplacedFrameIndices so their pose migrates and their rig keys replace the
		// destination's. Call inside the transaction that records the section.
		void OverwriteStackedTargetKeys(UAnimGenOfflinePoseGenerator& Generator,
		                                TConstArrayView<FStackedTargetKeyMove> StackedMoves,
		                                const TArray<FFrameNumber>& AllFrameNumbers,
		                                FFrameRate TickResolution, FFrameRate TargetFrameRate,
		                                TArray<int32>& OutForcedMoveTicks,
		                                TSet<int32>& OutReplacedFrameIndices)
		{
			if (StackedMoves.IsEmpty() || AllFrameNumbers.IsEmpty())
			{
				return;
			}

			// Several keys dropped together onto one frame stay stacked with each other, only stationary keys go.
			TSet<FKeyHandle> MovingHandles;
			MovingHandles.Reserve(StackedMoves.Num());
			for (const FStackedTargetKeyMove& StackedMove : StackedMoves)
			{
				MovingHandles.Add(StackedMove.KeyHandle);
			}

			TArray<FFrameNumber> KeyTimes;
			TArray<FKeyHandle> KeyHandles;
			TArray<FKeyHandle> HandlesToDelete;
			for (const FStackedTargetKeyMove& StackedMove : StackedMoves)
			{
				if (!StackedMove.Channel)
				{
					continue;
				}

				KeyTimes.Reset();
				KeyHandles.Reset();
				HandlesToDelete.Reset();
				StackedMove.Channel->GetKeys(TRange<FFrameNumber>::All(), &KeyTimes, &KeyHandles);
				for (int32 KeyIndex = 0; KeyIndex < KeyTimes.Num(); ++KeyIndex)
				{
					if (MovingHandles.Contains(KeyHandles[KeyIndex]))
					{
						continue;
					}
					if (TickToGridFrameIndex(KeyTimes[KeyIndex].Value, AllFrameNumbers, TickResolution,
						TargetFrameRate) == StackedMove.FrameIndex)
					{
						HandlesToDelete.Add(KeyHandles[KeyIndex]);
					}
				}
				if (!HandlesToDelete.IsEmpty())
				{
					StackedMove.Channel->DeleteKeys(HandlesToDelete);
				}
			}

			// Decided after the deletions, so a pose key removed above no longer holds the frame's pose.
			FMovieSceneAudioTriggerChannel* PoseChannel = Generator.GetTargetPoseChannel();
			KeyTimes.Reset();
			if (PoseChannel)
			{
				PoseChannel->GetKeys(TRange<FFrameNumber>::All(), &KeyTimes, nullptr);
			}
			for (const FStackedTargetKeyMove& StackedMove : StackedMoves)
			{
				bool bTakesOverFrame = StackedMove.Channel == PoseChannel;
				if (!bTakesOverFrame)
				{
					bTakesOverFrame = !KeyTimes.ContainsByPredicate(
						[&AllFrameNumbers, TickResolution, TargetFrameRate, &StackedMove](FFrameNumber PoseKeyTime)
						{
							return TickToGridFrameIndex(PoseKeyTime.Value, AllFrameNumbers, TickResolution,
								TargetFrameRate) == StackedMove.FrameIndex;
						});
				}
				if (bTakesOverFrame)
				{
					OutForcedMoveTicks.AddUnique(StackedMove.CurrentTick);
					OutReplacedFrameIndices.Add(StackedMove.FrameIndex);
				}
			}
		}
	}

	namespace
	{
		// Stamping is a user setting, and only generators with target poses have poses to stamp.
		bool IsTargetPoseStampingEnabled(const UAnimGenOfflinePoseGenerator& Generator)
		{
			return Generator.GetSupportsTargetPoses()
				&& GetDefault<UAnimGenOfflineEditorSettings>()->GetEnableTargetPoseStamping();
		}

		// Neighbor scan over an already merged and gridded key set, for callers holding both in scope.
		// The merged keys are sorted by frame index, so the neighbors sit directly around the first key
		// past the subject frame. A key on the subject frame itself is not its own neighbor.
		void CollectNeighborStampTicks(TConstArrayView<FMergedTargetKey> MergedKeys,
		                               TConstArrayView<FFrameNumber> AllFrameNumbers,
		                               FFrameRate TickResolution, FFrameRate TargetFrameRate,
		                               TConstArrayView<FFrameNumber> SubjectTicks,
		                               TArray<FFrameNumber>& OutNeighborTicks)
		{
			OutNeighborTicks.Reset();
			if (MergedKeys.IsEmpty() || SubjectTicks.IsEmpty())
			{
				return;
			}

			OutNeighborTicks.Reserve(SubjectTicks.Num() * 2);
			for (const FFrameNumber SubjectTick : SubjectTicks)
			{
				const int32 SubjectFrameIndex = TickToGridFrameIndex(
					SubjectTick.Value, AllFrameNumbers, TickResolution, TargetFrameRate);
				if (SubjectFrameIndex == INDEX_NONE)
				{
					continue;
				}

				int32 NextKeyIndex = 0;
				while (NextKeyIndex < MergedKeys.Num() && MergedKeys[NextKeyIndex].FrameIndex <= SubjectFrameIndex)
				{
					++NextKeyIndex;
				}
				int32 PrevKeyIndex = NextKeyIndex - 1;
				if (PrevKeyIndex >= 0 && MergedKeys[PrevKeyIndex].FrameIndex == SubjectFrameIndex)
				{
					--PrevKeyIndex;
				}
				if (PrevKeyIndex >= 0)
				{
					OutNeighborTicks.AddUnique(MergedKeys[PrevKeyIndex].FrameNumber);
				}
				if (NextKeyIndex < MergedKeys.Num())
				{
					OutNeighborTicks.AddUnique(MergedKeys[NextKeyIndex].FrameNumber);
				}
			}
		}

		// The stamp frames are the shared pose keyframes across the target pose and effector channels, so
		// the scan runs on the same merged view the reconcile passes use. Empty while stamping is off.
		bool BuildTargetPoseStampKeys(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section,
		                              TArray<FMergedTargetKey>& OutMergedKeys, TArray<FFrameNumber>& OutAllFrameNumbers,
		                              FFrameRate& OutTickResolution, FFrameRate& OutTargetFrameRate)
		{
			OutMergedKeys.Reset();

			UAnimGenOfflinePoseGenerator* Generator = Section.GetPoseGenerator();
			if (!Generator || !IsTargetPoseStampingEnabled(*Generator))
			{
				return false;
			}

			OutTargetFrameRate = Generator->GetModelFrameRate();
			if (!PrepareReconcileGrid(Sequencer, Section, OutTargetFrameRate, TEXT("BuildTargetPoseStampKeys()"),
				OutAllFrameNumbers, OutTickResolution) || OutAllFrameNumbers.Num() == 0)
			{
				return false;
			}

			BuildMergedTargetKeys(*Generator, OutAllFrameNumbers, OutTickResolution, OutTargetFrameRate, OutMergedKeys);
			return !OutMergedKeys.IsEmpty();
		}
	}

	void CollectTargetPoseStampTicks(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section,
	                                 TArray<FFrameNumber>& OutTicks)
	{
		OutTicks.Reset();

		TArray<FMergedTargetKey> MergedKeys;
		TArray<FFrameNumber> AllFrameNumbers;
		FFrameRate TickResolution;
		FFrameRate TargetFrameRate;
		if (!BuildTargetPoseStampKeys(Sequencer, Section, MergedKeys, AllFrameNumbers, TickResolution, TargetFrameRate))
		{
			return;
		}

		OutTicks.Reserve(MergedKeys.Num());
		for (const FMergedTargetKey& MergedKey : MergedKeys)
		{
			OutTicks.Add(MergedKey.FrameNumber);
		}
	}

	void CollectNeighborTargetPoseStampTicks(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section,
	                                         TConstArrayView<FFrameNumber> SubjectTicks,
	                                         TArray<FFrameNumber>& OutNeighborTicks)
	{
		OutNeighborTicks.Reset();
		if (SubjectTicks.IsEmpty())
		{
			return;
		}

		TArray<FMergedTargetKey> MergedKeys;
		TArray<FFrameNumber> AllFrameNumbers;
		FFrameRate TickResolution;
		FFrameRate TargetFrameRate;
		if (!BuildTargetPoseStampKeys(Sequencer, Section, MergedKeys, AllFrameNumbers, TickResolution, TargetFrameRate))
		{
			return;
		}

		CollectNeighborStampTicks(MergedKeys, AllFrameNumbers, TickResolution, TargetFrameRate, SubjectTicks,
			OutNeighborTicks);
	}

	bool KeyControlRigPinsForNewTargetKeys(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section,
	                                           TConstArrayView<FFrameNumber> ChangedFrames)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(AnimGenOffline_KeyControlRigPinsForNewTargetKeys);
		UAnimGenOfflinePoseGenerator* Generator = Section.GetPoseGenerator();
		if (!Generator)
		{
			return false;
		}

		const bool bLimitToChangedFrames = !ChangedFrames.IsEmpty();
		TSet<FFrameNumber> ChangedFrameSet;
		ChangedFrameSet.Reserve(ChangedFrames.Num());
		for (const FFrameNumber ChangedFrame : ChangedFrames)
		{
			ChangedFrameSet.Add(ChangedFrame);
		}

		const TMap<uint8, TMap<FKeyHandle, int32>>& RecordedKeysPerRole = Section.GetReconciledTargetChannelKeys();
		TArray<FFrameNumber> NewKeyTicks;
		NewKeyTicks.Reserve(ChangedFrames.Num());
		auto GatherNewKeys = [bLimitToChangedFrames, &ChangedFrameSet, &RecordedKeysPerRole, &NewKeyTicks](
			FMovieSceneAudioTriggerChannel* Channel, uint8 ChannelRole)
		{
			if (!Channel)
			{
				return;
			}

			const TMap<FKeyHandle, int32>* RecordedKeys = RecordedKeysPerRole.Find(ChannelRole);
			if (!bLimitToChangedFrames && !RecordedKeys)
			{
				return;
			}

			const TArrayView<const FFrameNumber> KeyTimes = Channel->GetTimes();
			for (int32 KeyIndex = 0; KeyIndex < KeyTimes.Num(); ++KeyIndex)
			{
				const FFrameNumber KeyTick = KeyTimes[KeyIndex];
				if ((!bLimitToChangedFrames || ChangedFrameSet.Contains(KeyTick)) &&
					(!RecordedKeys || !RecordedKeys->Contains(Channel->GetHandle(KeyIndex))))
				{
					NewKeyTicks.AddUnique(KeyTick);
				}
			}
		};

		// Target Transform keys constrain only the root position and heading, so they never pin the rig.
		// A rig pin there would read back as a new rig key and author a Target Pose key at that frame.
		GatherNewKeys(Generator->GetTargetPoseChannel(), TargetPoseChannelRole);
		if (Generator->GetSupportsEndEffectorTargets())
		{
			for (const EAnimGenOfflineEffector Effector : GetEffectorValues())
			{
				GatherNewKeys(Generator->GetEffectorTargetChannel(Effector), GetEffectorChannelRole(Effector));
			}
		}
		if (NewKeyTicks.IsEmpty())
		{
			return false;
		}

		TArray<FFrameNumber> GridTicks;
		FFrameRate TickResolution;
		const FFrameRate TargetFrameRate = Generator->GetModelFrameRate();
		if (!PrepareReconcileGrid(Sequencer, Section, TargetFrameRate, TEXT("KeyControlRigPinsForNewTargetKeys()"),
			GridTicks, TickResolution))
		{
			return false;
		}

		// Stamping also pins the target poses around each new key, so the pose keyed there cannot bleed into
		// its neighbors. Frames already keyed by the rig track stay untouched.
		if (IsTargetPoseStampingEnabled(*Generator))
		{
			TArray<FMergedTargetKey> MergedKeys;
			BuildMergedTargetKeys(*Generator, GridTicks, TickResolution, TargetFrameRate, MergedKeys);

			TArray<FFrameNumber> NeighborStampTicks;
			CollectNeighborStampTicks(MergedKeys, GridTicks, TickResolution, TargetFrameRate, NewKeyTicks,
				NeighborStampTicks);
			for (const FFrameNumber NeighborTick : NeighborStampTicks)
			{
				NewKeyTicks.AddUnique(NeighborTick);
			}
		}

		TArray<FFrameNumber> GridKeyTicks;
		GridKeyTicks.Reserve(NewKeyTicks.Num());
		for (const FFrameNumber KeyTick : NewKeyTicks)
		{
			const int32 FrameIndex = GetGridFrameIndex(FFrameTime(KeyTick), GridTicks, TickResolution, TargetFrameRate);
			if (GridTicks.IsValidIndex(FrameIndex))
			{
				GridKeyTicks.AddUnique(GridTicks[FrameIndex]);
			}
		}
		return !GridKeyTicks.IsEmpty() && KeyControlRigPins(Sequencer, Section, GridKeyTicks);
	}

	bool AddTargetPoseKeysForTicks(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section,
	                               TConstArrayView<FFrameNumber> KeyTicks)
	{
		UAnimGenOfflinePoseGenerator* Generator = Section.GetPoseGenerator();
		if (KeyTicks.IsEmpty() || !Generator || !Generator->GetSupportsTargetPoses())
		{
			return false;
		}

		FMovieSceneAudioTriggerChannel* PoseChannel = Generator->GetTargetPoseChannel();
		if (!PoseChannel)
		{
			return false;
		}

		const FFrameRate TargetFrameRate = Generator->GetModelFrameRate();
		TArray<FFrameNumber> AllFrameNumbers;
		FFrameRate TickResolution;
		if (!PrepareReconcileGrid(Sequencer, Section, TargetFrameRate, TEXT("AddTargetPoseKeysForTicks()"),
			AllFrameNumbers, TickResolution) || AllFrameNumbers.Num() == 0)
		{
			return false;
		}

		// Frames any target channel already keys keep their captured pose, so keys the rig track gains
		// there change nothing, which stops the two keying directions from feeding each other.
		TArray<FMergedTargetKey> MergedKeys;
		BuildMergedTargetKeys(*Generator, AllFrameNumbers, TickResolution, TargetFrameRate, MergedKeys);
		TSet<int32> OccupiedFrameIndices;
		OccupiedFrameIndices.Reserve(MergedKeys.Num() + KeyTicks.Num());
		for (const FMergedTargetKey& MergedKey : MergedKeys)
		{
			OccupiedFrameIndices.Add(MergedKey.FrameIndex);
		}

		TArray<int32, TInlineAllocator<8>> FrameIndicesToAdd;
		for (const FFrameNumber KeyTick : KeyTicks)
		{
			const int32 FrameIndex = GetGridFrameIndex(
				FFrameTime(KeyTick), AllFrameNumbers, TickResolution, TargetFrameRate);
			if (!AllFrameNumbers.IsValidIndex(FrameIndex) || OccupiedFrameIndices.Contains(FrameIndex))
			{
				continue;
			}
			OccupiedFrameIndices.Add(FrameIndex);
			FrameIndicesToAdd.Add(FrameIndex);
		}
		if (FrameIndicesToAdd.IsEmpty())
		{
			return false;
		}

		// Join the transaction that created the rig keys, so one undo reverts them together.
		const FScopedTransaction Transaction(LOCTEXT("AddTargetPoseKeysForTicks", "Add Target Pose Key"), GUndo == nullptr);
		Section.Modify();
		for (const int32 FrameIndex : FrameIndicesToAdd)
		{
			const FFrameNumber GridTick = AllFrameNumbers[FrameIndex];
			PoseChannel->GetData().UpdateOrAddKey(GridTick, true);
			Section.MarkTargetPoseTickForRecapture(GridTick);
		}
		return true;
	}

	bool MoveTargetPoseKeysForTicks(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section,
	                                TConstArrayView<FAnimGenOfflineKeyMove> Moves,
	                                bool bOverwriteDestinationKeys,
	                                TArray<FAnimGenOfflineKeyMove>* OutBlockedMoves)
	{
		UAnimGenOfflinePoseGenerator* Generator = Section.GetPoseGenerator();
		if (Moves.IsEmpty() || !Generator || !Generator->GetSupportsTargetPoses())
		{
			return false;
		}

		const FFrameRate TargetFrameRate = Generator->GetModelFrameRate();
		TArray<FFrameNumber> AllFrameNumbers;
		FFrameRate TickResolution;
		if (!PrepareReconcileGrid(Sequencer, Section, TargetFrameRate, TEXT("MoveTargetPoseKeysForTicks()"),
			AllFrameNumbers, TickResolution) || AllFrameNumbers.Num() == 0)
		{
			return false;
		}

		// Pose and effector keys on one frame share a capture and a rig pin, so they travel together.
		TArray<FMovieSceneAudioTriggerChannel*, TInlineAllocator<8>> Channels;
		if (FMovieSceneAudioTriggerChannel* PoseChannel = Generator->GetTargetPoseChannel())
		{
			Channels.Add(PoseChannel);
		}
		if (Generator->GetSupportsEndEffectorTargets())
		{
			for (const EAnimGenOfflineEffector Effector : GetEffectorValues())
			{
				if (FMovieSceneAudioTriggerChannel* EffectorChannel = Generator->GetEffectorTargetChannel(Effector))
				{
					Channels.Add(EffectorChannel);
				}
			}
		}

		TArray<FFrameNumber> KeyTimes;
		TArray<FKeyHandle> KeyHandles;
		TArray<FKeyHandle> HandlesToMove;
		TArray<FFrameNumber> NewKeyTimes;
		TArray<FKeyHandle> HandlesToDelete;
		TUniquePtr<FScopedTransaction> Transaction;
		for (FMovieSceneAudioTriggerChannel* Channel : Channels)
		{
			KeyTimes.Reset();
			KeyHandles.Reset();
			Channel->GetKeys(TRange<FFrameNumber>::All(), &KeyTimes, &KeyHandles);
			if (KeyTimes.IsEmpty())
			{
				continue;
			}

			HandlesToMove.Reset();
			NewKeyTimes.Reset();
			HandlesToDelete.Reset();
			for (const FAnimGenOfflineKeyMove& Move : Moves)
			{
				const int32 FromFrameIndex = TickToGridFrameIndex(
					Move.FromTick.Value, AllFrameNumbers, TickResolution, TargetFrameRate);
				const int32 ToFrameIndex = TickToGridFrameIndex(
					Move.ToTick.Value, AllFrameNumbers, TickResolution, TargetFrameRate);
				if (FromFrameIndex == INDEX_NONE || ToFrameIndex == INDEX_NONE || FromFrameIndex == ToFrameIndex)
				{
					continue;
				}

				const int32 FirstHandleToMove = HandlesToMove.Num();
				for (int32 KeyIndex = 0; KeyIndex < KeyTimes.Num(); ++KeyIndex)
				{
					if (TickToGridFrameIndex(KeyTimes[KeyIndex].Value, AllFrameNumbers, TickResolution,
						TargetFrameRate) == FromFrameIndex)
					{
						HandlesToMove.Add(KeyHandles[KeyIndex]);
						NewKeyTimes.Add(Move.ToTick);
					}
				}
				if (HandlesToMove.Num() == FirstHandleToMove)
				{
					continue;
				}

				// The keys this channel holds on the destination frame either make way for the arriving keys or block
				// the move, in which case the arriving keys stay where they are and the caller hears about it.
				bool bDestinationKeyed = false;
				for (int32 KeyIndex = 0; KeyIndex < KeyTimes.Num(); ++KeyIndex)
				{
					if (TickToGridFrameIndex(KeyTimes[KeyIndex].Value, AllFrameNumbers, TickResolution,
						TargetFrameRate) == ToFrameIndex)
					{
						bDestinationKeyed = true;
						if (bOverwriteDestinationKeys)
						{
							HandlesToDelete.Add(KeyHandles[KeyIndex]);
						}
					}
				}
				if (bDestinationKeyed && !bOverwriteDestinationKeys)
				{
					HandlesToMove.SetNum(FirstHandleToMove);
					NewKeyTimes.SetNum(FirstHandleToMove);
					if (OutBlockedMoves)
					{
						OutBlockedMoves->AddUnique(Move);
					}
				}
			}
			if (HandlesToMove.IsEmpty())
			{
				continue;
			}

			if (!Transaction.IsValid())
			{
				// Join the transaction that moved the rig keys, so one undo reverts both moves together.
				Transaction = MakeUnique<FScopedTransaction>(bOverwriteDestinationKeys
					? LOCTEXT("OverwriteTargetPoseKeysForTicks", "Overwrite Target Pose Key")
					: LOCTEXT("MoveTargetPoseKeysForTicks", "Move Target Pose Key"), GUndo == nullptr);
				Section.Modify();
			}
			// A swap or a cyclic batch marks the same key for deletion at one move's destination and for
			// relocation by another. Keep the relocation, since SetKeyTimes silently skips a deleted handle.
			HandlesToDelete.RemoveAll([&HandlesToMove](const FKeyHandle& HandleToDelete)
				{
					return HandlesToMove.Contains(HandleToDelete);
				});
			if (!HandlesToDelete.IsEmpty())
			{
				Channel->DeleteKeys(HandlesToDelete);
			}
			Channel->SetKeyTimes(HandlesToMove, NewKeyTimes);
		}
		return Transaction.IsValid();
	}

	namespace
	{
		// Shared body of the AddXKeyAtPlayhead functions. Only channels merged into the shared pose keyframes (pose and
		// effectors) mark for recapture, the transform channel's keys are sampled by their own reconcile.
		bool AddTargetChannelKeyAtPlayhead(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section,
		                                   FMovieSceneAudioTriggerChannel& Channel, bool bMarkForRecapture,
		                                   const FText& TransactionText)
		{
			if (!Section.GetPoseGenerator())
			{
				return false;
			}

			FFrameNumber PlayheadGridTick;
			TOptional<FFrameNumber> ExistingChannelKeyTick;
			TOptional<FFrameNumber> MergedKeyTick;
			if (!FindTargetPoseKeyAtPlayhead(Sequencer, Section, Channel, PlayheadGridTick, ExistingChannelKeyTick, MergedKeyTick)
				|| ExistingChannelKeyTick.IsSet())
			{
				return false;
			}

			const FScopedTransaction Transaction(TransactionText, GUndo == nullptr);
			Section.Modify();
			Channel.GetData().UpdateOrAddKey(PlayheadGridTick, true);

			if (bMarkForRecapture)
			{
				// The shared capture is flagged under its merged identity, which may be another channel's off-grid key.
				Section.MarkTargetPoseTickForRecapture(MergedKeyTick.Get(PlayheadGridTick));
			}
			return true;
		}
	}

	bool AddPoseTargetChannelKeyAtPlayhead(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section,
		FName ChannelId)
	{
		UAnimGenOfflinePoseGenerator* Generator = Section.GetPoseGenerator();
		if (!Generator || ChannelId.IsNone())
		{
			return false;
		}

		TArray<FAnimGenOfflinePoseTargetChannel> TargetChannels;
		Generator->GetPoseTargetChannels(TargetChannels);
		const FAnimGenOfflinePoseTargetChannel* TargetChannel = TargetChannels.FindByPredicate(
			[ChannelId](const FAnimGenOfflinePoseTargetChannel& Candidate)
			{
				return Candidate.Id == ChannelId;
			});
		return TargetChannel && TargetChannel->Channel
			? AddTargetChannelKeyAtPlayhead(Sequencer, Section, *TargetChannel->Channel, true,
				LOCTEXT("AddPoseTargetChannelKeyAtPlayhead", "Add Pose Target Key"))
			: false;
	}

	bool AddTargetPoseKeyAtPlayhead(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section)
	{
		UAnimGenOfflinePoseGenerator* Generator = Section.GetPoseGenerator();
		FMovieSceneAudioTriggerChannel* Channel = Generator && Generator->GetSupportsTargetPoses() ? Generator->GetTargetPoseChannel() : nullptr;
		if (!Channel)
		{
			return false;
		}
		return AddTargetChannelKeyAtPlayhead(Sequencer, Section, *Channel, /*bMarkForRecapture*/ true,
			LOCTEXT("AddTargetPoseKeyAtPlayhead", "Add Target Pose Key"));
	}

	bool AddTargetTransformKeyAtPlayhead(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section)
	{
		UAnimGenOfflinePoseGenerator* Generator = Section.GetPoseGenerator();
		FMovieSceneAudioTriggerChannel* Channel = Generator ? Generator->GetTargetTransformChannel() : nullptr;
		if (!Channel)
		{
			return false;
		}
		return AddTargetChannelKeyAtPlayhead(Sequencer, Section, *Channel, /*bMarkForRecapture*/ false,
			LOCTEXT("AddTargetTransformKeyAtPlayhead", "Add Target Transform Key"));
	}

	bool AddEffectorTargetKeyAtPlayhead(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section,
	                                    EAnimGenOfflineEffector Effector)
	{
		UAnimGenOfflinePoseGenerator* Generator = Section.GetPoseGenerator();
		FMovieSceneAudioTriggerChannel* Channel = Generator && Generator->GetSupportsEndEffectorTargets()
			? Generator->GetEffectorTargetChannel(Effector)
			: nullptr;
		if (!Channel)
		{
			return false;
		}
		return AddTargetChannelKeyAtPlayhead(Sequencer, Section, *Channel, /*bMarkForRecapture*/ true,
			LOCTEXT("AddEffectorTargetKeyAtPlayhead", "Add Effector Target Key"));
	}

	bool FindTargetPoseKeyAtPlayhead(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section,
	                                 const FMovieSceneAudioTriggerChannel& Channel, FFrameNumber& OutPlayheadGridTick,
	                                 TOptional<FFrameNumber>& OutExistingChannelKeyTick,
	                                 TOptional<FFrameNumber>& OutMergedKeyTick)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(AnimGenOffline_FindTargetPoseKeyAtPlayhead);
		OutExistingChannelKeyTick.Reset();
		OutMergedKeyTick.Reset();

		UAnimGenOfflinePoseGenerator* Generator = Section.GetPoseGenerator();
		if (!Generator)
		{
			return false;
		}

		// A playhead outside a usable grid is an ordinary query answer here, so the resolve stays quiet.
		const FFrameRate TargetFrameRate = Generator->GetModelFrameRate();
		TArray<FFrameNumber> AllFrameNumbers;
		FFrameRate TickResolution;
		if (!PrepareReconcileGrid(Sequencer, Section, TargetFrameRate, TEXT("FindTargetPoseKeyAtPlayhead()"),
			AllFrameNumbers, TickResolution, /*bLogErrors*/ false) || AllFrameNumbers.Num() == 0)
		{
			return false;
		}

		const int32 PlayheadFrameIndex = GetPlayheadFrameIndex(Sequencer, AllFrameNumbers, TickResolution, TargetFrameRate);
		if (!AllFrameNumbers.IsValidIndex(PlayheadFrameIndex))
		{
			return false;
		}
		OutPlayheadGridTick = AllFrameNumbers[PlayheadFrameIndex];

		// Whether Channel itself already keyed this frame decides if a key has to be added.
		TArray<FTargetKey> ChannelKeys;
		BuildTargetKeys(Channel, AllFrameNumbers, TickResolution, TargetFrameRate, ChannelKeys);
		for (const FTargetKey& ChannelKey : ChannelKeys)
		{
			if (ChannelKey.FrameIndex == PlayheadFrameIndex)
			{
				OutExistingChannelKeyTick = FFrameNumber(ChannelKey.KeyTick);
				break;
			}
		}

		// The pose captured at this frame is shared by every channel that flagged it, so the recapture mark
		// and the drag coalescing key off the merged identity rather than this one channel's tick.
		TArray<FMergedTargetKey> MergedKeys;
		BuildMergedTargetKeys(*Generator, AllFrameNumbers, TickResolution, TargetFrameRate, MergedKeys);
		for (const FMergedTargetKey& MergedKey : MergedKeys)
		{
			if (MergedKey.FrameIndex == PlayheadFrameIndex)
			{
				OutMergedKeyTick = FFrameNumber(MergedKey.KeyTick);
				break;
			}
		}
		return true;
	}

	bool FindTargetPoseKeyForTick(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section,
	                              FFrameNumber KeyTick, FFrameNumber& OutGridTick, FFrameNumber& OutMergedKeyTick)
	{
		UAnimGenOfflinePoseGenerator* Generator = Section.GetPoseGenerator();
		if (!Generator)
		{
			return false;
		}

		TArray<FFrameNumber> AllFrameNumbers;
		FFrameRate TickResolution;
		if (!PrepareReconcileGrid(Sequencer, Section, Generator->GetModelFrameRate(),
			TEXT("FindTargetPoseKeyForTick()"), AllFrameNumbers, TickResolution))
		{
			return false;
		}

		TArray<FMergedTargetKey> MergedKeys;
		BuildMergedTargetKeys(*Generator, AllFrameNumbers, TickResolution, Generator->GetModelFrameRate(), MergedKeys);
		for (const FMergedTargetKey& MergedKey : MergedKeys)
		{
			if (MergedKey.KeyTick == KeyTick.Value || MergedKey.SourceTicks.Contains(KeyTick.Value))
			{
				OutGridTick = MergedKey.FrameNumber;
				OutMergedKeyTick = FFrameNumber(MergedKey.KeyTick);
				return true;
			}
		}
		return false;
	}

	void MarkTargetKeysAsReconciled(UAnimGenOfflineGeneratorSection& Section, TConstArrayView<FFrameNumber> KeyTicks, bool bTransformKeys)
	{
		UAnimGenOfflinePoseGenerator* Generator = Section.GetPoseGenerator();
		if (!Generator || KeyTicks.IsEmpty())
		{
			return;
		}

		// A role without a record flags no key as new, and a record made here would flag every other key of that role.
		TMap<uint8, TMap<FKeyHandle, int32>>& RecordedKeysPerRole = Section.GetReconciledTargetChannelKeys();
		const auto RecordChannelKeys = [&RecordedKeysPerRole, KeyTicks](FMovieSceneAudioTriggerChannel* Channel, uint8 ChannelRole)
			{
				TMap<FKeyHandle, int32>* RecordedKeys = Channel ? RecordedKeysPerRole.Find(ChannelRole) : nullptr;
				if (!Channel || !RecordedKeys)
				{
					return;
				}
				const TArrayView<const FFrameNumber> KeyTimes = Channel->GetTimes();
				for (int32 KeyIndex = 0; KeyIndex < KeyTimes.Num(); ++KeyIndex)
				{
					if (KeyTicks.Contains(KeyTimes[KeyIndex]))
					{
						RecordedKeys->Add(Channel->GetHandle(KeyIndex), KeyTimes[KeyIndex].Value);
					}
				}
			};

		if (bTransformKeys)
		{
			RecordChannelKeys(Generator->GetTargetTransformChannel(), TargetTransformChannelRole);
			return;
		}
		RecordChannelKeys(Generator->GetTargetPoseChannel(), TargetPoseChannelRole);
		if (Generator->GetSupportsEndEffectorTargets())
		{
			for (const EAnimGenOfflineEffector Effector : GetEffectorValues())
			{
				RecordChannelKeys(Generator->GetEffectorTargetChannel(Effector), GetEffectorChannelRole(Effector));
			}
		}
	}

	bool ReconcileTargetPoses(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section, ETargetSampleMode Mode,
	                          bool bRefreshActorTransforms)
	{
		return ReconcileTargetPoses(Sequencer, Section, Mode, bRefreshActorTransforms, false);
	}

	bool ReconcileTargetPoses(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section, ETargetSampleMode Mode,
	                          bool bRefreshActorTransforms, bool bCaptureGeneratedPose)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(AnimGenOffline_ReconcileTargetPoses);
		TUniquePtr<FScopedControlRigPoseSource> GeneratedSource;
		if (bCaptureGeneratedPose)
		{
			GeneratedSource = MakeUnique<FScopedControlRigPoseSource>(Sequencer, Section.GetBindingGuid(), EControlRigPoseSource::Generated);
		}
		UAnimGenOfflinePoseGenerator* Generator = Section.GetPoseGenerator();
		if (!Generator || !Generator->GetTargetPoseChannel())
		{
			return false;
		}
		const FFrameRate TargetFrameRate = Generator->GetModelFrameRate();

		// The capture covers every frame flagged by the target pose channel or any effector channel, since
		// all targets at a frame share one pose. Merging first keeps this to one scrub per unique frame.
		TArray<FFrameNumber> AllFrameNumbers;
		FFrameRate TickResolution;
		if (!PrepareReconcileGrid(Sequencer, Section, TargetFrameRate, TEXT("ReconcileTargetPoses()"),
			AllFrameNumbers, TickResolution))
		{
			return false;
		}

		TArray<FMergedTargetKey> CurrentKeys;
		TMap<uint8, TMap<FKeyHandle, int32>> NextReconciledKeys;
		TMap<int32, int32> MovedTickRemap;
		TArray<FStackedTargetKeyMove> StackedMoves;
		TSet<int32> ReplacedFrameIndices;
		int32 PlayheadFrameIndex = INDEX_NONE;
		AActor* Actor = nullptr;

		// A key dragged onto another key's frame stays stacked while the drag's transaction is open, since the drag
		// may just be passing over that frame. Once it is committed the dropped key overwrites the one it landed on,
		// in a transaction of its own so the overwritten key comes back with undo.
		const bool bHoldStackedMovers = GEditor != nullptr && GEditor->IsTransactionActive();
		TUniquePtr<FScopedTransaction> OverwriteTransaction;
		if (AllFrameNumbers.Num() > 0)
		{
			// Keys whose handle the last reconcile did not see were just created, possibly re-created over a
			// deleted one, and recapture their frame. Known handles at a changed tick moved and keep their
			// captured pose. The next keys are gathered here but committed only after a successful capture,
			// so a failed reconcile does not mark a recreated key as old.
			BuildMergedTargetKeys(*Generator, AllFrameNumbers, TickResolution, TargetFrameRate, CurrentKeys,
				&Section.GetReconciledTargetChannelKeys(), &NextReconciledKeys, &MovedTickRemap, &StackedMoves,
				bHoldStackedMovers);

			if (!StackedMoves.IsEmpty() && !bHoldStackedMovers && Sequencer.IsAllowedToChange())
			{
				OverwriteTransaction = MakeUnique<FScopedTransaction>(
					LOCTEXT("OverwriteTargetPoseKey", "Overwrite Target Pose Key"), GUndo == nullptr);
				Section.Modify();

				TArray<int32> ForcedMoveTicks;
				OverwriteStackedTargetKeys(*Generator, StackedMoves, AllFrameNumbers, TickResolution, TargetFrameRate,
					ForcedMoveTicks, ReplacedFrameIndices);
				Sequencer.NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);

				// The overwritten keys are gone, so the remaining keys merge again with the dropped keys' moves kept.
				MovedTickRemap.Reset();
				BuildMergedTargetKeys(*Generator, AllFrameNumbers, TickResolution, TargetFrameRate, CurrentKeys,
					&Section.GetReconciledTargetChannelKeys(), &NextReconciledKeys, &MovedTickRemap, nullptr, false,
					ForcedMoveTicks);
				StackedMoves.Reset();
			}

			if (CurrentKeys.Num() > 0 && !ResolveReconcileActor(Sequencer, Section, AllFrameNumbers, TickResolution,
				TargetFrameRate, Mode, TEXT("ReconcileTargetPoses()"), PlayheadFrameIndex, Actor))
			{
				return false;
			}
		}

		const FAnimGenOfflineTargetPoseData& ExistingData = Section.GetTargetPoseData();

		const int32 NumKeyframes = CurrentKeys.Num();
		if (NumKeyframes == 0)
		{
			// No flagged frames. Clear the pose fields, keep the transform fields, and persist.
			// Copy only the surviving field instead of the whole struct to skip the pose keyframe copy.
			if (ExistingData.BoneNames.Num() > 0 || ExistingData.PoseKeyframes.Num() > 0 ||
				ExistingData.PendingRecaptureTicks.Num() > 0)
			{
				FAnimGenOfflineTargetPoseData Data;
				Data.TransformKeyframes = ExistingData.TransformKeyframes;
				Section.SetTargetPoseData(MoveTemp(Data));
			}
			CommitRecordedChannelKeys(Section.GetReconciledTargetChannelKeys(), NextReconciledKeys);
			return true;
		}

		// ResolveReconcileActor only ran because keys exist, which the early-out above guarantees.
		if (Actor == nullptr)
		{
			return false;
		}

		USkeletalMeshComponent* MeshComp = FAnimGenOfflineEditorHelpers::FindSkeletalMeshComponent(&Section, Sequencer);
		const USkeletalMesh* SkeletalMesh = MeshComp ? MeshComp->GetSkeletalMeshAsset() : nullptr;
		if (!MeshComp || !SkeletalMesh)
		{
			UE_LOGFMT(LogAnimGenOffline, Error, "ReconcileTargetPoses() - Cannot resolve skeletal mesh for section!");
			return false;
		}

		const FReferenceSkeleton& RefSkeleton = SkeletalMesh->GetRefSkeleton();
		const int32 NumBones = RefSkeleton.GetNum();
		if (NumBones == 0)
		{
			UE_LOGFMT(LogAnimGenOffline, Error, "ReconcileTargetPoses() - Reference skeleton has no bones!");
			return false;
		}

		// Reuse stored poses only when their bone names still match the current skeleton, in order. Names
		// and not just the count, so a mesh swap onto an equally sized skeleton cannot reuse them either.
		bool bPrevValid = ExistingData.BoneNames.Num() == NumBones;
		for (int32 BoneIndex = 0; bPrevValid && BoneIndex < NumBones; ++BoneIndex)
		{
			bPrevValid = ExistingData.BoneNames[BoneIndex] == RefSkeleton.GetBoneName(BoneIndex);
		}
		TMap<int32, int32> PrevTickToIndex;
		TMap<int32, int32> PrevFrameIndexToIndex;
		if (bPrevValid)
		{
			PrevTickToIndex.Reserve(ExistingData.PoseKeyframes.Num());
			PrevFrameIndexToIndex.Reserve(ExistingData.PoseKeyframes.Num());
			for (int32 PrevIndex = 0; PrevIndex < ExistingData.PoseKeyframes.Num(); ++PrevIndex)
			{
				const FAnimGenOfflineTargetPoseKeyframe& PrevKeyframe = ExistingData.PoseKeyframes[PrevIndex];

				// Map every tick that flagged the stored frame, not just the one that owns its identity, so
				// deleting one channel's key still matches the pose through the remaining channels' ticks.
				PrevTickToIndex.Add(PrevKeyframe.KeyTick.Value, PrevIndex);
				for (const FFrameNumber& SourceKeyTick : PrevKeyframe.SourceKeyTicks)
				{
					PrevTickToIndex.Add(SourceKeyTick.Value, PrevIndex);
				}
				PrevFrameIndexToIndex.Add(PrevKeyframe.FrameIndex, PrevIndex);
			}
		}

		// Stored keyframe a merged key can reuse. A moved key matches only through the tick it held at capture
		// time. The grid frame is the fallback for a deleted identity-owning key on a still-flagged frame.
		auto FindPrevKeyframeIndex = [&PrevTickToIndex, &PrevFrameIndexToIndex, &MovedTickRemap](const FMergedTargetKey& Key) -> int32
		{
			for (const int32 SourceTick : Key.SourceTicks)
			{
				const int32* MovedFromTick = MovedTickRemap.Find(SourceTick);
				if (const int32* FoundIndex = PrevTickToIndex.Find(MovedFromTick ? *MovedFromTick : SourceTick))
				{
					return *FoundIndex;
				}
			}
			if (const int32* FoundIndex = PrevFrameIndexToIndex.Find(Key.FrameIndex))
			{
				return *FoundIndex;
			}
			return INDEX_NONE;
		};

		auto IsPendingRecapture = [&Section, &MovedTickRemap](const FMergedTargetKey& Key)
		{
			for (const int32 SourceTick : Key.SourceTicks)
			{
				if (Section.IsTargetPoseTickPendingRecapture(FFrameNumber(SourceTick)))
				{
					return true;
				}

				// A repose flagged before the key was dragged still recaptures at the key's new time.
				const int32* MovedFromTick = MovedTickRemap.Find(SourceTick);
				if (MovedFromTick && Section.IsTargetPoseTickPendingRecapture(FFrameNumber(*MovedFromTick)))
				{
					return true;
				}
			}
			return false;
		};

		// Stored keyframe each merged key reuses, resolved before the rig-key move below so the adoption
		// pass can extend the moved-tick remap first.
		TArray<int32> PrevIndexForKey;
		PrevIndexForKey.SetNumUninitialized(NumKeyframes);
		for (int32 KeyIndex = 0; KeyIndex < NumKeyframes; ++KeyIndex)
		{
			PrevIndexForKey[KeyIndex] = bPrevValid ? FindPrevKeyframeIndex(CurrentKeys[KeyIndex]) : INDEX_NONE;
		}

		// Stored keyframes a current key claimed, so the unclaimed scans below stay out of linear searches.
		TSet<int32> ClaimedPrevIndices;
		ClaimedPrevIndices.Reserve(NumKeyframes);
		for (const int32 PrevIndex : PrevIndexForKey)
		{
			if (PrevIndex != INDEX_NONE)
			{
				ClaimedPrevIndices.Add(PrevIndex);
			}
		}

		// The key-handle memory is transient, so a key dragged before the first reconcile of a session
		// reads as neither moved nor new and its authored pose would be resampled away. Pair such keys
		// with stored keyframes no current key claims, nearest frame first, and register them as moves.
		// A delete plus add inside one cold window mispairs, which is accepted because adopting preserves
		// an authored pose while resampling destroys one.
		// A moved key landing on a frame whose stored pose belonged to another key, one the drop that put it there
		// deleted, takes that frame over: its rig keys replace the pins the deleted key left behind.
		if (bPrevValid)
		{
			for (int32 KeyIndex = 0; KeyIndex < NumKeyframes; ++KeyIndex)
			{
				const FMergedTargetKey& CurrentKey = CurrentKeys[KeyIndex];
				const bool bMovedKey = CurrentKey.SourceTicks.ContainsByPredicate(
					[&MovedTickRemap](int32 SourceTick)
					{
						return MovedTickRemap.Contains(SourceTick);
					});
				const int32* FramePrevIndex = PrevFrameIndexToIndex.Find(CurrentKey.FrameIndex);
				if (bMovedKey && FramePrevIndex && *FramePrevIndex != PrevIndexForKey[KeyIndex])
				{
					ReplacedFrameIndices.Add(CurrentKey.FrameIndex);
				}
			}
		}

		// Stored poses of keys stacked on another key's frame mid-drag. No current key claims them, so they are
		// parked in the rebuilt data under their previous tick, ready to migrate once the drop resolves the stacking.
		TArray<int32, TInlineAllocator<4>> ParkedPrevIndices;
		if (bPrevValid && bHoldStackedMovers)
		{
			for (const FStackedTargetKeyMove& StackedMove : StackedMoves)
			{
				const int32* ParkedPrevIndex = PrevTickToIndex.Find(StackedMove.PreviousTick);
				if (ParkedPrevIndex && !ClaimedPrevIndices.Contains(*ParkedPrevIndex))
				{
					ParkedPrevIndices.AddUnique(*ParkedPrevIndex);
				}
			}
		}

		if (bPrevValid)
		{
			TArray<int32, TInlineAllocator<4>> OrphanedPrevIndices;
			for (int32 PrevIndex = 0; PrevIndex < ExistingData.PoseKeyframes.Num(); ++PrevIndex)
			{
				if (!ClaimedPrevIndices.Contains(PrevIndex) && !ParkedPrevIndices.Contains(PrevIndex))
				{
					OrphanedPrevIndices.Add(PrevIndex);
				}
			}

			for (int32 KeyIndex = 0; KeyIndex < NumKeyframes && OrphanedPrevIndices.Num() > 0; ++KeyIndex)
			{
				if (PrevIndexForKey[KeyIndex] != INDEX_NONE || CurrentKeys[KeyIndex].bHasNewKey ||
					IsPendingRecapture(CurrentKeys[KeyIndex]))
				{
					continue;
				}

				int32 BestOrphanSlot = 0;
				int32 BestFrameDistance = MAX_int32;
				for (int32 OrphanSlot = 0; OrphanSlot < OrphanedPrevIndices.Num(); ++OrphanSlot)
				{
					const int32 FrameDistance = FMath::Abs(
						ExistingData.PoseKeyframes[OrphanedPrevIndices[OrphanSlot]].FrameIndex - CurrentKeys[KeyIndex].FrameIndex);
					if (FrameDistance < BestFrameDistance)
					{
						BestFrameDistance = FrameDistance;
						BestOrphanSlot = OrphanSlot;
					}
				}

				const int32 AdoptedPrevIndex = OrphanedPrevIndices[BestOrphanSlot];
				OrphanedPrevIndices.RemoveAt(BestOrphanSlot);
				PrevIndexForKey[KeyIndex] = AdoptedPrevIndex;
				MovedTickRemap.Add(CurrentKeys[KeyIndex].KeyTick,
					ExistingData.PoseKeyframes[AdoptedPrevIndex].KeyTick.Value);
			}
		}

		// Captured poses stay locked until the user reposes the character at that key via PendingRecaptureTicks.
		// An authoring Control Rig also carries its hold keys along with moved targets.
		const bool bHasPoseRig = FAnimGenOfflineEditorHelpers::FindPoseControlRigTrack(Section, Sequencer) != nullptr;
		const bool bHasManagedRig = FAnimGenOfflineControlRigAuthoring::FindTrack(Sequencer, Section.GetBindingGuid()) != nullptr;
		const bool bCaptureLiveRig = !bCaptureGeneratedPose && FAnimGenOfflineControlRigAuthoring::IsCapturingLivePose(Sequencer, Section.GetBindingGuid());

		// Moved pose or effector keys carry their rig hold keys along, so the pin travels with the key.
		if (bHasPoseRig && MovedTickRemap.Num() > 0)
		{
			TSet<int32> OccupiedFrameIndices;
			OccupiedFrameIndices.Reserve(CurrentKeys.Num());
			for (const FMergedTargetKey& CurrentKey : CurrentKeys)
			{
				OccupiedFrameIndices.Add(CurrentKey.FrameIndex);
			}

			MoveControlRigKeysForMovedTargetKeys(Sequencer, Section, MovedTickRemap, OccupiedFrameIndices,
				ReplacedFrameIndices, AllFrameNumbers, TickResolution, TargetFrameRate);
		}

		// Full mode always refreshes the per-key actor transforms so generation never uses stale ones.
		const bool bRefreshTransforms = Mode == ETargetSampleMode::Full || bRefreshActorTransforms;

		// Reuse matching stored poses unless the key is new or explicitly reposed, including during regeneration.
		// Reposed keys at the playhead capture from the live component instead of scrubbing.
		const bool bForceFull = !bPrevValid;

		// A skeleton change resamples every stored key without treating them as manual additions, while
		// a fresh section without stored poses treats each of its keys as newly authored.
		const bool bStoredPosesInvalidated = !bPrevValid && ExistingData.PoseKeyframes.Num() > 0;
		TArray<FFrameNumber> SampleFrameNumbers;
		TArray<FFrameNumber> ControlRigKeyTicks;
		TArray<int32> SampledBlockForKey;
		int32 LiveCaptureKeyIndex = INDEX_NONE;
		SampleFrameNumbers.Reserve(NumKeyframes);
		SampledBlockForKey.Init(INDEX_NONE, NumKeyframes);
		for (int32 KeyIndex = 0; KeyIndex < NumKeyframes; ++KeyIndex)
		{
			const bool bPendingRecapture = IsPendingRecapture(CurrentKeys[KeyIndex]);

			// Manually added target keys pin the rig pose too, listener created keys are pending recapture
			// and already keyed live. A key without a stored keyframe is new, the handle memory is transient.
			if (Mode == ETargetSampleMode::Incremental && bHasPoseRig && !bStoredPosesInvalidated &&
				!bPendingRecapture &&
				(CurrentKeys[KeyIndex].bHasNewKey || PrevIndexForKey[KeyIndex] == INDEX_NONE))
			{
				ControlRigKeyTicks.Add(CurrentKeys[KeyIndex].FrameNumber);
			}

			const bool bResample = bForceFull
				|| PrevIndexForKey[KeyIndex] == INDEX_NONE
				|| CurrentKeys[KeyIndex].bHasNewKey
				|| bPendingRecapture;
			if (!bResample)
			{
				continue;
			}

			// A newly authored or reposed key under the playhead captures the pose the user sees. Other keys
			// still use the scrub path, which may mute generated animation to avoid feedback.
			if (CurrentKeys[KeyIndex].FrameIndex == PlayheadFrameIndex &&
				bCaptureLiveRig &&
				(CurrentKeys[KeyIndex].bHasNewKey || bPendingRecapture))
			{
				LiveCaptureKeyIndex = KeyIndex;
				continue;
			}

			SampledBlockForKey[KeyIndex] = SampleFrameNumbers.Num();
			SampleFrameNumbers.Add(CurrentKeys[KeyIndex].FrameNumber);
		}

		// Nothing to resample and the stored keyframes line up, so the rebuild below would reproduce the
		// stored data. This is the common case for MovieScene notifications that did not edit pose keys.
		// Moved keys must reach the rebuild even when the identity scan passes, so their stored ticks update.
		if (!bRefreshTransforms && SampleFrameNumbers.Num() == 0 && LiveCaptureKeyIndex == INDEX_NONE &&
			MovedTickRemap.Num() == 0 &&
			ExistingData.PendingRecaptureTicks.Num() == 0 && ExistingData.PoseKeyframes.Num() == NumKeyframes)
		{
			bool bUpToDate = true;
			for (int32 KeyIndex = 0; KeyIndex < NumKeyframes; ++KeyIndex)
			{
				const FAnimGenOfflineTargetPoseKeyframe& StoredKeyframe = ExistingData.PoseKeyframes[KeyIndex];

				// The effector mask has to take part, otherwise adding an effector key at a frame that already
				// has a captured pose resamples nothing and the new mask never reaches the stored keyframe.
				if (StoredKeyframe.KeyTick.Value != CurrentKeys[KeyIndex].KeyTick ||
					StoredKeyframe.FrameIndex != CurrentKeys[KeyIndex].FrameIndex ||
					StoredKeyframe.Effectors != CurrentKeys[KeyIndex].Effectors ||
					StoredKeyframe.bIsFullBodyTarget != CurrentKeys[KeyIndex].bIsFullBodyTarget)
				{
					bUpToDate = false;
					break;
				}
			}
			if (bUpToDate)
			{
				CommitRecordedChannelKeys(Section.GetReconciledTargetChannelKeys(), NextReconciledKeys);
				return true;
			}
		}

		// Snapshot the live pose before any scrubbing below re-evaluates the mesh. The playhead may sit
		// up to half a model frame off the grid frame, but capturing what the user sees is the intent.
		TArray<FTransform> LivePoseBoneTransforms;
		FTransform LiveActorTransform = FTransform::Identity;
		if (LiveCaptureKeyIndex != INDEX_NONE)
		{
			TRACE_CPUPROFILER_EVENT_SCOPE(AnimGenOffline_CaptureLiveTargetPose);

			// Re-evaluate at forced LOD 0 before reading. A raw read can mix bones from different frames:
			// an in-flight parallel evaluation tears it and a reduced LOD leaves non-required bones stale.
			const int32 PreviousForcedLOD = MeshComp->GetForcedLOD();
			MeshComp->SetForcedLOD(1);
			MeshComp->UpdateLODStatus();

			// Sequencer updates the mixer task, but the component may not have ticked yet this frame.
			// Evaluate that task at the forced LOD before reading the resulting pose.
			Sequencer.ForceEvaluate();

			// A spline rail has not carried the actor to the playhead either until it ticks.
			FAnimGenOfflineEditorHelpers::UpdateAttachParentRails(*Actor);
			MeshComp->TickAnimation(0.0f, false);
			MeshComp->RefreshBoneTransforms();
			MeshComp->HandleExistingParallelEvaluationTask(true, true);

			const TArray<FTransform>& ComponentSpaceTransforms = MeshComp->GetComponentSpaceTransforms();

			// Component space reaches world space through the mesh component, which is not guaranteed to
			// sit at the actor root. Explicit characters use the component frame as their pose anchor.
			const FTransform LiveComponentTransform = MeshComp->GetComponentTransform();
			LiveActorTransform = Section.HasExplicitMainMesh() ? LiveComponentTransform : Actor->GetTransform();
			const int32 NumValid = FMath::Min(NumBones, ComponentSpaceTransforms.Num());
			LivePoseBoneTransforms.SetNumUninitialized(NumBones);
			for (int32 BoneIndex = 0; BoneIndex < NumValid; ++BoneIndex)
			{
				LivePoseBoneTransforms[BoneIndex] = ComponentSpaceTransforms[BoneIndex] * LiveComponentTransform;
			}
			for (int32 BoneIndex = NumValid; BoneIndex < NumBones; ++BoneIndex)
			{
				LivePoseBoneTransforms[BoneIndex] = FTransform::Identity;
			}

			MeshComp->SetForcedLOD(PreviousForcedLOD);
			MeshComp->UpdateLODStatus();
		}

		// The actor's current world transform at every key. Fresh captures stamp it, and reused keys
		// retarget their stored pose by the delta when trajectory or timing edits moved the character.
		// Skipped for pose-only edits, where the transforms stored on the keyframes are still valid.
		TArray<FTransform> CurrentActorTransforms;
		if (bRefreshTransforms)
		{
			TArray<FFrameNumber> KeyFrameNumbers;
			KeyFrameNumbers.Reserve(NumKeyframes);
			for (const FMergedTargetKey& Key : CurrentKeys)
			{
				KeyFrameNumbers.Add(Key.FrameNumber);
			}
			FText SampleError;
			if (!FAnimGenOfflineEditorHelpers::SampleCharacterTransforms(Section, Sequencer, TargetFrameRate, KeyFrameNumbers, CurrentActorTransforms, SampleError, !bCaptureGeneratedPose))
			{
				return false;
			}
			if (CurrentActorTransforms.Num() != NumKeyframes)
			{
				UE_LOGFMT(LogAnimGenOffline, Error,
					"ReconcileTargetPoses() - Sampled {SampledCount} actor transforms but expected {ExpectedCount}.",
					CurrentActorTransforms.Num(), NumKeyframes);
				return false;
			}
		}

		// Moved keys re-anchor even in pose-only passes: the character stands elsewhere at the key's new
		// frame, so the stored pose and its drawn skeleton must follow it along the trajectory.
		TMap<int32, FTransform> MovedKeyActorTransforms;
		if (!bRefreshTransforms && MovedTickRemap.Num() > 0)
		{
			TArray<int32, TInlineAllocator<4>> MovedKeyIndices;
			TArray<FFrameNumber> MovedKeyFrameNumbers;
			MovedKeyFrameNumbers.Reserve(MovedTickRemap.Num());
			for (int32 KeyIndex = 0; KeyIndex < NumKeyframes; ++KeyIndex)
			{
				const bool bMovedKey = CurrentKeys[KeyIndex].SourceTicks.ContainsByPredicate(
					[&MovedTickRemap](int32 SourceTick)
						{
							return MovedTickRemap.Contains(SourceTick);
						});
				if (bMovedKey)
				{
					MovedKeyIndices.Add(KeyIndex);
					MovedKeyFrameNumbers.Add(CurrentKeys[KeyIndex].FrameNumber);
				}
			}

			TArray<FTransform> MovedTransforms;
			if (MovedKeyIndices.Num() > 0)
			{
				FText SampleError;
				if (!FAnimGenOfflineEditorHelpers::SampleCharacterTransforms(Section, Sequencer, TargetFrameRate, MovedKeyFrameNumbers, MovedTransforms, SampleError))
				{
					return false;
				}
			}
			if (MovedTransforms.Num() == MovedKeyIndices.Num())
			{
				MovedKeyActorTransforms.Reserve(MovedKeyIndices.Num());
				for (int32 Index = 0; Index < MovedKeyIndices.Num(); ++Index)
				{
					MovedKeyActorTransforms.Add(MovedKeyIndices[Index], MovedTransforms[Index]);
				}
			}
		}

		// Managed rigs capture the displayed source during preview and the authored pose during rig editing.
		// The same scrub also captures the actor transform for keys whose stored one is not being refreshed.
		TArray<FTransform> SampledBoneTransforms;
		TArray<FTransform> SampledActorTransforms;
		if (SampleFrameNumbers.Num() > 0)
		{
			TArray<FName> SampledBoneNames;
			TUniquePtr<FScopedControlRigPoseSource> PoseSource;
			if (FAnimGenOfflineControlRigAuthoring::FindTrack(Sequencer, Section.GetBindingGuid()))
			{
				const EControlRigPoseSource SampleSource = bCaptureLiveRig ? EControlRigPoseSource::Authored : EControlRigPoseSource::Current;
				PoseSource = MakeUnique<FScopedControlRigPoseSource>(Sequencer, Section.GetBindingGuid(), SampleSource);
			}
			const bool bMuteGeneratorTracks = !bHasPoseRig;
			FAnimGenOfflineEditorHelpers::SampleActorBoneTransforms(Actor, MeshComp, Sequencer, TargetFrameRate,
				SampleFrameNumbers, SampledBoneTransforms, SampledBoneNames, bMuteGeneratorTracks,
				bRefreshTransforms ? nullptr : &SampledActorTransforms);

			if (SampledBoneNames.Num() != NumBones || SampledBoneTransforms.Num() != SampleFrameNumbers.Num() * NumBones)
			{
				UE_LOGFMT(LogAnimGenOffline, Error,
					"ReconcileTargetPoses() - Bone sampling produced unexpected output ({TransformCount} transforms for {FrameCount} frames * {BoneCount} bones).",
					SampledBoneTransforms.Num(), SampleFrameNumbers.Num(), NumBones);
				return false;
			}
		}

		// Fold the live capture in as one more sampled block, so the keyframe build below has a single
		// sampled path. Its anchor is LiveActorTransform, which the build below reads directly.
		if (LiveCaptureKeyIndex != INDEX_NONE)
		{
			SampledBlockForKey[LiveCaptureKeyIndex] = SampleFrameNumbers.Num();
			SampledBoneTransforms.Append(LivePoseBoneTransforms);
		}

		TArray<FName> NewBoneNames;
		NewBoneNames.SetNumUninitialized(NumBones);
		for (int32 BoneIndex = 0; BoneIndex < NumBones; ++BoneIndex)
		{
			NewBoneNames[BoneIndex] = RefSkeleton.GetBoneName(BoneIndex);
		}

		// Generated actor motion changes the evaluation frame, not the authored world pose. A managed
		// rig uses the authored actor transform while its pose is being edited.
		const bool bActorDrivenByGeneratedMotion = Section.GetFrameData().ShouldTrajectoryDriveActor()
			&& (!bHasManagedRig || !bCaptureLiveRig);

		// Clearing animation parks the actor at its start. Generated anchors remain at their captured
		// world positions until motion is available again.
		const bool bGeneratedMotionCleared = !Section.GetFrameData().IsValid();

		// Build the ordered keyframes. Fresh keys store their captured world transforms, reused keys copy
		// their stored pose by matching the source channel key tick.
		TArray<FAnimGenOfflineTargetPoseKeyframe> NewKeyframes;
		NewKeyframes.SetNum(NumKeyframes);
		for (int32 KeyIndex = 0; KeyIndex < NumKeyframes; ++KeyIndex)
		{
			FAnimGenOfflineTargetPoseKeyframe& Keyframe = NewKeyframes[KeyIndex];
			Keyframe.KeyTick = FFrameNumber(CurrentKeys[KeyIndex].KeyTick);
			Keyframe.FrameIndex = CurrentKeys[KeyIndex].FrameIndex;

			// What the frame constrains always comes from the channels, never from the stored keyframe, so
			// reused poses still pick up target kinds added or removed since the capture.
			Keyframe.Effectors = CurrentKeys[KeyIndex].Effectors;
			Keyframe.bIsFullBodyTarget = CurrentKeys[KeyIndex].bIsFullBodyTarget;
			Keyframe.SourceKeyTicks.Reset(CurrentKeys[KeyIndex].SourceTicks.Num());
			for (const int32 SourceTick : CurrentKeys[KeyIndex].SourceTicks)
			{
				Keyframe.SourceKeyTicks.Add(FFrameNumber(SourceTick));
			}

			const int32 SampledBlock = SampledBlockForKey[KeyIndex];
			if (SampledBlock != INDEX_NONE)
			{
				Keyframe.BonePositions.SetNumUninitialized(NumBones);
				Keyframe.BoneRotations.SetNumUninitialized(NumBones);
				for (int32 BoneIndex = 0; BoneIndex < NumBones; ++BoneIndex)
				{
					const FTransform& BoneTransform = SampledBoneTransforms[SampledBlock * NumBones + BoneIndex];
					Keyframe.BonePositions[BoneIndex] = FVector3f(BoneTransform.GetTranslation());
					Keyframe.BoneRotations[BoneIndex] = FQuat4f(BoneTransform.GetRotation());
				}
				if (KeyIndex == LiveCaptureKeyIndex)
				{
					// The live pose was read against the actor's transform as it stands now, so the grid
					// frame's sampled transform would anchor these bone positions in the wrong place.
					Keyframe.ActorTransform = LiveActorTransform;
				}
				else
				{
					Keyframe.ActorTransform = bRefreshTransforms ? CurrentActorTransforms[KeyIndex] : SampledActorTransforms[SampledBlock];
				}
				Keyframe.bHasActorTransform = true;
				Keyframe.bAnchorFromGeneratedMotion = bActorDrivenByGeneratedMotion;
			}
			else
			{
				// Reuse path is only reachable when bPrevValid, so the stored keyframe matches NumBones.
				const FAnimGenOfflineTargetPoseKeyframe& PrevKeyframe = ExistingData.PoseKeyframes[PrevIndexForKey[KeyIndex]];
				Keyframe.BonePositions = PrevKeyframe.BonePositions;
				Keyframe.BoneRotations = PrevKeyframe.BoneRotations;

				// The authored actor source or cleared motion cannot replace this generated anchor without
				// moving its world pose. Keep the capture frame until generated motion is active again.
				if (PrevKeyframe.bAnchorFromGeneratedMotion && (bGeneratedMotionCleared || !bActorDrivenByGeneratedMotion))
				{
					Keyframe.ActorTransform = PrevKeyframe.ActorTransform;
					Keyframe.bHasActorTransform = PrevKeyframe.bHasActorTransform;
					Keyframe.bAnchorFromGeneratedMotion = true;
					continue;
				}

				if (!bRefreshTransforms)
				{
					// Pose-only edit, so the stored transform stays the pose's capture-time anchor, except
					// for a moved key, which re-anchors so its pose follows the character to the new frame.
					const FTransform* MovedActorTransform = MovedKeyActorTransforms.Find(KeyIndex);
					if (!MovedActorTransform)
					{
						Keyframe.ActorTransform = PrevKeyframe.ActorTransform;
						Keyframe.bHasActorTransform = PrevKeyframe.bHasActorTransform;
						Keyframe.bAnchorFromGeneratedMotion = PrevKeyframe.bAnchorFromGeneratedMotion;
						continue;
					}
					Keyframe.ActorTransform = *MovedActorTransform;
					Keyframe.bHasActorTransform = true;
					Keyframe.bAnchorFromGeneratedMotion = bActorDrivenByGeneratedMotion;
				}
				else
				{
					Keyframe.ActorTransform = CurrentActorTransforms[KeyIndex];
					Keyframe.bHasActorTransform = true;
					Keyframe.bAnchorFromGeneratedMotion = bActorDrivenByGeneratedMotion;

					// Generated motion is not an authored move, so the world pose stays put. Only the anchor
					// follows the character's frame, keeping the retarget round trip pivoting near the body.
					if (bActorDrivenByGeneratedMotion)
					{
						continue;
					}
				}

				// The character moved at this key since the pose was captured, so carry the pose along:
				// express it relative to the capture-time actor frame and reapply it at the current one.
				if (PrevKeyframe.bHasActorTransform && !PrevKeyframe.ActorTransform.Equals(Keyframe.ActorTransform))
				{
					const FTransform DeltaTransform = PrevKeyframe.ActorTransform.Inverse() * Keyframe.ActorTransform;
					const FQuat4f DeltaRotation = FQuat4f(DeltaTransform.GetRotation());
					for (int32 BoneIndex = 0; BoneIndex < NumBones; ++BoneIndex)
					{
						Keyframe.BonePositions[BoneIndex] = FVector3f(DeltaTransform.TransformPosition(FVector(Keyframe.BonePositions[BoneIndex])));
						Keyframe.BoneRotations[BoneIndex] = DeltaRotation * Keyframe.BoneRotations[BoneIndex];
					}
				}
			}
		}

		if (!ParkedPrevIndices.IsEmpty())
		{
			for (const int32 ParkedPrevIndex : ParkedPrevIndices)
			{
				NewKeyframes.Add(ExistingData.PoseKeyframes[ParkedPrevIndex]);
			}
			NewKeyframes.StableSort([](const FAnimGenOfflineTargetPoseKeyframe& Left, const FAnimGenOfflineTargetPoseKeyframe& Right)
				{
					return Left.FrameIndex < Right.FrameIndex;
				});
		}

		// Build the new data from scratch so the old pose keyframes are not deep copied just to be
		// replaced. Only the transform keyframes survive this pass unchanged.
		FAnimGenOfflineTargetPoseData Data;
		Data.BoneNames = MoveTemp(NewBoneNames);
		Data.PoseKeyframes = MoveTemp(NewKeyframes);
		Data.TransformKeyframes = ExistingData.TransformKeyframes;

		// Every pending tick with a live key was just resampled, the rest are stale (their key was
		// deleted). Either way nothing remains pending after a successful pass.
		Section.SetTargetPoseData(MoveTemp(Data));
		CommitRecordedChannelKeys(Section.GetReconciledTargetChannelKeys(), NextReconciledKeys);

		// Stamping additionally pins the target poses on either side of each new key, so the pose keyed
		// there cannot bleed into its neighbors. Frames already keyed by the rig track stay untouched.
		if (ControlRigKeyTicks.Num() > 0 && IsTargetPoseStampingEnabled(*Generator))
		{
			TArray<FFrameNumber> NeighborStampTicks;
			CollectNeighborStampTicks(CurrentKeys, AllFrameNumbers, TickResolution, TargetFrameRate,
				ControlRigKeyTicks, NeighborStampTicks);
			for (const FFrameNumber NeighborTick : NeighborStampTicks)
			{
				ControlRigKeyTicks.AddUnique(NeighborTick);
			}
		}

		// A manually added target key pins the full displayed pose, importing generated animation in view mode
		// and preserving the evaluated authored channels in edit mode.
		if (ControlRigKeyTicks.Num() > 0 && KeyControlRigPins(Sequencer, Section, ControlRigKeyTicks))
		{
			// The reconcile pass never notifies on its own, so refresh the key rows for the new rig keys.
			Sequencer.NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
		}
		return true;
	}

	bool ReconcileTargetTransforms(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section, ETargetSampleMode Mode,
	                               TArray<FFrameNumber>* OutNewKeyTicks)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(AnimGenOffline_ReconcileTargetTransforms);
		if (OutNewKeyTicks)
		{
			OutNewKeyTicks->Reset();
		}

		UAnimGenOfflinePoseGenerator* Generator = Section.GetPoseGenerator();
		FMovieSceneAudioTriggerChannel* Channel = Generator ? Generator->GetTargetTransformChannel() : nullptr;
		if (!Channel)
		{
			return false;
		}
		const FFrameRate TargetFrameRate = Generator->GetModelFrameRate();

		TArray<FTargetKey> CurrentKeys;
		int32 PlayheadFrameIndex = INDEX_NONE;
		AActor* Actor = nullptr;
		if (!PrepareReconcile(Sequencer, Section, *Channel, TargetFrameRate, Mode,
			TEXT("ReconcileTargetTransforms()"), CurrentKeys, PlayheadFrameIndex, Actor))
		{
			return false;
		}

		// Keys the last reconcile saw for this channel, by stable handle. An unknown handle was just created,
		// possibly re-created over a deleted one, so it resamples even though a stored keyframe matches its
		// tick. A known handle at a changed tick moved and keeps its stored transform. Committed on success.
		TMap<uint8, TMap<FKeyHandle, int32>> NextReconciledKeys;
		FChannelKeyDiff ChannelKeyDiff;
		ReadRecordedChannelKeys(Section.GetReconciledTargetChannelKeys(), TargetTransformChannelRole, *Channel,
			NextReconciledKeys, ChannelKeyDiff);

		const FAnimGenOfflineTargetPoseData& ExistingData = Section.GetTargetPoseData();
		const int32 NumKeyframes = CurrentKeys.Num();

		if (NumKeyframes == 0)
		{
			// No keys. Clear the transform fields, keep the pose fields, and persist.
			if (ExistingData.TransformKeyframes.Num() > 0)
			{
				Section.ClearTargetTransformKeyframes();
			}
			CommitRecordedChannelKeys(Section.GetReconciledTargetChannelKeys(), NextReconciledKeys);
			return true;
		}

		// PrepareReconcile only resolves the actor once it found keys, which the early-out above guarantees.
		if (Actor == nullptr)
		{
			return false;
		}

		// A transform keyframe is self-contained, so any stored keyframe is reusable. Map tick to slot.
		TMap<int32, int32> PrevTickToIndex;
		PrevTickToIndex.Reserve(ExistingData.TransformKeyframes.Num());
		for (int32 PrevIndex = 0; PrevIndex < ExistingData.TransformKeyframes.Num(); ++PrevIndex)
		{
			PrevTickToIndex.Add(ExistingData.TransformKeyframes[PrevIndex].KeyTick.Value, PrevIndex);
		}

		// Stored keyframe each key reuses, resolved before the rig-key move below so the adoption pass
		// can extend the moved-tick remap first.
		TArray<int32> PrevIndexForKey;
		PrevIndexForKey.SetNumUninitialized(NumKeyframes);
		for (int32 KeyIndex = 0; KeyIndex < NumKeyframes; ++KeyIndex)
		{
			// A moved key matches only through the tick it held when its transform was captured.
			const int32 KeyTick = CurrentKeys[KeyIndex].KeyTick;
			const int32* MovedFromTick = ChannelKeyDiff.MovedTickRemap.Find(KeyTick);
			PrevIndexForKey[KeyIndex] = PrevTickToIndex.FindRef(MovedFromTick ? *MovedFromTick : KeyTick, INDEX_NONE);
		}

		// Key-handle memory is transient, so a key dragged before the session's first reconcile reads as
		// neither moved nor new. Pair such keys with unclaimed stored keyframes, nearest first, as moves.
		{
			TSet<int32> ClaimedPrevIndices;
			ClaimedPrevIndices.Reserve(NumKeyframes);
			for (const int32 PrevIndex : PrevIndexForKey)
			{
				if (PrevIndex != INDEX_NONE)
				{
					ClaimedPrevIndices.Add(PrevIndex);
				}
			}

			TArray<int32, TInlineAllocator<4>> OrphanedPrevIndices;
			for (int32 PrevIndex = 0; PrevIndex < ExistingData.TransformKeyframes.Num(); ++PrevIndex)
			{
				if (!ClaimedPrevIndices.Contains(PrevIndex))
				{
					OrphanedPrevIndices.Add(PrevIndex);
				}
			}

			for (int32 KeyIndex = 0; KeyIndex < NumKeyframes && OrphanedPrevIndices.Num() > 0; ++KeyIndex)
			{
				if (PrevIndexForKey[KeyIndex] != INDEX_NONE ||
					ChannelKeyDiff.NewKeyTicks.Contains(CurrentKeys[KeyIndex].KeyTick))
				{
					continue;
				}

				int32 BestOrphanSlot = 0;
				int32 BestFrameDistance = MAX_int32;
				for (int32 OrphanSlot = 0; OrphanSlot < OrphanedPrevIndices.Num(); ++OrphanSlot)
				{
					const int32 FrameDistance = FMath::Abs(
						ExistingData.TransformKeyframes[OrphanedPrevIndices[OrphanSlot]].FrameIndex - CurrentKeys[KeyIndex].FrameIndex);
					if (FrameDistance < BestFrameDistance)
					{
						BestFrameDistance = FrameDistance;
						BestOrphanSlot = OrphanSlot;
					}
				}

				const int32 AdoptedPrevIndex = OrphanedPrevIndices[BestOrphanSlot];
				OrphanedPrevIndices.RemoveAt(BestOrphanSlot);
				PrevIndexForKey[KeyIndex] = AdoptedPrevIndex;
				ChannelKeyDiff.MovedTickRemap.Add(CurrentKeys[KeyIndex].KeyTick,
					ExistingData.TransformKeyframes[AdoptedPrevIndex].KeyTick.Value);
			}
		}

		TArray<FFrameNumber> SampleFrameNumbers;
		TArray<int32> SampledBlockForKey;
		SampleFrameNumbers.Reserve(NumKeyframes);
		SampledBlockForKey.Init(INDEX_NONE, NumKeyframes);
		for (int32 KeyIndex = 0; KeyIndex < NumKeyframes; ++KeyIndex)
		{
			const int32 KeyTick = CurrentKeys[KeyIndex].KeyTick;

			// A stored transform is an authored constraint: the capture at key creation is the only
			// sampling, afterwards only the viewport gizmo changes it.
			const bool bResample = PrevIndexForKey[KeyIndex] == INDEX_NONE
				|| ChannelKeyDiff.NewKeyTicks.Contains(KeyTick);
			if (bResample)
			{
				SampledBlockForKey[KeyIndex] = SampleFrameNumbers.Num();
				SampleFrameNumbers.Add(CurrentKeys[KeyIndex].FrameNumber);
			}

			// Only genuinely created keys report, so a cold-session resample does not steal the selection.
			if (OutNewKeyTicks && ChannelKeyDiff.NewKeyTicks.Contains(KeyTick))
			{
				OutNewKeyTicks->Add(FFrameNumber(KeyTick));
			}
		}

		// Nothing to resample and the stored keyframes line up, so the rebuild below would reproduce
		// the stored data. Moved keys must reach the rebuild even when the identity scan passes, so keys
		// permuted among existing ticks still migrate their stored transforms.
		if (SampleFrameNumbers.Num() == 0 && ChannelKeyDiff.MovedTickRemap.Num() == 0 &&
			ExistingData.TransformKeyframes.Num() == NumKeyframes)
		{
			bool bUpToDate = true;
			for (int32 KeyIndex = 0; KeyIndex < NumKeyframes; ++KeyIndex)
			{
				const FAnimGenOfflineTargetTransformKeyframe& StoredKeyframe = ExistingData.TransformKeyframes[KeyIndex];
				if (StoredKeyframe.KeyTick.Value != CurrentKeys[KeyIndex].KeyTick ||
					StoredKeyframe.FrameIndex != CurrentKeys[KeyIndex].FrameIndex)
				{
					bUpToDate = false;
					break;
				}
			}
			if (bUpToDate)
			{
				CommitRecordedChannelKeys(Section.GetReconciledTargetChannelKeys(), NextReconciledKeys);
				return true;
			}
		}

		// New targets describe the visible pose in the current evaluation mode, not the actor's authoring reference.
		TArray<FTransform> SampledTransforms;
		if (SampleFrameNumbers.Num() > 0)
		{
			if (!SampleVisibleTargetTransforms(Sequencer, Section, *Actor, SampleFrameNumbers, SampledTransforms)
				|| SampledTransforms.Num() != SampleFrameNumbers.Num())
			{
				UE_LOGFMT(LogAnimGenOffline, Error,
					"ReconcileTargetTransforms() - Sampled {SampledCount} transforms but expected {ExpectedCount}.",
					SampledTransforms.Num(), SampleFrameNumbers.Num());
				if (OutNewKeyTicks)
				{
					OutNewKeyTicks->Reset();
				}
				return false;
			}
		}

		TArray<FAnimGenOfflineTargetTransformKeyframe> NewKeyframes;
		NewKeyframes.SetNum(NumKeyframes);
		for (int32 KeyIndex = 0; KeyIndex < NumKeyframes; ++KeyIndex)
		{
			FAnimGenOfflineTargetTransformKeyframe& Keyframe = NewKeyframes[KeyIndex];
			Keyframe.KeyTick = FFrameNumber(CurrentKeys[KeyIndex].KeyTick);
			Keyframe.FrameIndex = CurrentKeys[KeyIndex].FrameIndex;

			const int32 SampledBlock = SampledBlockForKey[KeyIndex];
			if (SampledBlock != INDEX_NONE)
			{
				Keyframe.Transform = SampledTransforms[SampledBlock];
			}
			else
			{
				Keyframe.Transform = ExistingData.TransformKeyframes[PrevIndexForKey[KeyIndex]].Transform;
			}
		}

		Section.SetTargetTransformKeyframes(MoveTemp(NewKeyframes));
		CommitRecordedChannelKeys(Section.GetReconciledTargetChannelKeys(), NextReconciledKeys);
		return true;
	}
}

#undef LOCTEXT_NAMESPACE
