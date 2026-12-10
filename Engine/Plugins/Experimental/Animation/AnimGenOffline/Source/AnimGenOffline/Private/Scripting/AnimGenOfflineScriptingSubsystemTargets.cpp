// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineScriptingSubsystem.h"

#include "AnimGenOfflineCharacterCondition.h"
#include "AnimGenOfflineControlRigAuthoring.h"
#include "AnimGenOfflineEditorHelpers.h"
#include "AnimGenOfflineFrameData.h"
#include "AnimGenOfflineGeneratorSection.h"
#include "AnimGenOfflineGeneratorTrack.h"
#include "AnimGenOfflineHelpers.h"
#include "AnimGenOfflinePoseGenerator.h"
#include "AnimGenOfflineRetargeting.h"
#include "AnimGenOfflineTargetPoseSampling.h"
#include "Animation/AnimSequence.h"
#include "Channels/MovieSceneAudioTriggerChannel.h"
#include "Channels/MovieSceneChannelEditorData.h"
#include "Channels/MovieSceneChannelProxy.h"
#include "Components/SkeletalMeshComponent.h"
#include "Containers/BitArray.h"
#include "Containers/Map.h"
#include "Containers/Set.h"
#include "Containers/StaticArray.h"
#include "Curves/KeyHandle.h"
#include "Engine/SkeletalMesh.h"
#include "GameFramework/Actor.h"
#include "ISequencer.h"
#include "Math/Quat.h"
#include "Math/RotationMatrix.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/FrameTime.h"
#include "Misc/Guid.h"
#include "Misc/ScopeExit.h"
#include "MovieScene.h"
#include "ReferenceSkeleton.h"
#include "ScopedTransaction.h"
#include "Scripting/AnimGenOfflineScriptingSectionHelpers.h"
#include "Scripting/AnimGenOfflineScriptingUtils.h"
#include "Sequencer/MovieSceneControlRigParameterSection.h"
#include "Sequencer/MovieSceneControlRigParameterTrack.h"
#include "Templates/Function.h"
#include "TwoBoneIK.h"
#include "UObject/Class.h"

#define LOCTEXT_NAMESPACE "AnimGenOfflineScriptingSubsystem"

namespace UE::AnimGenOffline::Scripting::SectionHelpers
{
	// The effectors in the order their bones are stored in FPoseSkeleton. The four limbs come first.
	constexpr EAnimGenOfflineEffector OrderedEffectors[] =
	{
		EAnimGenOfflineEffector::LeftHand,
		EAnimGenOfflineEffector::RightHand,
		EAnimGenOfflineEffector::LeftFoot,
		EAnimGenOfflineEffector::RightFoot,
		EAnimGenOfflineEffector::Hips
	};
	constexpr int32 NumEffectors = UE_ARRAY_COUNT(OrderedEffectors);
	constexpr int32 NumLimbEffectors = 4;
	constexpr int32 FirstLegEffectorIndex = 2;
	constexpr int32 HipsEffectorIndex = 4;

	// A limb end this close to where forward kinematics puts it counts as still connected, in cm.
	constexpr double LimbConnectedTolerance = 0.01;

	// A limb may miss its end bone by this much before the end counts as out of reach, in cm.
	constexpr double LimbReachTolerance = 0.1;

	// A bone closer than this to its child in the reference pose is a helper on the joint and no limb bone, in cm.
	constexpr double MinLimbBoneLength = 0.5;

	// A Control Rig may miss a bone of the stored pose it was keyed with by this much, in cm, before a warning names the distance.
	constexpr double ControlRigPoseTolerance = 1.0;

	FString GetEffectorName(EAnimGenOfflineEffector Effector)
	{
		return StaticEnum<EAnimGenOfflineEffector>()->GetNameStringByValue(static_cast<int64>(Effector));
	}

	FString JoinFrames(TConstArrayView<int32> Frames)
	{
		if (Frames.IsEmpty())
		{
			return TEXT("none");
		}
		return FString::JoinBy(Frames, TEXT(", "), [](int32 Frame)
			{
				return FString::FromInt(Frame);
			});
	}

	// Snaps display frames onto the grid. OutFrameIndices holds each grid frame once, in the order first given.
	bool ResolveGridFrames(const UAnimGenOfflineGeneratorSection& Section, const UMovieScene& MovieScene, const FTargetGrid& Grid,
		TConstArrayView<int32> DisplayFrames, TArray<int32>& OutFrameIndices, FString& OutError)
	{
		OutFrameIndices.Reset(DisplayFrames.Num());
		for (const int32 DisplayFrame : DisplayFrames)
		{
			FFrameNumber Tick;
			if (!DisplayFrameToTick(&MovieScene, DisplayFrame, Tick, OutError))
			{
				return false;
			}
			const int32 FrameIndex = Grid.FindFrameIndex(Tick);
			if (FrameIndex == INDEX_NONE)
			{
				int32 StartFrame = 0;
				int32 EndFrame = 0;
				FAnimGenOfflineHelpers::GetSectionDisplayStartAndEndFrame(&MovieScene, Section, StartFrame, EndFrame);
				OutError = FString::Printf(TEXT("frame %d is outside the section, which covers frames %d to %d"), DisplayFrame, StartFrame, EndFrame);
				return false;
			}
			OutFrameIndices.AddUnique(FrameIndex);
		}
		return true;
	}

	bool HasKeyOnFrame(const FMovieSceneAudioTriggerChannel& Channel, const FTargetGrid& Grid, int32 FrameIndex)
	{
		for (const FFrameNumber& KeyTime : Channel.GetTimes())
		{
			if (Grid.FindFrameIndex(KeyTime) == FrameIndex)
			{
				return true;
			}
		}
		return false;
	}

	// A key a script function added, remembered so a call that fails afterwards can take it out again.
	struct FAddedKey
	{
		FMovieSceneAudioTriggerChannel* Channel = nullptr;
		FFrameNumber Tick;
	};

	// Keys the channel on every grid frame it does not key yet and appends the new keys to OutAddedKeys.
	void AddKeysOnFrames(FMovieSceneAudioTriggerChannel& Channel, const FTargetGrid& Grid, TConstArrayView<int32> FrameIndices,
		TArray<FAddedKey>& OutAddedKeys)
	{
		for (const int32 FrameIndex : FrameIndices)
		{
			if (!Grid.FrameNumbers.IsValidIndex(FrameIndex) || HasKeyOnFrame(Channel, Grid, FrameIndex))
			{
				continue;
			}
			Channel.GetData().UpdateOrAddKey(Grid.FrameNumbers[FrameIndex], true);
			OutAddedKeys.Add(FAddedKey{&Channel, Grid.FrameNumbers[FrameIndex]});
		}
	}

	void RemoveAddedKeys(TConstArrayView<FAddedKey> AddedKeys)
	{
		for (const FAddedKey& AddedKey : AddedKeys)
		{
			if (!AddedKey.Channel)
			{
				continue;
			}
			TMovieSceneChannelData<bool> ChannelData = AddedKey.Channel->GetData();
			const int32 KeyIndex = ChannelData.FindKey(AddedKey.Tick);
			if (KeyIndex != INDEX_NONE)
			{
				ChannelData.RemoveKey(KeyIndex);
			}
		}
	}

	// Deletes the keys of the channel that snap to one of the grid frames, or every key when FrameIndices is null.
	int32 RemoveKeysOnFrames(FMovieSceneAudioTriggerChannel& Channel, const FTargetGrid& Grid, const TSet<int32>* FrameIndices)
	{
		TArray<FFrameNumber> KeyTimes;
		TArray<FKeyHandle> KeyHandles;
		Channel.GetKeys(TRange<FFrameNumber>::All(), &KeyTimes, &KeyHandles);
		TArray<FKeyHandle> HandlesToDelete;
		HandlesToDelete.Reserve(KeyHandles.Num());
		for (int32 KeyIndex = 0; KeyIndex < KeyTimes.Num(); ++KeyIndex)
		{
			if (!FrameIndices || FrameIndices->Contains(Grid.FindFrameIndex(KeyTimes[KeyIndex])))
			{
				HandlesToDelete.Add(KeyHandles[KeyIndex]);
			}
		}
		if (!HandlesToDelete.IsEmpty())
		{
			Channel.DeleteKeys(HandlesToDelete);
		}
		return HandlesToDelete.Num();
	}

	bool ReconcileStoredTargets(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section, UAnimGenOfflinePoseGenerator& Generator,
		bool bPoses, bool bTransforms, bool bCaptureGeneratedPose, FString& OutError)
	{
		FScopedLogCapture LogCapture;
		if (bPoses && Generator.GetSupportsTargetPoses() && Generator.GetTargetPoseChannel()
			&& !ReconcileTargetPoses(Sequencer, Section, ETargetSampleMode::Full, true, bCaptureGeneratedPose))
		{
			OutError = FString::Printf(TEXT("the target poses could not be captured from the character. %s Check that the character is bound and spawned in Sequencer"),
				*LogCapture.GetSummary());
			return false;
		}
		if (bTransforms && Generator.GetTargetTransformChannel() && !ReconcileTargetTransforms(Sequencer, Section, ETargetSampleMode::Full))
		{
			OutError = FString::Printf(TEXT("the target transforms could not be captured from the character. %s Check that the character is bound and spawned in Sequencer"),
				*LogCapture.GetSummary());
			return false;
		}
		return true;
	}

	// What pinning the Control Rig of a character for new target keys did.
	struct FControlRigPinResult
	{
		// The character has a pose rig, so rig keys may have been written and the undo step of the call has to stay.
		bool bHasPoseRig = false;

		// The rig got keys that hold its pose on the frames of the new target keys.
		bool bPinned = false;
	};

	// New target keys pin the pose of a Control Rig of the character at their frame, as adding the key in Sequencer does.
	FControlRigPinResult PinControlRigForNewKeys(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section, TConstArrayView<FAddedKey> AddedKeys)
	{
		FControlRigPinResult Result;
		Result.bHasPoseRig = !AddedKeys.IsEmpty() && FAnimGenOfflineEditorHelpers::FindPoseControlRigTrack(Section, Sequencer) != nullptr;
		if (!Result.bHasPoseRig)
		{
			return Result;
		}
		TArray<FFrameNumber> AddedTicks;
		AddedTicks.Reserve(AddedKeys.Num());
		for (const FAddedKey& AddedKey : AddedKeys)
		{
			AddedTicks.AddUnique(AddedKey.Tick);
		}
		Result.bPinned = KeyControlRigPinsForNewTargetKeys(Sequencer, Section, AddedTicks);
		return Result;
	}

	// What the pose functions need to know about the skeleton the target poses are stored on.
	struct FPoseSkeleton
	{
		TArray<FName> BoneNames;
		TArray<int32> ParentIndices;

		// Per bone the child with the most bones below it, which is the bone it points at. INDEX_NONE for leaf bones.
		TArray<int32> MainChildIndices;

		// Where each bone sits in the reference pose, in the space of the mesh.
		TArray<FVector> ReferencePositions;

		// Bone of each effector in the order of OrderedEffectors, INDEX_NONE when the generator has none.
		TStaticArray<int32, NumEffectors> EffectorBoneIndices;

		// The two bones above each hand and foot that carry the limb: the joint (elbow or knee) and the root (shoulder or hip).
		TStaticArray<int32, NumLimbEffectors> LimbJointIndices;
		TStaticArray<int32, NumLimbEffectors> LimbRootIndices;

		int32 HipsIndex = 0;
		FQuat ReferenceHipsRotation = FQuat::Identity;
		FVector FacingAxis = FVector::YAxisVector;

		FPoseSkeleton()
		{
			for (int32& EffectorBoneIndex : EffectorBoneIndices)
			{
				EffectorBoneIndex = INDEX_NONE;
			}
			for (int32 LimbIndex = 0; LimbIndex < NumLimbEffectors; ++LimbIndex)
			{
				LimbJointIndices[LimbIndex] = INDEX_NONE;
				LimbRootIndices[LimbIndex] = INDEX_NONE;
			}
		}
	};

	// The nearest bone above BoneIndex that sits away from it in the reference pose, so helper bones on a joint are passed over.
	int32 FindLimbParent(const FPoseSkeleton& Skeleton, int32 BoneIndex)
	{
		if (!Skeleton.ReferencePositions.IsValidIndex(BoneIndex) || !Skeleton.ParentIndices.IsValidIndex(BoneIndex))
		{
			return INDEX_NONE;
		}
		const FVector& BonePosition = Skeleton.ReferencePositions[BoneIndex];
		int32 ParentIndex = Skeleton.ParentIndices[BoneIndex];
		while (Skeleton.ReferencePositions.IsValidIndex(ParentIndex)
			&& FVector::Dist(Skeleton.ReferencePositions[ParentIndex], BonePosition) < MinLimbBoneLength)
		{
			ParentIndex = Skeleton.ParentIndices[ParentIndex];
		}
		return Skeleton.ReferencePositions.IsValidIndex(ParentIndex) ? ParentIndex : INDEX_NONE;
	}

	// Checks that the character of the section can be sampled, which every capture of a target needs. Changes nothing.
	bool ValidateCaptureCharacter(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section, FString& OutError)
	{
		const USkeletalMeshComponent* MeshComponent = FAnimGenOfflineEditorHelpers::FindSkeletalMeshComponent(&Section, Sequencer);
		const USkeletalMesh* Mesh = MeshComponent ? MeshComponent->GetSkeletalMeshAsset() : nullptr;
		if (!FAnimGenOfflineEditorHelpers::FindActorForSection(Section, Sequencer) || !Mesh || Mesh->GetRefSkeleton().GetNum() == 0)
		{
			OutError = TEXT("the character of the section has no skeletal mesh bound in Sequencer, so no target can be captured from it. Check that the character is bound and spawned");
			return false;
		}
		return true;
	}

	bool BuildPoseSkeleton(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section, const UAnimGenOfflinePoseGenerator& Generator,
		FPoseSkeleton& OutSkeleton, FString& OutError)
	{
		const USkeletalMeshComponent* MeshComponent = FAnimGenOfflineEditorHelpers::FindSkeletalMeshComponent(&Section, Sequencer);
		const USkeletalMesh* Mesh = MeshComponent ? MeshComponent->GetSkeletalMeshAsset() : nullptr;
		if (!Mesh || Mesh->GetRefSkeleton().GetNum() == 0)
		{
			OutError = TEXT("the character of the section has no skeletal mesh bound in Sequencer");
			return false;
		}

		const FReferenceSkeleton& RefSkeleton = Mesh->GetRefSkeleton();
		const TArray<FTransform>& RefPose = RefSkeleton.GetRefBonePose();
		const int32 NumBones = RefSkeleton.GetNum();
		OutSkeleton.BoneNames.SetNumUninitialized(NumBones);
		OutSkeleton.ParentIndices.SetNumUninitialized(NumBones);
		OutSkeleton.MainChildIndices.Init(INDEX_NONE, NumBones);
		OutSkeleton.ReferencePositions.SetNumUninitialized(NumBones);

		// Parents come before their children, so one forward pass gives every bone its place in the reference pose.
		TArray<FTransform> ReferenceTransforms;
		ReferenceTransforms.SetNumUninitialized(NumBones);
		for (int32 BoneIndex = 0; BoneIndex < NumBones; ++BoneIndex)
		{
			const int32 ParentIndex = RefSkeleton.GetParentIndex(BoneIndex);
			OutSkeleton.BoneNames[BoneIndex] = RefSkeleton.GetBoneName(BoneIndex);
			OutSkeleton.ParentIndices[BoneIndex] = ParentIndex;
			ReferenceTransforms[BoneIndex] = ReferenceTransforms.IsValidIndex(ParentIndex) && ParentIndex < BoneIndex
				? RefPose[BoneIndex] * ReferenceTransforms[ParentIndex]
				: RefPose[BoneIndex];
			OutSkeleton.ReferencePositions[BoneIndex] = ReferenceTransforms[BoneIndex].GetTranslation();
		}

		// One backward pass counts the bones below each bone.
		TArray<int32> NumDescendants;
		NumDescendants.Init(0, NumBones);
		for (int32 BoneIndex = NumBones - 1; BoneIndex > 0; --BoneIndex)
		{
			const int32 ParentIndex = OutSkeleton.ParentIndices[BoneIndex];
			if (NumDescendants.IsValidIndex(ParentIndex))
			{
				NumDescendants[ParentIndex] += NumDescendants[BoneIndex] + 1;
			}
		}
		for (int32 BoneIndex = 1; BoneIndex < NumBones; ++BoneIndex)
		{
			const int32 ParentIndex = OutSkeleton.ParentIndices[BoneIndex];
			if (!NumDescendants.IsValidIndex(ParentIndex))
			{
				continue;
			}
			const int32 CurrentMainChild = OutSkeleton.MainChildIndices[ParentIndex];
			if (CurrentMainChild == INDEX_NONE || NumDescendants[BoneIndex] > NumDescendants[CurrentMainChild])
			{
				OutSkeleton.MainChildIndices[ParentIndex] = BoneIndex;
			}
		}

		for (int32 EffectorIndex = 0; EffectorIndex < NumEffectors; ++EffectorIndex)
		{
			const FName GenerationBoneName = Generator.GetEffectorBoneName(OrderedEffectors[EffectorIndex]);
			OutSkeleton.EffectorBoneIndices[EffectorIndex] = GenerationBoneName.IsNone()
				? INDEX_NONE
				: RefSkeleton.FindBoneIndex(ResolveCharacterBoneName(Section, Sequencer, GenerationBoneName));
		}
		for (int32 LimbIndex = 0; LimbIndex < NumLimbEffectors; ++LimbIndex)
		{
			OutSkeleton.LimbJointIndices[LimbIndex] = FindLimbParent(OutSkeleton, OutSkeleton.EffectorBoneIndices[LimbIndex]);
			OutSkeleton.LimbRootIndices[LimbIndex] = FindLimbParent(OutSkeleton, OutSkeleton.LimbJointIndices[LimbIndex]);
		}

		// The facing of a pose is the rotation of its hips against the reference pose, as the target transform capture measures it.
		const int32 HipsIndex = OutSkeleton.EffectorBoneIndices[HipsEffectorIndex];
		OutSkeleton.HipsIndex = HipsIndex != INDEX_NONE ? HipsIndex : 0;
		OutSkeleton.ReferenceHipsRotation = ReferenceTransforms[OutSkeleton.HipsIndex].GetRotation();
		OutSkeleton.FacingAxis = Generator.GetModelFacingAxis();
		return true;
	}

	bool IsKeyframeOnSkeleton(const FAnimGenOfflineTargetPoseData& Data, const FAnimGenOfflineTargetPoseKeyframe& Keyframe, const FPoseSkeleton& Skeleton)
	{
		const int32 NumBones = Skeleton.BoneNames.Num();
		return Data.BoneNames.Num() == NumBones && Keyframe.BonePositions.Num() == NumBones && Keyframe.BoneRotations.Num() == NumBones;
	}

	// The horizontal world direction a stored pose faces.
	FVector GetPoseForward(const FPoseSkeleton& Skeleton, const FAnimGenOfflineTargetPoseKeyframe& Keyframe)
	{
		if (!Keyframe.BoneRotations.IsValidIndex(Skeleton.HipsIndex))
		{
			return FVector::ForwardVector;
		}
		const FQuat FacingRotation = (FQuat(Keyframe.BoneRotations[Skeleton.HipsIndex]) * Skeleton.ReferenceHipsRotation.Inverse()).GetNormalized();
		FVector Forward = FacingRotation.RotateVector(Skeleton.FacingAxis);
		Forward.Z = 0.0;
		if (!Forward.Normalize())
		{
			// Hips that point straight up or down have no heading of their own, so the yaw of the rotation decides.
			Forward = FRotator(0.0, FacingRotation.Rotator().Yaw, 0.0).RotateVector(Skeleton.FacingAxis).GetSafeNormal2D();
		}
		return Forward.IsNearlyZero() ? FVector::ForwardVector : Forward;
	}

	// Rotation from character space (X forward, Y right, Z up) of a pose that faces Forward to world space.
	FQuat MakeCharacterRotation(const FVector& Forward)
	{
		return FRotationMatrix::MakeFromXZ(Forward, FVector::UpVector).ToQuat();
	}

	// The names a script may use for the bones of the effectors, in the order of OrderedEffectors.
	const TStaticArray<FName, NumEffectors>& GetEffectorBoneAliases()
	{
		static const TStaticArray<FName, NumEffectors> Aliases = []()
			{
				TStaticArray<FName, NumEffectors> Names;
				for (int32 EffectorIndex = 0; EffectorIndex < NumEffectors; ++EffectorIndex)
				{
					Names[EffectorIndex] = FName(*GetEffectorName(OrderedEffectors[EffectorIndex]));
				}
				return Names;
			}();
		return Aliases;
	}

	// The bone a script name refers to: a bone of the stored pose, or the bone of an effector given by effector name.
	int32 FindPoseBoneIndex(const FPoseSkeleton& Skeleton, FName BoneName)
	{
		const int32 BoneIndex = Skeleton.BoneNames.IndexOfByKey(BoneName);
		if (BoneIndex != INDEX_NONE)
		{
			return BoneIndex;
		}
		const TStaticArray<FName, NumEffectors>& Aliases = GetEffectorBoneAliases();
		for (int32 EffectorIndex = 0; EffectorIndex < NumEffectors; ++EffectorIndex)
		{
			if (BoneName == Aliases[EffectorIndex])
			{
				return Skeleton.EffectorBoneIndices[EffectorIndex];
			}
		}
		return INDEX_NONE;
	}

	bool ResolvePoseBones(const FPoseSkeleton& Skeleton, TConstArrayView<FName> BoneNames, TArray<int32>& OutBoneIndices, FString& OutError)
	{
		OutBoneIndices.Reset(BoneNames.Num());
		for (const FName& BoneName : BoneNames)
		{
			const int32 BoneIndex = FindPoseBoneIndex(Skeleton, BoneName);
			if (BoneIndex == INDEX_NONE)
			{
				OutError = FString::Printf(TEXT("the target pose has no bone named %s. Use names from bone_names of GetTargets or an effector name. Bones: %s"),
					*BoneName.ToString(), *JoinNames(Skeleton.BoneNames));
				return false;
			}
			if (OutBoneIndices.Contains(BoneIndex))
			{
				OutError = FString::Printf(TEXT("the bone %s is listed more than once"), *Skeleton.BoneNames[BoneIndex].ToString());
				return false;
			}
			OutBoneIndices.Add(BoneIndex);
		}
		return true;
	}

	enum class EPoseEditType : uint8
	{
		// The bone keeps its world transform whatever its parents do.
		Pin,

		// The bone goes to a world transform.
		Place,

		// The bone follows its parent and adds an offset.
		Offset,

		// The bone follows its parent and turns to point along a world direction.
		Aim
	};

	struct FPoseEdit
	{
		EPoseEditType Type = EPoseEditType::Pin;
		FTransform WorldTransform = FTransform::Identity;
		FQuat Rotation = FQuat::Identity;
		FVector Translation = FVector::ZeroVector;
		FVector Direction = FVector::ForwardVector;
		bool bBoneSpace = false;
	};

	// Applies the edits to a stored pose from parent to child, then reconnects limbs whose end bone was moved on its own.
	// Fails without changing the pose when a hand or foot would end up where its limb cannot reach.
	bool ApplyPoseEdits(const FPoseSkeleton& Skeleton, const TMap<int32, FPoseEdit>& Edits, const FVector& CharacterForward,
		FAnimGenOfflineTargetPoseKeyframe& InOutKeyframe, FString& OutError)
	{
		const int32 NumBones = InOutKeyframe.BonePositions.Num();
		if (NumBones == 0 || Skeleton.ParentIndices.Num() != NumBones || InOutKeyframe.BoneRotations.Num() != NumBones)
		{
			OutError = TEXT("the stored target pose does not match the skeleton of the character");
			return false;
		}

		TArray<FTransform> Original;
		Original.SetNumUninitialized(NumBones);
		for (int32 BoneIndex = 0; BoneIndex < NumBones; ++BoneIndex)
		{
			Original[BoneIndex] = FTransform(FQuat(InOutKeyframe.BoneRotations[BoneIndex]), FVector(InOutKeyframe.BonePositions[BoneIndex]));
		}

		// Forward kinematics pass. Moved marks bones whose transform changed, so untouched bones keep their exact values.
		TArray<FTransform> Posed = Original;
		TBitArray<> Moved(false, NumBones);
		TBitArray<> HoldsWorldTransform(false, NumBones);
		TBitArray<> HasOwnPosition(false, NumBones);
		for (int32 BoneIndex = 0; BoneIndex < NumBones; ++BoneIndex)
		{
			const int32 ParentIndex = Skeleton.ParentIndices[BoneIndex];
			const bool bParentMoved = Posed.IsValidIndex(ParentIndex) && Moved[ParentIndex];
			FTransform BoneTransform = bParentMoved
				? Original[BoneIndex].GetRelativeTransform(Original[ParentIndex]) * Posed[ParentIndex]
				: Original[BoneIndex];
			bool bMoved = bParentMoved;
			if (const FPoseEdit* Edit = Edits.Find(BoneIndex))
			{
				switch (Edit->Type)
				{
				case EPoseEditType::Pin:
					BoneTransform = Original[BoneIndex];
					bMoved = false;
					HoldsWorldTransform[BoneIndex] = true;
					HasOwnPosition[BoneIndex] = true;
					break;
				case EPoseEditType::Place:
					BoneTransform = Edit->WorldTransform;
					bMoved = true;
					HoldsWorldTransform[BoneIndex] = true;
					HasOwnPosition[BoneIndex] = true;
					break;
				case EPoseEditType::Offset:
				{
					const FQuat ParentRotation = Posed.IsValidIndex(ParentIndex) ? Posed[ParentIndex].GetRotation() : FQuat::Identity;
					const FVector WorldTranslation = Edit->bBoneSpace ? ParentRotation.RotateVector(Edit->Translation) : Edit->Translation;
					const FQuat NewRotation = Edit->bBoneSpace ? BoneTransform.GetRotation() * Edit->Rotation : Edit->Rotation * BoneTransform.GetRotation();
					BoneTransform.SetTranslation(BoneTransform.GetTranslation() + WorldTranslation);
					BoneTransform.SetRotation(NewRotation.GetNormalized());
					bMoved = true;
					HasOwnPosition[BoneIndex] = !WorldTranslation.IsNearlyZero();
					break;
				}
				case EPoseEditType::Aim:
				{
					const int32 ChildIndex = Skeleton.MainChildIndices[BoneIndex];
					if (Original.IsValidIndex(ChildIndex))
					{
						const FVector ChildPosition = (Original[ChildIndex].GetRelativeTransform(Original[BoneIndex]) * BoneTransform).GetTranslation();
						const FVector CurrentDirection = (ChildPosition - BoneTransform.GetTranslation()).GetSafeNormal();
						if (!CurrentDirection.IsNearlyZero())
						{
							BoneTransform.SetRotation((FQuat::FindBetweenNormals(CurrentDirection, Edit->Direction) * BoneTransform.GetRotation()).GetNormalized());
							bMoved = true;
						}
					}
					break;
				}
				default:
					break;
				}
			}
			Posed[BoneIndex] = BoneTransform;
			Moved[BoneIndex] = bMoved;
		}

		// A hand or foot that was given its own position no longer sits at the end of its limb, so the upper
		// and lower limb bones are solved again. Limb bones the caller edited are left as authored.
		const TArray<FTransform> ForwardPose = Posed;
		TBitArray<> Solved(false, NumBones);
		bool bSolvedAnyLimb = false;
		for (int32 EffectorIndex = 0; EffectorIndex < NumLimbEffectors; ++EffectorIndex)
		{
			const int32 EndIndex = Skeleton.EffectorBoneIndices[EffectorIndex];
			if (!Posed.IsValidIndex(EndIndex) || !HasOwnPosition[EndIndex])
			{
				continue;
			}
			const int32 JointIndex = Skeleton.LimbJointIndices[EffectorIndex];
			const int32 RootIndex = Skeleton.LimbRootIndices[EffectorIndex];
			if (!Posed.IsValidIndex(JointIndex) || !Posed.IsValidIndex(RootIndex))
			{
				continue;
			}
			if (Edits.Contains(JointIndex) || Edits.Contains(RootIndex))
			{
				// A limb bone the caller changed or pinned stays as authored, so the limb cannot bend to follow its end.
				// The end then has to sit where the lower limb bone still reaches it.
				const double LowerBoneLength = FVector::Dist(Original[EndIndex].GetTranslation(), Original[JointIndex].GetTranslation());
				const double MissingBoneLength = FMath::Abs(
					FVector::Dist(Posed[EndIndex].GetTranslation(), Posed[JointIndex].GetTranslation()) - LowerBoneLength);
				if (MissingBoneLength > LimbReachTolerance)
				{
					const int32 HeldBoneIndex = Edits.Contains(JointIndex) ? JointIndex : RootIndex;
					OutError = FString::Printf(
						TEXT("the bone %s would end up %.1f cm out of reach of its limb, because %s is changed or pinned in the same call and the limb cannot bend to follow. Leave %s out of the call, or move %s less"),
						*Skeleton.BoneNames[EndIndex].ToString(), MissingBoneLength, *Skeleton.BoneNames[HeldBoneIndex].ToString(),
						*Skeleton.BoneNames[HeldBoneIndex].ToString(), *Skeleton.BoneNames[EndIndex].ToString());
					return false;
				}
				continue;
			}

			FTransform RootTransform = Posed[RootIndex];
			FTransform JointTransform = Posed[JointIndex];
			FTransform EndTransform = Original[EndIndex].GetRelativeTransform(Original[JointIndex]) * JointTransform;
			const FVector TargetPosition = Posed[EndIndex].GetTranslation();
			if (EndTransform.GetTranslation().Equals(TargetPosition, LimbConnectedTolerance))
			{
				continue;
			}

			// A limb only connects to an end that lies between its folded and its stretched length from the limb root.
			const FVector RootPosition = RootTransform.GetTranslation();
			const double UpperLength = FVector::Dist(JointTransform.GetTranslation(), RootPosition);
			const double LowerLength = FVector::Dist(EndTransform.GetTranslation(), JointTransform.GetTranslation());
			const double TargetDistance = FVector::Dist(TargetPosition, RootPosition);
			const double MissingDistance = FMath::Max(TargetDistance - (UpperLength + LowerLength), FMath::Abs(UpperLength - LowerLength) - TargetDistance);
			if (MissingDistance > LimbReachTolerance)
			{
				OutError = FString::Printf(
					TEXT("the bone %s would end up %.1f cm out of reach of its limb, which runs from %s and is %.1f cm long. Move it less, or do not pin it"),
					*Skeleton.BoneNames[EndIndex].ToString(), MissingDistance, *Skeleton.BoneNames[RootIndex].ToString(), UpperLength + LowerLength);
				return false;
			}

			// The limb keeps bending the way it bends now. A straight limb bends like a knee or an elbow.
			const FVector JointOffset = JointTransform.GetTranslation() - RootPosition;
			const FVector LimbAxis = (EndTransform.GetTranslation() - RootPosition).GetSafeNormal();
			FVector BendDirection = JointOffset - LimbAxis * FVector::DotProduct(JointOffset, LimbAxis);
			if (BendDirection.SizeSquared() < 1.0)
			{
				BendDirection = EffectorIndex >= FirstLegEffectorIndex ? CharacterForward : -CharacterForward - FVector::UpVector * 0.5;
			}
			const FVector JointTarget = JointTransform.GetTranslation() + BendDirection.GetSafeNormal() * 100.0;
			AnimationCore::SolveTwoBoneIK(RootTransform, JointTransform, EndTransform, JointTarget, TargetPosition, false, 1.0, 1.0);

			Posed[RootIndex] = RootTransform;
			Posed[JointIndex] = JointTransform;
			Solved[RootIndex] = true;
			Solved[JointIndex] = true;
			HoldsWorldTransform[EndIndex] = true;
			bSolvedAnyLimb = true;
		}

		// The solved limb bones carry their other children along, such as twist bones.
		if (bSolvedAnyLimb)
		{
			TBitArray<> Changed(false, NumBones);
			for (int32 BoneIndex = 0; BoneIndex < NumBones; ++BoneIndex)
			{
				if (Solved[BoneIndex])
				{
					Changed[BoneIndex] = true;
					Moved[BoneIndex] = true;
					continue;
				}
				const int32 ParentIndex = Skeleton.ParentIndices[BoneIndex];
				if (HoldsWorldTransform[BoneIndex] || !Posed.IsValidIndex(ParentIndex) || !Changed[ParentIndex])
				{
					continue;
				}
				Posed[BoneIndex] = ForwardPose[BoneIndex].GetRelativeTransform(ForwardPose[ParentIndex]) * Posed[ParentIndex];
				Changed[BoneIndex] = true;
				Moved[BoneIndex] = true;
			}
		}

		for (int32 BoneIndex = 0; BoneIndex < NumBones; ++BoneIndex)
		{
			if (Moved[BoneIndex])
			{
				InOutKeyframe.BonePositions[BoneIndex] = FVector3f(Posed[BoneIndex].GetTranslation());
				InOutKeyframe.BoneRotations[BoneIndex] = FQuat4f(Posed[BoneIndex].GetRotation());
			}
		}
		return true;
	}

	// Everything a pose edit function needs to edit the stored pose of its frame.
	struct FPoseEditSession
	{
		FSectionContext Context;
		UAnimGenOfflinePoseGenerator* Generator = nullptr;
		FTargetGrid Grid;
		FPoseSkeleton Skeleton;
		FAnimGenOfflineTargetPoseData Data;
		TOptional<FScriptingTransaction> Transaction;
		int32 Frame = 0;
		int32 FrameIndex = INDEX_NONE;
		int32 KeyframeIndex = INDEX_NONE;

		// Bringing the stored targets up to date changed them, so the undo step of the call stays even when the edit fails.
		bool bReconcileChangedTargets = false;
	};

	void GatherPoseKeyFrames(const UMovieScene& MovieScene, const FTargetGrid& Grid, const FAnimGenOfflineTargetPoseData& Data, TArray<int32>& OutDisplayFrames)
	{
		OutDisplayFrames.Reset(Data.PoseKeyframes.Num());
		for (const FAnimGenOfflineTargetPoseKeyframe& Keyframe : Data.PoseKeyframes)
		{
			if (Grid.FrameNumbers.IsValidIndex(Keyframe.FrameIndex))
			{
				OutDisplayFrames.Add(TickToDisplayFrame(&MovieScene, Grid.FrameNumbers[Keyframe.FrameIndex]));
			}
		}
	}

	int32 FindPoseKeyframeIndex(const FAnimGenOfflineTargetPoseData& Data, int32 FrameIndex)
	{
		return Data.PoseKeyframes.IndexOfByPredicate([FrameIndex](const FAnimGenOfflineTargetPoseKeyframe& Keyframe)
			{
				return Keyframe.FrameIndex == FrameIndex;
			});
	}

	// A key added on a frame that has a stored pose joins that pose. Without this the reconcile takes the key for the first
	// key of a new pose and captures the frame again, which throws away what a script stored there.
	void KeepStoredPosesOfAddedKeys(UAnimGenOfflineGeneratorSection& Section, const FTargetGrid& Grid, TConstArrayView<FAddedKey> AddedKeys)
	{
		TArray<FFrameNumber> KeptTicks;
		KeptTicks.Reserve(AddedKeys.Num());
		for (const FAddedKey& AddedKey : AddedKeys)
		{
			if (FindPoseKeyframeIndex(Section.GetTargetPoseData(), Grid.FindFrameIndex(AddedKey.Tick)) != INDEX_NONE)
			{
				KeptTicks.AddUnique(AddedKey.Tick);
			}
		}
		if (!KeptTicks.IsEmpty())
		{
			MarkTargetKeysAsReconciled(Section, KeptTicks);
		}
	}

	// Whether two sets of stored targets hold the same keyframes with the same values.
	bool AreTargetsIdentical(const FAnimGenOfflineTargetPoseData& First, const FAnimGenOfflineTargetPoseData& Second)
	{
		if (First.BoneNames != Second.BoneNames || First.PoseKeyframes.Num() != Second.PoseKeyframes.Num()
			|| First.TransformKeyframes.Num() != Second.TransformKeyframes.Num() || First.PendingRecaptureTicks.Num() != Second.PendingRecaptureTicks.Num())
		{
			return false;
		}
		for (int32 KeyframeIndex = 0; KeyframeIndex < First.PoseKeyframes.Num(); ++KeyframeIndex)
		{
			const FAnimGenOfflineTargetPoseKeyframe& FirstKeyframe = First.PoseKeyframes[KeyframeIndex];
			const FAnimGenOfflineTargetPoseKeyframe& SecondKeyframe = Second.PoseKeyframes[KeyframeIndex];
			if (FirstKeyframe.FrameIndex != SecondKeyframe.FrameIndex || FirstKeyframe.KeyTick != SecondKeyframe.KeyTick
				|| FirstKeyframe.Effectors != SecondKeyframe.Effectors || FirstKeyframe.bIsFullBodyTarget != SecondKeyframe.bIsFullBodyTarget
				|| !FirstKeyframe.ActorTransform.Equals(SecondKeyframe.ActorTransform)
				|| FirstKeyframe.BonePositions != SecondKeyframe.BonePositions || FirstKeyframe.BoneRotations != SecondKeyframe.BoneRotations)
			{
				return false;
			}
		}
		for (int32 KeyframeIndex = 0; KeyframeIndex < First.TransformKeyframes.Num(); ++KeyframeIndex)
		{
			const FAnimGenOfflineTargetTransformKeyframe& FirstKeyframe = First.TransformKeyframes[KeyframeIndex];
			const FAnimGenOfflineTargetTransformKeyframe& SecondKeyframe = Second.TransformKeyframes[KeyframeIndex];
			if (FirstKeyframe.FrameIndex != SecondKeyframe.FrameIndex || FirstKeyframe.KeyTick != SecondKeyframe.KeyTick
				|| !FirstKeyframe.Transform.Equals(SecondKeyframe.Transform))
			{
				return false;
			}
		}
		return true;
	}

	// Opens the section for a pose edit and resolves its frame and the skeleton of its character. Changes nothing.
	bool BeginPoseEdit(UAnimGenOfflineGeneratorSection* Section, int32 Frame, FPoseEditSession& OutSession, FString& OutError)
	{
		if (!OpenSection(Section, true, OutSession.Context, OutError) || !Section || !OutSession.Context.MovieScene || !OutSession.Context.Sequencer.IsValid())
		{
			return false;
		}
		OutSession.Generator = Section->GetPoseGenerator();
		if (!OutSession.Generator)
		{
			OutError = MakeNoGeneratorError();
			return false;
		}
		if (!OutSession.Generator->GetSupportsTargetPoses())
		{
			OutError = FString::Printf(TEXT("the pose generator %s does not support target poses"), *OutSession.Generator->GetClass()->GetName());
			return false;
		}

		TArray<int32> FrameIndices;
		if (!BuildTargetGrid(*Section, *OutSession.Context.MovieScene, *OutSession.Generator, OutSession.Grid, OutError)
			|| !ResolveGridFrames(*Section, *OutSession.Context.MovieScene, OutSession.Grid, MakeArrayView(&Frame, 1), FrameIndices, OutError)
			|| !ValidateCaptureCharacter(*OutSession.Context.Sequencer, *Section, OutError)
			|| !BuildPoseSkeleton(*OutSession.Context.Sequencer, *Section, *OutSession.Generator, OutSession.Skeleton, OutError))
		{
			return false;
		}
		OutSession.Frame = Frame;
		OutSession.FrameIndex = FrameIndices.IsEmpty() ? INDEX_NONE : FrameIndices[0];
		return OutSession.FrameIndex != INDEX_NONE;
	}

	// Ends a pose edit that failed after its undo step was opened. The step only stays when it holds a change.
	void AbandonPoseEdit(FPoseEditSession& Session)
	{
		if (Session.Transaction.IsSet() && !Session.bReconcileChangedTargets)
		{
			Session.Transaction->CancelUnchanged();
		}
	}

	// Opens the undo step of a pose edit, brings the stored targets up to date inside it and finds the stored pose of the frame.
	bool LoadPoseForEdit(UAnimGenOfflineGeneratorSection& Section, const FText& TransactionText, FPoseEditSession& Session, FString& OutError)
	{
		if (!Session.Generator || !Session.Context.MovieScene || !Session.Context.Sequencer.IsValid())
		{
			return false;
		}
		Session.Transaction.Emplace(TransactionText);
		Section.Modify();
		const FAnimGenOfflineTargetPoseData TargetsBefore = Section.GetTargetPoseData();
		const bool bReconciled = ReconcileStoredTargets(*Session.Context.Sequencer, Section, *Session.Generator, true, false, false, OutError);
		Session.bReconcileChangedTargets = !AreTargetsIdentical(TargetsBefore, Section.GetTargetPoseData());
		if (!bReconciled)
		{
			OutError = MakeRolledBackError(*Session.Transaction, OutError);
			return false;
		}

		Session.Data = Section.GetTargetPoseData();
		Session.KeyframeIndex = FindPoseKeyframeIndex(Session.Data, Session.FrameIndex);
		if (!Session.Data.PoseKeyframes.IsValidIndex(Session.KeyframeIndex))
		{
			TArray<int32> KeyFrames;
			GatherPoseKeyFrames(*Session.Context.MovieScene, Session.Grid, Session.Data, KeyFrames);
			OutError = FString::Printf(
				TEXT("there is no target pose key at frame %d. Target pose keys exist at frames: %s. Add one with AddTargetPoseKeys or AddEffectorTargetKeys first"),
				Session.Frame, *JoinFrames(KeyFrames));
			AbandonPoseEdit(Session);
			return false;
		}
		if (!IsKeyframeOnSkeleton(Session.Data, Session.Data.PoseKeyframes[Session.KeyframeIndex], Session.Skeleton))
		{
			OutError = TEXT("the stored target pose does not match the skeleton of the character. Remove the key with RemoveTargetKeys and add it again");
			AbandonPoseEdit(Session);
			return false;
		}
		return true;
	}

	// One pose target channel of a generator with the names a script can use for it.
	struct FPoseTargetChannelInfo
	{
		FMovieSceneAudioTriggerChannel* Channel = nullptr;
		FName Id;
		FString DisplayName;
	};

	// The pose target channels the generator lists, in its order, with the names Sequencer shows for them.
	void GatherPoseTargetChannelInfos(const UAnimGenOfflineGeneratorSection& Section, UAnimGenOfflinePoseGenerator& Generator,
		TArray<FPoseTargetChannelInfo>& OutChannels)
	{
		OutChannels.Reset();
		TArray<FAnimGenOfflinePoseTargetChannel> TargetChannels;
		Generator.GetPoseTargetChannels(TargetChannels);
		const FMovieSceneChannelProxy& Proxy = Section.GetChannelProxy();
		const TArrayView<FMovieSceneAudioTriggerChannel*> ProxyChannels = Proxy.GetChannels<FMovieSceneAudioTriggerChannel>();
		const TArrayView<const FMovieSceneChannelMetaData> MetaData = Proxy.GetMetaData<FMovieSceneAudioTriggerChannel>();
		OutChannels.Reserve(TargetChannels.Num());
		for (const FAnimGenOfflinePoseTargetChannel& TargetChannel : TargetChannels)
		{
			if (!TargetChannel.Channel || TargetChannel.Id.IsNone())
			{
				continue;
			}
			FPoseTargetChannelInfo& ChannelInfo = OutChannels.AddDefaulted_GetRef();
			ChannelInfo.Channel = TargetChannel.Channel;
			ChannelInfo.Id = TargetChannel.Id;
			const int32 ProxyIndex = ProxyChannels.IndexOfByKey(TargetChannel.Channel);
			ChannelInfo.DisplayName = MetaData.IsValidIndex(ProxyIndex) ? MetaData[ProxyIndex].DisplayText.ToString() : TargetChannel.Id.ToString();
		}
	}

	// The kind of Control Rig that stored target poses of a character can be written to.
	enum class EControlRigKind : uint8
	{
		None,

		// The authoring rig the plugin set up for the character.
		Managed,

		// A rig of the user that was connected to the character as its authoring rig.
		Adopted,

		// A layered rig on top of the generated animation, from before characters had an authoring rig.
		Legacy
	};

	const TCHAR* LexToString(EControlRigKind RigKind)
	{
		switch (RigKind)
		{
		case EControlRigKind::Managed:
			return TEXT("managed");
		case EControlRigKind::Adopted:
			return TEXT("adopted");
		case EControlRigKind::Legacy:
			return TEXT("legacy");
		default:
			return TEXT("none");
		}
	}

	EControlRigKind GetControlRigKind(ISequencer& Sequencer, const UAnimGenOfflineGeneratorSection& Section)
	{
		if (const UMovieSceneControlRigParameterTrack* AuthoringTrack = FAnimGenOfflineControlRigAuthoring::FindTrack(Sequencer, Section.GetBindingGuid()))
		{
			return FAnimGenOfflineControlRigAuthoring::OwnsTrack(AuthoringTrack) ? EControlRigKind::Managed : EControlRigKind::Adopted;
		}
		return FAnimGenOfflineEditorHelpers::FindPoseControlRigTrack(Section, Sequencer) ? EControlRigKind::Legacy : EControlRigKind::None;
	}

	// Finds which of the grid frames hold a key of the authoring Control Rig of the character on their tick.
	void GatherControlRigKeyedFrames(ISequencer& Sequencer, const UAnimGenOfflineGeneratorSection& Section, const FTargetGrid& Grid,
		TConstArrayView<int32> FrameIndices, TSet<int32>& OutKeyedFrameIndices)
	{
		OutKeyedFrameIndices.Reset();
		const UMovieSceneControlRigParameterTrack* RigTrack = FAnimGenOfflineControlRigAuthoring::FindTrack(Sequencer, Section.GetBindingGuid());
		if (!RigTrack)
		{
			return;
		}
		TArray<FRigControlElement*> ControlsScratch;
		TArray<FKeyHandle> KeyHandles;
		for (UMovieSceneSection* TrackSection : RigTrack->GetAllSections())
		{
			UMovieSceneControlRigParameterSection* RigSection = Cast<UMovieSceneControlRigParameterSection>(TrackSection);
			if (!RigSection)
			{
				continue;
			}
			FAnimGenOfflineEditorHelpers::VisitAnimatableControlChannels(*RigSection, ControlsScratch,
				[&Grid, FrameIndices, &KeyHandles, &OutKeyedFrameIndices](FMovieSceneChannel& Channel)
				{
					for (const int32 FrameIndex : FrameIndices)
					{
						if (!Grid.FrameNumbers.IsValidIndex(FrameIndex) || OutKeyedFrameIndices.Contains(FrameIndex))
						{
							continue;
						}
						const FFrameNumber Tick = Grid.FrameNumbers[FrameIndex];
						KeyHandles.Reset();
						Channel.GetKeys(TRange<FFrameNumber>(Tick, Tick + 1), nullptr, &KeyHandles);
						if (!KeyHandles.IsEmpty())
						{
							OutKeyedFrameIndices.Add(FrameIndex);
						}
					}
				});
		}
	}

	// Removes the keys the authoring Control Rig still holds on grid frames whose target keys left.
	// On an adopted rig only the sections the plugin keys are touched, so the keys of the user stay.
	void RemoveControlRigKeysOnFrames(ISequencer& Sequencer, const UAnimGenOfflineGeneratorSection& Section, const FTargetGrid& Grid,
		TConstArrayView<int32> FrameIndices)
	{
		UMovieSceneControlRigParameterTrack* RigTrack = FAnimGenOfflineControlRigAuthoring::FindTrack(Sequencer, Section.GetBindingGuid());
		if (!RigTrack || FrameIndices.IsEmpty())
		{
			return;
		}
		const bool bOwnsTrack = FAnimGenOfflineControlRigAuthoring::OwnsTrack(RigTrack);

		// The evaluation change keeps the rig listener from reading the removed keys as an edit of the user.
		const FScopedControlRigPoseSource EvaluationChange(Sequencer, Section.GetBindingGuid(), EControlRigPoseSource::Current);
		TArray<FRigControlElement*> ControlsScratch;
		TArray<FKeyHandle> KeyHandles;
		bool bRemovedAnyKey = false;
		for (UMovieSceneSection* TrackSection : RigTrack->GetAllSections())
		{
			UMovieSceneControlRigParameterSection* RigSection = Cast<UMovieSceneControlRigParameterSection>(TrackSection);
			if (!RigSection || RigSection->IsLocked()
				|| (!bOwnsTrack && !Cast<UAnimGenOfflineCharacterCondition>(RigSection->ConditionContainer.Condition)))
			{
				continue;
			}
			UMovieSceneControlRigParameterSection& KeyedSection = *RigSection;
			bool bModifiedSection = false;
			FAnimGenOfflineEditorHelpers::VisitAnimatableControlChannels(KeyedSection, ControlsScratch,
				[&Grid, FrameIndices, &KeyedSection, &KeyHandles, &bModifiedSection](FMovieSceneChannel& Channel)
				{
					for (const int32 FrameIndex : FrameIndices)
					{
						if (!Grid.FrameNumbers.IsValidIndex(FrameIndex))
						{
							continue;
						}
						const FFrameNumber Tick = Grid.FrameNumbers[FrameIndex];
						KeyHandles.Reset();
						Channel.GetKeys(TRange<FFrameNumber>(Tick, Tick + 1), nullptr, &KeyHandles);
						if (KeyHandles.IsEmpty())
						{
							continue;
						}
						if (!bModifiedSection)
						{
							KeyedSection.SetFlags(RF_Transactional);
							KeyedSection.Modify();
							bModifiedSection = true;
						}
						Channel.DeleteKeys(KeyHandles);
					}
				});
			bRemovedAnyKey |= bModifiedSection;
		}
		if (bRemovedAnyKey)
		{
			Sequencer.NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
		}
	}

	// What a call did to the Control Rig of a character whose stored target poses it added, edited or moved.
	struct FControlRigWriteResult
	{
		EControlRigKind RigKind = EControlRigKind::None;

		// The rig keys of the frames reproduce the stored poses: the call wrote them, or it captured the poses from the rig.
		bool bKeyed = false;

		// New target keys of the call pinned the rig on their frames.
		bool bPinned = false;

		// A layered rig was keyed on some frames although bKeyed is false, so the call changed the rig.
		bool bKeyedSomeLayeredFrames = false;
		FString Warning;

		// Largest distance in cm between a stored bone and the bone the rig produces, per written frame and over all of them.
		TArray<double> MaxPositionErrors;
		TOptional<double> MaxPositionError;
	};

	// Writes the stored target poses of the grid frames to the Control Rig keys there and measures how well the rig reproduces
	// them. Joins the transaction of the caller, keeps the stored poses. A layered rig is only snapped when asked for.
	FControlRigWriteResult WriteStoredPosesToControlRig(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section, const FTargetGrid& Grid,
		TConstArrayView<int32> FrameIndices, bool bIncludeLayeredRig)
	{
		FControlRigWriteResult Result;
		Result.RigKind = GetControlRigKind(Sequencer, Section);
		if (Result.RigKind == EControlRigKind::None || FrameIndices.IsEmpty())
		{
			return Result;
		}
		if (Result.RigKind == EControlRigKind::Legacy && !bIncludeLayeredRig)
		{
			Result.Warning = TEXT("the character has a layered Control Rig, which this function does not write. Call ApplyTargetPoseToControlRig with the frame to snap that rig onto the stored pose");
			return Result;
		}

		if (Result.RigKind != EControlRigKind::Legacy)
		{
			TArray<FFrameNumber> GridTicks;
			GridTicks.Reserve(FrameIndices.Num());
			for (const int32 FrameIndex : FrameIndices)
			{
				if (Grid.FrameNumbers.IsValidIndex(FrameIndex))
				{
					GridTicks.Add(Grid.FrameNumbers[FrameIndex]);
				}
			}
			FText WriteError;
			FScopedLogCapture LogCapture;
			Result.bKeyed = FAnimGenOfflineControlRigAuthoring::KeyStoredTargetPoses(Sequencer, Section, GridTicks, WriteError, &Result.MaxPositionErrors);
			if (!Result.bKeyed)
			{
				Result.MaxPositionErrors.Reset();
				Result.Warning = FString::Printf(
					TEXT("the stored pose is kept, but it could not be written to the Control Rig, which still shows its own keys. %s %s"),
					*WriteError.ToString(), *LogCapture.GetSummary()).TrimEnd();
				return Result;
			}
			if (Result.MaxPositionErrors.IsEmpty() || Result.MaxPositionErrors.Num() != GridTicks.Num())
			{
				Result.MaxPositionErrors.Reset();
				return Result;
			}

			// A rig whose controls cannot hold the pose keys the closest pose it can. The stored pose stays what counts.
			int32 WorstTickIndex = 0;
			for (int32 TickIndex = 1; TickIndex < Result.MaxPositionErrors.Num(); ++TickIndex)
			{
				if (Result.MaxPositionErrors[TickIndex] > Result.MaxPositionErrors[WorstTickIndex])
				{
					WorstTickIndex = TickIndex;
				}
			}
			const double MaxPositionError = Result.MaxPositionErrors[WorstTickIndex];
			Result.MaxPositionError = MaxPositionError;
			if (MaxPositionError > ControlRigPoseTolerance)
			{
				const UMovieScene* MovieScene = Section.GetTypedOuter<UMovieScene>();
				const int32 WorstFrame = MovieScene ? TickToDisplayFrame(MovieScene, GridTicks[WorstTickIndex]) : GridTicks[WorstTickIndex].Value;
				Result.Warning = FString::Printf(
					TEXT("the Control Rig cannot hold the stored pose exactly: at frame %d a bone is %.1f cm off, more than the %.1f cm that pass without a warning. The stored pose is kept and is what generation uses. A rig edit or a capture with bRecapture on that frame stores what the rig shows instead"),
					WorstFrame, MaxPositionError, ControlRigPoseTolerance);
			}
			return Result;
		}

		// The edit mode makes the same snap when a target pose is picked in the viewport. The evaluation change keeps the rig
		// listener from reading the snap as a repose, and puts the playhead back when it ends.
		const FScopedControlRigPoseSource PoseSource(Sequencer, Section.GetBindingGuid(), EControlRigPoseSource::Current);
		int32 NumSnappedFrames = 0;
		for (const int32 FrameIndex : FrameIndices)
		{
			const int32 KeyframeIndex = FindPoseKeyframeIndex(Section.GetTargetPoseData(), FrameIndex);
			if (!Grid.FrameNumbers.IsValidIndex(FrameIndex) || !Section.GetTargetPoseData().PoseKeyframes.IsValidIndex(KeyframeIndex))
			{
				continue;
			}
			const FFrameNumber GridTick = Grid.FrameNumbers[FrameIndex];
			Sequencer.SetLocalTimeDirectly(GridTick);
			Sequencer.ForceEvaluate();
			if (FAnimGenOfflineEditorHelpers::SnapLayeredControlRigToStoredPose(Sequencer, Section,
				Section.GetTargetPoseData().PoseKeyframes[KeyframeIndex], GridTick))
			{
				++NumSnappedFrames;
			}
		}
		Sequencer.NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
		Sequencer.ForceEvaluate();
		Result.bKeyed = NumSnappedFrames == FrameIndices.Num();
		Result.bKeyedSomeLayeredFrames = !Result.bKeyed && NumSnappedFrames > 0;
		if (!Result.bKeyed)
		{
			Result.Warning = TEXT("the stored pose could not be snapped onto the layered Control Rig at every frame. The snap needs a layered FK rig and a stored pose that fits the skeleton of the character");
		}
		return Result;
	}

	// The fields a function that stores target poses reports about the Control Rig. max_position_error is null when nothing was written.
	void SetControlRigWriteFields(FJsonObject& Json, const FControlRigWriteResult& RigWrite)
	{
		Json.SetStringField(TEXT("rig"), LexToString(RigWrite.RigKind));
		Json.SetBoolField(TEXT("control_rig_keyed"), RigWrite.bKeyed);
		Json.SetStringField(TEXT("control_rig_warning"), RigWrite.Warning);
		if (RigWrite.MaxPositionError.IsSet())
		{
			Json.SetNumberField(TEXT("max_position_error"), RigWrite.MaxPositionError.GetValue());
		}
		else
		{
			Json.SetField(TEXT("max_position_error"), MakeShared<FJsonValueNull>());
		}
	}

	// Stores the edited pose and writes it to the keys of an authoring Control Rig at that frame, so the rig shows what is stored.
	FControlRigWriteResult CommitPoseEdit(UAnimGenOfflineGeneratorSection& Section, FPoseEditSession& Session, int32 EditedFrameIndex)
	{
		FControlRigWriteResult RigWrite;
		if (!Session.Context.Sequencer.IsValid())
		{
			return RigWrite;
		}
		ISequencer& Sequencer = *Session.Context.Sequencer;
		Section.SetTargetPoseData(MoveTemp(Session.Data));
		RigWrite = WriteStoredPosesToControlRig(Sequencer, Section, Session.Grid, MakeArrayView(&EditedFrameIndex, 1), false);
		NotifySectionEdited(Sequencer, Section);
		return RigWrite;
	}

	// The JSON a pose edit function returns: the frame it edited and what happened to the Control Rig keys of that frame.
	TSharedRef<FJsonObject> MakePoseEditResultJson(const UAnimGenOfflineGeneratorSection& Section, int32 Frame, const FControlRigWriteResult& RigWrite)
	{
		const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("section"), Section.GetPathName());
		Json->SetNumberField(TEXT("frame"), Frame);
		SetControlRigWriteFields(*Json, RigWrite);
		return Json;
	}

	FString MakePoseEditResult(const UAnimGenOfflineGeneratorSection& Section, int32 Frame, const FControlRigWriteResult& RigWrite)
	{
		return JsonToString(MakePoseEditResultJson(Section, Frame, RigWrite));
	}

	// Adds the pinned bones to the edits of a pose function. Fails when a bone is both edited and pinned.
	bool AddPinnedBones(const FPoseSkeleton& Skeleton, TConstArrayView<FName> PinnedBoneNames, TMap<int32, FPoseEdit>& InOutEdits, FString& OutError)
	{
		TArray<int32> PinnedBoneIndices;
		if (!ResolvePoseBones(Skeleton, PinnedBoneNames, PinnedBoneIndices, OutError))
		{
			return false;
		}
		for (const int32 PinnedBoneIndex : PinnedBoneIndices)
		{
			if (InOutEdits.Contains(PinnedBoneIndex))
			{
				OutError = FString::Printf(TEXT("the bone %s cannot be both changed and pinned"), *Skeleton.BoneNames[PinnedBoneIndex].ToString());
				return false;
			}
			InOutEdits.Add(PinnedBoneIndex, FPoseEdit());
		}
		return true;
	}

	TSharedRef<FJsonObject> MakeJsonBoneTransform(const FAnimGenOfflineTargetPoseKeyframe& Keyframe, int32 BoneIndex)
	{
		const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetObjectField(TEXT("location"), MakeJsonVector(FVector(Keyframe.BonePositions[BoneIndex])));
		Json->SetObjectField(TEXT("rotation"), MakeJsonRotator(FQuat(Keyframe.BoneRotations[BoneIndex]).Rotator()));
		return Json;
	}

	// Whether the keys on the target channels and the stored targets describe the same frames.
	bool AreStoredTargetsCurrent(UAnimGenOfflinePoseGenerator& Generator, const FTargetGrid& Grid, const FAnimGenOfflineTargetPoseData& Data)
	{
		TArray<FMovieSceneAudioTriggerChannel*> PoseChannels;
		GatherPoseTargetChannels(Generator, PoseChannels);
		TSet<int32> PoseFrameIndices;
		for (const FMovieSceneAudioTriggerChannel* PoseChannel : PoseChannels)
		{
			if (!PoseChannel)
			{
				continue;
			}
			for (const FFrameNumber& KeyTime : PoseChannel->GetTimes())
			{
				const int32 FrameIndex = Grid.FindFrameIndex(KeyTime);
				if (FrameIndex != INDEX_NONE)
				{
					PoseFrameIndices.Add(FrameIndex);
				}
			}
		}
		if (PoseFrameIndices.Num() != Data.PoseKeyframes.Num() || !Data.PendingRecaptureTicks.IsEmpty())
		{
			return false;
		}
		for (const FAnimGenOfflineTargetPoseKeyframe& Keyframe : Data.PoseKeyframes)
		{
			if (!PoseFrameIndices.Contains(Keyframe.FrameIndex))
			{
				return false;
			}
		}

		TSet<int32> TransformFrameIndices;
		if (const FMovieSceneAudioTriggerChannel* TransformChannel = Generator.GetTargetTransformChannel())
		{
			for (const FFrameNumber& KeyTime : TransformChannel->GetTimes())
			{
				const int32 FrameIndex = Grid.FindFrameIndex(KeyTime);
				if (FrameIndex != INDEX_NONE)
				{
					TransformFrameIndices.Add(FrameIndex);
				}
			}
		}
		if (TransformFrameIndices.Num() != Data.TransformKeyframes.Num())
		{
			return false;
		}
		for (const FAnimGenOfflineTargetTransformKeyframe& Keyframe : Data.TransformKeyframes)
		{
			if (!TransformFrameIndices.Contains(Keyframe.FrameIndex))
			{
				return false;
			}
		}
		return true;
	}

	// The stored targets of a section as the JSON every target function returns.
	TSharedRef<FJsonObject> MakeTargetsJson(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section, const UMovieScene& MovieScene,
		bool bIncludeBoneTransforms)
	{
		const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("section"), Section.GetPathName());
		UAnimGenOfflinePoseGenerator* Generator = Section.GetPoseGenerator();
		Json->SetStringField(TEXT("movement_source"), GetMovementSourceName(Generator));
		Json->SetBoolField(TEXT("supports_target_poses"), Generator && Generator->GetSupportsTargetPoses());
		Json->SetBoolField(TEXT("supports_end_effectors"), Generator && Generator->GetSupportsTargetPoses() && Generator->GetSupportsEndEffectorTargets());
		Json->SetBoolField(TEXT("uses_target_transforms"), Generator && Generator->GetTargetTransformChannel() && Generator->GetUsesTargetTransforms());

		int32 StartFrame = 0;
		int32 EndFrame = 0;
		FAnimGenOfflineHelpers::GetSectionDisplayStartAndEndFrame(&MovieScene, Section, StartFrame, EndFrame);
		SetJsonFrameRange(*Json, StartFrame, EndFrame - 1, EndFrame, true);
		Json->SetNumberField(TEXT("display_rate"), MovieScene.GetDisplayRate().AsDecimal());
		Json->SetStringField(TEXT("rig"), LexToString(GetControlRigKind(Sequencer, Section)));

		TArray<TSharedPtr<FJsonValue>> PoseValues;
		TArray<TSharedPtr<FJsonValue>> TransformValues;
		ON_SCOPE_EXIT
		{
			Json->SetArrayField(TEXT("pose_keyframes"), PoseValues);
			Json->SetArrayField(TEXT("transform_keyframes"), TransformValues);
		};
		if (!Generator)
		{
			Json->SetStringField(TEXT("warning"), MakeNoGeneratorError());
			return Json;
		}
		Json->SetNumberField(TEXT("model_frame_rate"), Generator->GetModelFrameRate().AsDecimal());
		Json->SetObjectField(TEXT("facing_axis"), MakeJsonVector(Generator->GetModelFacingAxis()));

		FTargetGrid Grid;
		FString Warning;
		if (!BuildTargetGrid(Section, MovieScene, *Generator, Grid, Warning))
		{
			Json->SetStringField(TEXT("warning"), Warning);
			return Json;
		}

		// Reading changes nothing. Keys that were added or moved outside these functions get their stored target with the
		// next target function or generation, and until then the stored targets are reported as stale.
		const bool bIsStale = !AreStoredTargetsCurrent(*Generator, Grid, Section.GetTargetPoseData());
		Json->SetBoolField(TEXT("is_stale"), bIsStale);
		if (bIsStale)
		{
			Json->SetStringField(TEXT("warning"),
				TEXT("the target keys changed outside the scripting functions, so the stored targets do not match them yet. They update with the next target function or generation"));
		}

		// The pose target channels by the id AddPoseTargetChannelKeys takes, with the frames each of them keys.
		TArray<FPoseTargetChannelInfo> ChannelInfos;
		GatherPoseTargetChannelInfos(Section, *Generator, ChannelInfos);
		TArray<FMovieSceneAudioTriggerChannel*> KeyableChannels;
		GatherPoseTargetChannels(*Generator, KeyableChannels);
		TArray<TSharedPtr<FJsonValue>> ChannelValues;
		ChannelValues.Reserve(ChannelInfos.Num());
		TArray<int32> ChannelKeyFrames;
		for (const FPoseTargetChannelInfo& ChannelInfo : ChannelInfos)
		{
			if (!ChannelInfo.Channel)
			{
				continue;
			}
			ChannelKeyFrames.Reset();
			for (const FFrameNumber& KeyTime : ChannelInfo.Channel->GetTimes())
			{
				const int32 KeyFrameIndex = Grid.FindFrameIndex(KeyTime);
				if (KeyFrameIndex != INDEX_NONE)
				{
					ChannelKeyFrames.AddUnique(TickToDisplayFrame(&MovieScene, Grid.FrameNumbers[KeyFrameIndex]));
				}
			}
			ChannelKeyFrames.Sort();
			const TSharedRef<FJsonObject> ChannelJson = MakeShared<FJsonObject>();
			ChannelJson->SetStringField(TEXT("id"), ChannelInfo.Id.ToString());
			ChannelJson->SetStringField(TEXT("display_name"), ChannelInfo.DisplayName);
			ChannelJson->SetBoolField(TEXT("keyable"), KeyableChannels.Contains(ChannelInfo.Channel));
			ChannelJson->SetArrayField(TEXT("key_frames"), MakeJsonIntArray(ChannelKeyFrames));
			ChannelValues.Add(MakeShared<FJsonValueObject>(ChannelJson));
		}
		Json->SetArrayField(TEXT("pose_target_channels"), ChannelValues);

		FPoseSkeleton Skeleton;
		const bool bHasSkeleton = BuildPoseSkeleton(Sequencer, Section, *Generator, Skeleton, Warning);
		if (!bHasSkeleton)
		{
			Json->SetStringField(TEXT("warning"), Warning);
		}

		const FAnimGenOfflineTargetPoseData& Data = Section.GetTargetPoseData();
		const TSharedRef<FJsonObject> EffectorBones = MakeShared<FJsonObject>();
		for (int32 EffectorIndex = 0; EffectorIndex < NumEffectors; ++EffectorIndex)
		{
			const int32 BoneIndex = Skeleton.EffectorBoneIndices[EffectorIndex];
			if (Skeleton.BoneNames.IsValidIndex(BoneIndex))
			{
				EffectorBones->SetStringField(GetEffectorName(OrderedEffectors[EffectorIndex]), Skeleton.BoneNames[BoneIndex].ToString());
			}
			else
			{
				EffectorBones->SetField(GetEffectorName(OrderedEffectors[EffectorIndex]), MakeShared<FJsonValueNull>());
			}
		}
		Json->SetObjectField(TEXT("effector_bones"), EffectorBones);

		// The two bones above each hand and foot, so a script finds the limbs of any skeleton.
		const TSharedRef<FJsonObject> EffectorChains = MakeShared<FJsonObject>();
		for (int32 EffectorIndex = 0; EffectorIndex < NumLimbEffectors; ++EffectorIndex)
		{
			const int32 EndIndex = Skeleton.EffectorBoneIndices[EffectorIndex];
			const int32 LowerIndex = Skeleton.LimbJointIndices[EffectorIndex];
			const int32 UpperIndex = Skeleton.LimbRootIndices[EffectorIndex];
			if (!Skeleton.BoneNames.IsValidIndex(UpperIndex) || !Skeleton.BoneNames.IsValidIndex(LowerIndex) || !Skeleton.BoneNames.IsValidIndex(EndIndex))
			{
				continue;
			}
			const FName ChainBoneNames[] = { Skeleton.BoneNames[UpperIndex], Skeleton.BoneNames[LowerIndex], Skeleton.BoneNames[EndIndex] };
			EffectorChains->SetArrayField(GetEffectorName(OrderedEffectors[EffectorIndex]), MakeJsonNameArray(ChainBoneNames));
		}
		Json->SetObjectField(TEXT("effector_chains"), EffectorChains);
		const TConstArrayView<FName> BoneNames = Data.BoneNames.IsEmpty() ? TConstArrayView<FName>(Skeleton.BoneNames) : TConstArrayView<FName>(Data.BoneNames);
		Json->SetStringField(TEXT("root_bone"), BoneNames.IsEmpty() ? FString() : BoneNames[0].ToString());
		Json->SetArrayField(TEXT("bone_names"), MakeJsonNameArray(BoneNames));

		PoseValues.Reserve(Data.PoseKeyframes.Num());
		for (const FAnimGenOfflineTargetPoseKeyframe& Keyframe : Data.PoseKeyframes)
		{
			if (!Grid.FrameNumbers.IsValidIndex(Keyframe.FrameIndex))
			{
				continue;
			}
			const TSharedRef<FJsonObject> KeyJson = MakeShared<FJsonObject>();
			KeyJson->SetNumberField(TEXT("frame"), TickToDisplayFrame(&MovieScene, Grid.FrameNumbers[Keyframe.FrameIndex]));
			KeyJson->SetBoolField(TEXT("is_full_body"), Keyframe.bIsFullBodyTarget);
			TArray<TSharedPtr<FJsonValue>> EffectorValues;
			for (int32 EffectorIndex = 0; EffectorIndex < NumEffectors; ++EffectorIndex)
			{
				if (EnumHasAnyFlags(Keyframe.Effectors, OrderedEffectors[EffectorIndex]))
				{
					EffectorValues.Add(MakeShared<FJsonValueString>(GetEffectorName(OrderedEffectors[EffectorIndex])));
				}
			}
			KeyJson->SetArrayField(TEXT("effectors"), EffectorValues);
			KeyJson->SetObjectField(TEXT("actor_transform"), MakeJsonTransform(Keyframe.ActorTransform));

			const int32 NumKeyBones = FMath::Min(Keyframe.BonePositions.Num(), Keyframe.BoneRotations.Num());
			if (NumKeyBones > 0)
			{
				KeyJson->SetObjectField(TEXT("root"), MakeJsonBoneTransform(Keyframe, 0));
			}
			if (bHasSkeleton && IsKeyframeOnSkeleton(Data, Keyframe, Skeleton))
			{
				KeyJson->SetNumberField(TEXT("facing_yaw"), GetYawDegrees(GetPoseForward(Skeleton, Keyframe)));
				const TSharedRef<FJsonObject> EffectorTargets = MakeShared<FJsonObject>();
				for (int32 EffectorIndex = 0; EffectorIndex < NumEffectors; ++EffectorIndex)
				{
					const int32 BoneIndex = Skeleton.EffectorBoneIndices[EffectorIndex];
					if (BoneIndex >= 0 && BoneIndex < NumKeyBones)
					{
						const TSharedRef<FJsonObject> TargetJson = MakeJsonBoneTransform(Keyframe, BoneIndex);
						TargetJson->SetStringField(TEXT("bone"), Skeleton.BoneNames[BoneIndex].ToString());
						EffectorTargets->SetObjectField(GetEffectorName(OrderedEffectors[EffectorIndex]), TargetJson);
					}
				}
				KeyJson->SetObjectField(TEXT("effector_targets"), EffectorTargets);
			}
			if (bIncludeBoneTransforms)
			{
				const TSharedRef<FJsonObject> BonesJson = MakeShared<FJsonObject>();
				for (int32 BoneIndex = 0; BoneIndex < NumKeyBones && BoneIndex < Data.BoneNames.Num(); ++BoneIndex)
				{
					BonesJson->SetObjectField(Data.BoneNames[BoneIndex].ToString(), MakeJsonBoneTransform(Keyframe, BoneIndex));
				}
				KeyJson->SetObjectField(TEXT("bones"), BonesJson);
			}
			PoseValues.Add(MakeShared<FJsonValueObject>(KeyJson));
		}

		TransformValues.Reserve(Data.TransformKeyframes.Num());
		for (const FAnimGenOfflineTargetTransformKeyframe& Keyframe : Data.TransformKeyframes)
		{
			if (!Grid.FrameNumbers.IsValidIndex(Keyframe.FrameIndex))
			{
				continue;
			}
			const TSharedRef<FJsonObject> KeyJson = MakeJsonTransform(Keyframe.Transform);
			KeyJson->SetNumberField(TEXT("frame"), TickToDisplayFrame(&MovieScene, Grid.FrameNumbers[Keyframe.FrameIndex]));
			KeyJson->SetNumberField(TEXT("facing_yaw"), GetYawDegrees(Keyframe.Transform.GetRotation().RotateVector(Generator->GetModelFacingAxis())));
			TransformValues.Add(MakeShared<FJsonValueObject>(KeyJson));
		}
		return Json;
	}

	// Checks that every effector is one single effector the generator authors and returns its channels.
	bool ResolveEffectorChannels(UAnimGenOfflinePoseGenerator& Generator, TConstArrayView<EAnimGenOfflineEffector> Effectors,
		TArray<FMovieSceneAudioTriggerChannel*>& OutChannels, FString& OutError)
	{
		OutChannels.Reset(Effectors.Num());
		if (!Generator.GetSupportsTargetPoses() || !Generator.GetSupportsEndEffectorTargets())
		{
			OutError = FString::Printf(TEXT("the pose generator %s does not support end effector targets"), *Generator.GetClass()->GetName());
			return false;
		}
		if (Effectors.IsEmpty())
		{
			OutError = TEXT("Effectors is empty. Pass one or more of LeftHand, RightHand, LeftFoot, RightFoot, Hips");
			return false;
		}
		for (const EAnimGenOfflineEffector Effector : Effectors)
		{
			FMovieSceneAudioTriggerChannel* Channel = FMath::IsPowerOfTwo(static_cast<uint8>(Effector)) ? Generator.GetEffectorTargetChannel(Effector) : nullptr;
			if (!Channel)
			{
				OutError = FString::Printf(TEXT("%s is not an effector this generator authors. Pass single effectors: LeftHand, RightHand, LeftFoot, RightFoot, Hips"),
					*GetEffectorName(Effector));
				return false;
			}
			OutChannels.AddUnique(Channel);
		}
		return true;
	}

	bool HasGeneratedAnimation(const UAnimGenOfflineGeneratorSection& Section)
	{
		return Section.GetAnimSequence() != nullptr && Section.GetFrameData().IsValid();
	}

	// Stores the pose of the generated animation as the target pose of the keys on the given grid frames.
	bool CaptureGeneratedPoses(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section, UAnimGenOfflinePoseGenerator& Generator,
		const FTargetGrid& Grid, TConstArrayView<int32> FrameIndices, FString& OutError)
	{
		TArray<FFrameNumber> GridTicks;
		GridTicks.Reserve(FrameIndices.Num());
		for (const int32 FrameIndex : FrameIndices)
		{
			if (!Grid.FrameNumbers.IsValidIndex(FrameIndex))
			{
				continue;
			}
			const FFrameNumber GridTick = Grid.FrameNumbers[FrameIndex];
			FFrameNumber KeyGridTick;
			FFrameNumber MergedKeyTick;
			Section.MarkTargetPoseTickForRecapture(FindTargetPoseKeyForTick(Sequencer, Section, GridTick, KeyGridTick, MergedKeyTick) ? MergedKeyTick : GridTick);
			GridTicks.Add(GridTick);
		}
		if (!ReconcileStoredTargets(Sequencer, Section, Generator, true, false, true, OutError))
		{
			return false;
		}
		if (FAnimGenOfflineEditorHelpers::FindPoseControlRigTrack(Section, Sequencer))
		{
			return true;
		}

		// The capture above mutes the generated animation on a character without a pose Control Rig, so the generated
		// pose is sampled here with the animation playing and written into the stored targets.
		AActor* Actor = FAnimGenOfflineEditorHelpers::FindActorForSection(Section, Sequencer);
		USkeletalMeshComponent* MeshComponent = FAnimGenOfflineEditorHelpers::FindSkeletalMeshComponent(&Section, Sequencer);
		TArray<FTransform> BoneTransforms;
		TArray<FName> BoneNames;
		if (Actor && MeshComponent)
		{
			FAnimGenOfflineEditorHelpers::SampleActorBoneTransforms(Actor, MeshComponent, Sequencer, Grid.ModelFrameRate, GridTicks, BoneTransforms, BoneNames, false);
		}
		FAnimGenOfflineTargetPoseData Data = Section.GetTargetPoseData();
		const int32 NumBones = BoneNames.Num();
		if (NumBones == 0 || BoneNames != Data.BoneNames || BoneTransforms.Num() != GridTicks.Num() * NumBones)
		{
			OutError = TEXT("the generated pose could not be sampled from the character. Check that the character is bound and spawned in Sequencer");
			return false;
		}
		for (int32 SampleIndex = 0; SampleIndex < GridTicks.Num(); ++SampleIndex)
		{
			const int32 KeyframeIndex = FindPoseKeyframeIndex(Data, Grid.FindFrameIndex(GridTicks[SampleIndex]));
			if (!Data.PoseKeyframes.IsValidIndex(KeyframeIndex))
			{
				continue;
			}
			FAnimGenOfflineTargetPoseKeyframe& Keyframe = Data.PoseKeyframes[KeyframeIndex];
			Keyframe.BonePositions.SetNumUninitialized(NumBones);
			Keyframe.BoneRotations.SetNumUninitialized(NumBones);
			for (int32 BoneIndex = 0; BoneIndex < NumBones; ++BoneIndex)
			{
				const FTransform& BoneTransform = BoneTransforms[SampleIndex * NumBones + BoneIndex];
				Keyframe.BonePositions[BoneIndex] = FVector3f(BoneTransform.GetTranslation());
				Keyframe.BoneRotations[BoneIndex] = FQuat4f(BoneTransform.GetRotation());
			}
		}
		Section.SetTargetPoseData(MoveTemp(Data));
		return true;
	}

	// A target transform is a 2D location plus a yaw, so only those parts of a transform are stored. The height stays.
	FTransform MakeStoredTargetTransform(const FTransform& Requested, const FTransform& Stored)
	{
		const FVector RequestedLocation = Requested.GetLocation();
		return FTransform(FRotator(0.0, Requested.GetRotation().Rotator().Yaw, 0.0),
			FVector(RequestedLocation.X, RequestedLocation.Y, Stored.GetLocation().Z));
	}

	// The stored targets of a section as JSON, after bringing them in line with keys that were added or moved outside these
	// functions, with the status warnings of the section. Call it inside the undo step of a function that edits targets.
	TSharedRef<FJsonObject> MakeCurrentTargetsJson(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section, const UMovieScene& MovieScene,
		bool bIncludeBoneTransforms)
	{
		UAnimGenOfflinePoseGenerator* Generator = Section.GetPoseGenerator();
		FTargetGrid Grid;
		FString IgnoredError;
		if (Generator && BuildTargetGrid(Section, MovieScene, *Generator, Grid, IgnoredError)
			&& !AreStoredTargetsCurrent(*Generator, Grid, Section.GetTargetPoseData()))
		{
			ReconcileStoredTargets(Sequencer, Section, *Generator, true, true, false, IgnoredError);
		}
		const TSharedRef<FJsonObject> Json = MakeTargetsJson(Sequencer, Section, MovieScene, bIncludeBoneTransforms);
		SetStatusWarningsField(*Json, Section);
		return Json;
	}

	// The channels a script names by id: the full body channel and the effector channels the generator authors, by their id
	// or by FullBody and the effector names. Only keys on these get a stored pose and can be moved and removed again.
	bool ResolvePoseTargetChannels(const UAnimGenOfflineGeneratorSection& Section, UAnimGenOfflinePoseGenerator& Generator,
		TConstArrayView<FName> ChannelIds, TArray<FMovieSceneAudioTriggerChannel*>& OutChannels, FString& OutError)
	{
		OutChannels.Reset(ChannelIds.Num());
		TArray<FMovieSceneAudioTriggerChannel*> KeyableChannels;
		GatherPoseTargetChannels(Generator, KeyableChannels);
		if (KeyableChannels.IsEmpty())
		{
			OutError = FString::Printf(TEXT("the pose generator %s does not support target poses"), *Generator.GetClass()->GetName());
			return false;
		}
		TArray<FPoseTargetChannelInfo> ChannelInfos;
		GatherPoseTargetChannelInfos(Section, Generator, ChannelInfos);
		TArray<FName> AvailableIds;
		AvailableIds.Reserve(ChannelInfos.Num());
		for (const FPoseTargetChannelInfo& ChannelInfo : ChannelInfos)
		{
			if (KeyableChannels.Contains(ChannelInfo.Channel))
			{
				AvailableIds.Add(ChannelInfo.Id);
			}
		}
		if (AvailableIds.IsEmpty())
		{
			AvailableIds.Add(GetFullBodyTargetChannelId());
		}
		if (ChannelIds.IsEmpty())
		{
			OutError = FString::Printf(TEXT("ChannelIds is empty. Pass one or more of: %s"), *JoinNames(AvailableIds));
			return false;
		}
		const TStaticArray<FName, NumEffectors>& EffectorAliases = GetEffectorBoneAliases();
		const bool bHasEffectorChannels = Generator.GetSupportsEndEffectorTargets();
		for (const FName& ChannelId : ChannelIds)
		{
			const FPoseTargetChannelInfo* ChannelInfo = ChannelInfos.FindByPredicate([&ChannelId](const FPoseTargetChannelInfo& Candidate)
				{
					return Candidate.Id == ChannelId;
				});
			FMovieSceneAudioTriggerChannel* Channel = ChannelInfo ? ChannelInfo->Channel : nullptr;
			if (!Channel && ChannelId == GetFullBodyTargetChannelId())
			{
				Channel = Generator.GetTargetPoseChannel();
			}
			for (int32 EffectorIndex = 0; !Channel && bHasEffectorChannels && EffectorIndex < NumEffectors; ++EffectorIndex)
			{
				if (ChannelId == EffectorAliases[EffectorIndex])
				{
					Channel = Generator.GetEffectorTargetChannel(OrderedEffectors[EffectorIndex]);
				}
			}
			if (!Channel)
			{
				OutError = FString::Printf(
					TEXT("%s is not a pose target channel of this generator. The channels that can be keyed, see pose_target_channels in GetTargets: %s"),
					*ChannelId.ToString(), *JoinNames(AvailableIds));
				return false;
			}
			if (!KeyableChannels.Contains(Channel))
			{
				OutError = FString::Printf(
					TEXT("%s is a channel of this generator that takes no stored target pose, so a key on it could not be read, moved or removed by these functions. The channels that can be keyed: %s"),
					*ChannelId.ToString(), *JoinNames(AvailableIds));
				return false;
			}
			OutChannels.AddUnique(Channel);
		}
		return true;
	}

	// The pose target channels that Auto Key Channels turns on, which the capture button keys, in the order of the generator.
	// Returns false with the full body channel alone when none of them is turned on.
	bool GatherAutoKeyChannels(const UAnimGenOfflineGeneratorSection& Section, UAnimGenOfflinePoseGenerator& Generator,
		TArray<FMovieSceneAudioTriggerChannel*>& OutChannels, TArray<FName>& OutChannelIds)
	{
		OutChannels.Reset();
		OutChannelIds.Reset();
		TArray<FMovieSceneAudioTriggerChannel*> KeyableChannels;
		GatherPoseTargetChannels(Generator, KeyableChannels);
		TArray<FPoseTargetChannelInfo> ChannelInfos;
		GatherPoseTargetChannelInfos(Section, Generator, ChannelInfos);
		const UAnimGenOfflineGeneratorTrack* GeneratorTrack = Section.GetTypedOuter<UAnimGenOfflineGeneratorTrack>();
		for (const FPoseTargetChannelInfo& ChannelInfo : ChannelInfos)
		{
			if (GeneratorTrack && ChannelInfo.Channel && KeyableChannels.Contains(ChannelInfo.Channel) && GeneratorTrack->ShouldAutoKeyChannel(ChannelInfo.Id))
			{
				OutChannels.Add(ChannelInfo.Channel);
				OutChannelIds.Add(ChannelInfo.Id);
			}
		}
		if (!OutChannels.IsEmpty())
		{
			return true;
		}
		if (FMovieSceneAudioTriggerChannel* PoseChannel = Generator.GetTargetPoseChannel())
		{
			OutChannels.Add(PoseChannel);
			OutChannelIds.Add(GetFullBodyTargetChannelId());
		}
		return false;
	}

	// Brings the authoring Control Rig in line with pose target keys that moved. The rig keys of a pose only follow it onto a
	// frame without rig keys, so every other destination gets its stored pose written, and a frame that was left is cleared.
	FControlRigWriteResult SyncControlRigWithMovedPoses(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section,
		UAnimGenOfflinePoseGenerator& Generator, const FTargetGrid& Grid, TConstArrayView<int32> SourceFrameIndices,
		TConstArrayView<int32> DestinationFrameIndices, const TSet<int32>& RigKeyedDestinationsBeforeMove)
	{
		TSet<int32> RigKeyedDestinations;
		GatherControlRigKeyedFrames(Sequencer, Section, Grid, DestinationFrameIndices, RigKeyedDestinations);
		TArray<int32> FramesToWrite;
		FramesToWrite.Reserve(DestinationFrameIndices.Num());
		for (const int32 FrameIndex : DestinationFrameIndices)
		{
			const bool bRigKeysArrived = RigKeyedDestinations.Contains(FrameIndex) && !RigKeyedDestinationsBeforeMove.Contains(FrameIndex);
			if (!bRigKeysArrived && FindPoseKeyframeIndex(Section.GetTargetPoseData(), FrameIndex) != INDEX_NONE)
			{
				FramesToWrite.Add(FrameIndex);
			}
		}

		TArray<FMovieSceneAudioTriggerChannel*> PoseChannels;
		GatherPoseTargetChannels(Generator, PoseChannels);
		TArray<int32> VacatedFrameIndices;
		VacatedFrameIndices.Reserve(SourceFrameIndices.Num());
		for (const int32 FrameIndex : SourceFrameIndices)
		{
			bool bStillKeyed = DestinationFrameIndices.Contains(FrameIndex);
			for (const FMovieSceneAudioTriggerChannel* PoseChannel : PoseChannels)
			{
				bStillKeyed |= PoseChannel && HasKeyOnFrame(*PoseChannel, Grid, FrameIndex);
			}
			if (!bStillKeyed)
			{
				VacatedFrameIndices.Add(FrameIndex);
			}
		}
		RemoveControlRigKeysOnFrames(Sequencer, Section, Grid, VacatedFrameIndices);

		if (FramesToWrite.IsEmpty())
		{
			// Every moved pose took the rig keys of its frame along, which reproduce it as they did before the move.
			FControlRigWriteResult Result;
			Result.RigKind = GetControlRigKind(Sequencer, Section);
			Result.bKeyed = true;
			return Result;
		}
		return WriteStoredPosesToControlRig(Sequencer, Section, Grid, FramesToWrite, false);
	}

	// Finds the channels a function that adds pose target keys writes to. Returns false with OutError set when it cannot.
	using FResolveTargetChannels = TFunctionRef<bool(const UAnimGenOfflineGeneratorSection& Section, UAnimGenOfflinePoseGenerator& Generator,
		TArray<FMovieSceneAudioTriggerChannel*>& OutChannels, FString& OutError)>;

	// Shared body of the functions that add pose target keys: full body, effectors or channels by id.
	FString AddPoseTargetKeys(const TCHAR* FunctionName, const FText& TransactionText, UAnimGenOfflineGeneratorSection* Section,
		TConstArrayView<int32> Frames, bool bFromGeneratedPose, bool bRecapture, FResolveTargetChannels ResolveChannels)
	{
		FSectionContext Context;
		FString Error;
		if (!OpenSection(Section, true, Context, Error) || !Section || !Context.MovieScene || !Context.Sequencer.IsValid())
		{
			RaiseScriptError(FunctionName, Error);
			return FString();
		}
		ISequencer& Sequencer = *Context.Sequencer;
		const UMovieScene& MovieScene = *Context.MovieScene;
		UAnimGenOfflinePoseGenerator* Generator = Section->GetPoseGenerator();
		if (!Generator)
		{
			RaiseScriptError(FunctionName, MakeNoGeneratorError());
			return FString();
		}
		if (Frames.IsEmpty())
		{
			RaiseScriptError(FunctionName, TEXT("Frames is empty. Pass the display rate frames to key"));
			return FString();
		}
		if (bFromGeneratedPose && bRecapture)
		{
			RaiseScriptError(FunctionName,
				TEXT("bFromGeneratedPose and bRecapture name two different sources for the pose. Pass bFromGeneratedPose for the generated pose or bRecapture for the pose the character shows"));
			return FString();
		}
		if (bFromGeneratedPose && !HasGeneratedAnimation(*Section))
		{
			RaiseScriptError(FunctionName, FString::Printf(TEXT("%s. Or pass bFromGeneratedPose false to store the pose the character shows"),
				*MakeNoGeneratedAnimationError()));
			return FString();
		}

		FTargetGrid Grid;
		TArray<int32> FrameIndices;
		TArray<FMovieSceneAudioTriggerChannel*> Channels;
		if (!ResolveChannels(*Section, *Generator, Channels, Error)
			|| !BuildTargetGrid(*Section, MovieScene, *Generator, Grid, Error)
			|| !ResolveGridFrames(*Section, MovieScene, Grid, Frames, FrameIndices, Error)
			|| !ValidateCaptureCharacter(Sequencer, *Section, Error))
		{
			RaiseScriptError(FunctionName, Error);
			return FString();
		}

		FScriptingTransaction Transaction(TransactionText);
		Section->Modify();

		// Keys that were added or moved outside these functions get their stored pose first. The frames below are then judged
		// on current data, so a pose that is about to move onto a frame is not taken for a missing one and captured again.
		const bool bTargetsWereStale = !AreStoredTargetsCurrent(*Generator, Grid, Section->GetTargetPoseData());
		if (bTargetsWereStale && !ReconcileStoredTargets(Sequencer, *Section, *Generator, true, false, false, Error))
		{
			RaiseScriptError(FunctionName, MakeRolledBackError(Transaction, Error));
			return FString();
		}

		// The frames that hold a stored pose before the call keep it, unless the caller asks for a new capture.
		TArray<int32> StoredFrameIndices;
		TArray<int32> CapturedFrameIndices;
		StoredFrameIndices.Reserve(FrameIndices.Num());
		CapturedFrameIndices.Reserve(FrameIndices.Num());
		for (const int32 FrameIndex : FrameIndices)
		{
			const bool bHasStoredPose = FindPoseKeyframeIndex(Section->GetTargetPoseData(), FrameIndex) != INDEX_NONE;
			if (bHasStoredPose)
			{
				StoredFrameIndices.Add(FrameIndex);
			}
			if (!bHasStoredPose || bRecapture || bFromGeneratedPose)
			{
				CapturedFrameIndices.Add(FrameIndex);
			}
		}

		TArray<FAddedKey> AddedKeys;
		for (FMovieSceneAudioTriggerChannel* Channel : Channels)
		{
			if (Channel)
			{
				AddKeysOnFrames(*Channel, Grid, FrameIndices, AddedKeys);
			}
		}

		TArray<int32> RecapturedFrames;
		if (bRecapture)
		{
			// The stored pose of a frame is captured again under the identity of its keyframe and of the key on the grid tick.
			RecapturedFrames.Reserve(StoredFrameIndices.Num());
			for (const int32 FrameIndex : StoredFrameIndices)
			{
				const FFrameNumber GridTick = Grid.FrameNumbers[FrameIndex];
				const int32 KeyframeIndex = FindPoseKeyframeIndex(Section->GetTargetPoseData(), FrameIndex);
				if (Section->GetTargetPoseData().PoseKeyframes.IsValidIndex(KeyframeIndex))
				{
					Section->MarkTargetPoseTickForRecapture(Section->GetTargetPoseData().PoseKeyframes[KeyframeIndex].KeyTick);
				}
				FFrameNumber KeyGridTick;
				FFrameNumber MergedKeyTick;
				Section->MarkTargetPoseTickForRecapture(
					FindTargetPoseKeyForTick(Sequencer, *Section, GridTick, KeyGridTick, MergedKeyTick) ? MergedKeyTick : GridTick);
				RecapturedFrames.Add(TickToDisplayFrame(&MovieScene, GridTick));
			}
		}
		else if (!bFromGeneratedPose)
		{
			KeepStoredPosesOfAddedKeys(*Section, Grid, AddedKeys);
		}

		const FControlRigPinResult Pin = PinControlRigForNewKeys(Sequencer, *Section, AddedKeys);
		const bool bStored = bFromGeneratedPose
			? CaptureGeneratedPoses(Sequencer, *Section, *Generator, Grid, FrameIndices, Error)
			: ReconcileStoredTargets(Sequencer, *Section, *Generator, true, false, false, Error);
		if (!bStored)
		{
			RemoveAddedKeys(AddedKeys);
			if (bRecapture && !Section->GetTargetPoseData().PendingRecaptureTicks.IsEmpty())
			{
				// A capture that failed must not happen later behind the back of the caller.
				FAnimGenOfflineTargetPoseData Data = Section->GetTargetPoseData();
				Data.PendingRecaptureTicks.Reset();
				Section->SetTargetPoseData(MoveTemp(Data));
			}

			// The rig keys that pinned the new keys and the frames a partial capture marked are taken back with the rest of the call.
			RaiseScriptError(FunctionName, MakeRolledBackError(Transaction, Error));
			return FString();
		}

		// A pose that was captured from the rig agrees with it already. Any other pose this call captured is written to the rig
		// keys of its frame, so the rig shows the stored pose when the character is edited.
		FControlRigWriteResult RigWrite;
		RigWrite.RigKind = GetControlRigKind(Sequencer, *Section);
		const bool bCapturedFromRig = !bFromGeneratedPose && FAnimGenOfflineControlRigAuthoring::IsCapturingLivePose(Sequencer, Section->GetBindingGuid());
		if (RigWrite.RigKind != EControlRigKind::None && !CapturedFrameIndices.IsEmpty())
		{
			if (bCapturedFromRig)
			{
				RigWrite.bKeyed = true;
			}
			else
			{
				RigWrite = WriteStoredPosesToControlRig(Sequencer, *Section, Grid, CapturedFrameIndices, false);
			}
		}
		RigWrite.bPinned = Pin.bPinned;

		if (!AddedKeys.IsEmpty() || bFromGeneratedPose || !RecapturedFrames.IsEmpty())
		{
			NotifySectionEdited(Sequencer, *Section);
		}
		else if (!bTargetsWereStale)
		{
			Transaction.CancelUnchanged();
		}
		const TSharedRef<FJsonObject> Json = MakeCurrentTargetsJson(Sequencer, *Section, MovieScene, false);
		Json->SetArrayField(TEXT("recaptured_frames"), MakeJsonIntArray(RecapturedFrames));
		SetControlRigWriteFields(*Json, RigWrite);
		Json->SetBoolField(TEXT("control_rig_pinned"), RigWrite.bPinned);
		return JsonToString(Json);
	}

	// One move of MoveTargetKeys, with the grid frames of its display frames and what was found on them.
	struct FTargetKeyMove
	{
		int32 FromFrame = 0;
		int32 ToFrame = 0;
		int32 FromFrameIndex = INDEX_NONE;
		int32 ToFrameIndex = INDEX_NONE;
		bool bHasPoseKey = false;
		bool bHasTransformKey = false;
		bool bBlocked = false;
	};

	// Pairs the frames of a key move and snaps them onto the grid. Fails on a frame outside the section, a frame that would
	// move onto itself and a frame that is listed twice as a source or as a destination.
	bool ResolveTargetKeyMoves(const UAnimGenOfflineGeneratorSection& Section, const UMovieScene& MovieScene, const FTargetGrid& Grid,
		TConstArrayView<int32> FromFrames, TConstArrayView<int32> ToFrames, TArray<FTargetKeyMove>& OutMoves, FString& OutError)
	{
		OutMoves.Reset(FromFrames.Num());
		TArray<int32> FrameIndices;
		for (int32 MoveIndex = 0; MoveIndex < FromFrames.Num() && MoveIndex < ToFrames.Num(); ++MoveIndex)
		{
			FTargetKeyMove& Move = OutMoves.AddDefaulted_GetRef();
			Move.FromFrame = FromFrames[MoveIndex];
			Move.ToFrame = ToFrames[MoveIndex];
			if (!ResolveGridFrames(Section, MovieScene, Grid, MakeArrayView(&Move.FromFrame, 1), FrameIndices, OutError) || FrameIndices.IsEmpty())
			{
				return false;
			}
			Move.FromFrameIndex = FrameIndices[0];
			if (!ResolveGridFrames(Section, MovieScene, Grid, MakeArrayView(&Move.ToFrame, 1), FrameIndices, OutError) || FrameIndices.IsEmpty())
			{
				return false;
			}
			Move.ToFrameIndex = FrameIndices[0];
			if (Move.FromFrameIndex == Move.ToFrameIndex)
			{
				OutError = FString::Printf(TEXT("frame %d would move onto itself, frame %d is the same frame of the generator"), Move.FromFrame, Move.ToFrame);
				return false;
			}
			for (int32 EarlierIndex = 0; EarlierIndex < MoveIndex; ++EarlierIndex)
			{
				if (OutMoves[EarlierIndex].FromFrameIndex == Move.FromFrameIndex)
				{
					OutError = FString::Printf(TEXT("frame %d is listed more than once in FromFrames"), Move.FromFrame);
					return false;
				}
				if (OutMoves[EarlierIndex].ToFrameIndex == Move.ToFrameIndex)
				{
					OutError = FString::Printf(TEXT("frame %d is listed more than once in ToFrames"), Move.ToFrame);
					return false;
				}
			}
		}
		return true;
	}

	// The display frames the channels key inside the section, sorted and without repeats. Null channels are skipped.
	void GatherKeyDisplayFrames(TConstArrayView<FMovieSceneAudioTriggerChannel*> Channels, const UMovieScene& MovieScene, const FTargetGrid& Grid,
		TArray<int32>& OutDisplayFrames)
	{
		OutDisplayFrames.Reset();
		for (const FMovieSceneAudioTriggerChannel* Channel : Channels)
		{
			if (!Channel)
			{
				continue;
			}
			for (const FFrameNumber& KeyTime : Channel->GetTimes())
			{
				const int32 KeyFrameIndex = Grid.FindFrameIndex(KeyTime);
				if (KeyFrameIndex != INDEX_NONE)
				{
					OutDisplayFrames.AddUnique(TickToDisplayFrame(&MovieScene, Grid.FrameNumbers[KeyFrameIndex]));
				}
			}
		}
		OutDisplayFrames.Sort();
	}

	TArray<TSharedPtr<FJsonValue>> MakeJsonKeyMoves(TConstArrayView<FTargetKeyMove> Moves, bool bBlocked)
	{
		TArray<TSharedPtr<FJsonValue>> MoveValues;
		MoveValues.Reserve(Moves.Num());
		for (const FTargetKeyMove& Move : Moves)
		{
			if (Move.bBlocked != bBlocked)
			{
				continue;
			}
			const TSharedRef<FJsonObject> MoveJson = MakeShared<FJsonObject>();
			MoveJson->SetNumberField(TEXT("from"), Move.FromFrame);
			MoveJson->SetNumberField(TEXT("to"), Move.ToFrame);
			MoveValues.Add(MakeShared<FJsonValueObject>(MoveJson));
		}
		return MoveValues;
	}

	// Shared body of the functions that add target transform keys. Transforms is empty or parallel to Frames.
	FString AddTargetTransformKeys(const TCHAR* FunctionName, UAnimGenOfflineGeneratorSection* Section, TConstArrayView<int32> Frames,
		TConstArrayView<FTransform> Transforms)
	{
		FSectionContext Context;
		FString Error;
		if (!OpenSection(Section, true, Context, Error) || !Section || !Context.MovieScene || !Context.Sequencer.IsValid())
		{
			RaiseScriptError(FunctionName, Error);
			return FString();
		}
		UAnimGenOfflinePoseGenerator* Generator = Section->GetPoseGenerator();
		if (!Generator)
		{
			RaiseScriptError(FunctionName, MakeNoGeneratorError());
			return FString();
		}
		FMovieSceneAudioTriggerChannel* TransformChannel = Generator->GetTargetTransformChannel();
		if (!TransformChannel)
		{
			RaiseScriptError(FunctionName, FString::Printf(TEXT("the pose generator %s does not support target transforms"), *Generator->GetClass()->GetName()));
			return FString();
		}
		if (!Generator->GetUsesTargetTransforms())
		{
			RaiseScriptError(FunctionName,
				TEXT("target transforms are ignored in Sequencer movement mode. Call SetMovementSource(Section, GeneratedAnimation) first, or use SetCharacterPath to move the character in Sequencer mode"));
			return FString();
		}
		if (Frames.IsEmpty())
		{
			RaiseScriptError(FunctionName, TEXT("Frames is empty. Pass the display rate frames to key"));
			return FString();
		}
		for (int32 TransformIndex = 0; TransformIndex < Transforms.Num(); ++TransformIndex)
		{
			if (!IsUsableTransform(Transforms[TransformIndex]))
			{
				RaiseScriptError(FunctionName, FString::Printf(
					TEXT("transform %d is not usable. Every number must be finite and every coordinate between -%.0f and %.0f cm"),
					TransformIndex, MaxWorldCoordinate, MaxWorldCoordinate));
				return FString();
			}
		}

		FTargetGrid Grid;
		TArray<int32> FrameIndices;
		if (!BuildTargetGrid(*Section, *Context.MovieScene, *Generator, Grid, Error)
			|| !ResolveGridFrames(*Section, *Context.MovieScene, Grid, Frames, FrameIndices, Error))
		{
			RaiseScriptError(FunctionName, Error);
			return FString();
		}
		if (FrameIndices.Num() != Frames.Num())
		{
			RaiseScriptError(FunctionName, TEXT("two of the frames snap to the same frame of the generator. Pass each frame once"));
			return FString();
		}

		FScriptingTransaction Transaction(LOCTEXT("AddTargetTransformKeys", "Add Target Transform Keys"));
		Section->Modify();
		TArray<FAddedKey> AddedKeys;
		AddKeysOnFrames(*TransformChannel, Grid, FrameIndices, AddedKeys);
		const bool bCaptured = ReconcileStoredTargets(*Context.Sequencer, *Section, *Generator, false, true, false, Error);
		if (!bCaptured && Transforms.IsEmpty())
		{
			RemoveAddedKeys(AddedKeys);
			Transaction.CancelUnchanged();
			RaiseScriptError(FunctionName, Error);
			return FString();
		}
		if (!bCaptured)
		{
			// The character could not be sampled, which only matters for the height. The given transforms are stored as they
			// are, and their keys are recorded as known so a later reconcile does not capture them again.
			TArray<FAnimGenOfflineTargetTransformKeyframe> Keyframes = Section->GetTargetPoseData().TransformKeyframes;
			TArray<FFrameNumber> StoredTicks;
			StoredTicks.Reserve(FrameIndices.Num());
			for (int32 TransformIndex = 0; TransformIndex < Transforms.Num() && TransformIndex < FrameIndices.Num(); ++TransformIndex)
			{
				const int32 FrameIndex = FrameIndices[TransformIndex];
				const bool bStored = Keyframes.ContainsByPredicate([FrameIndex](const FAnimGenOfflineTargetTransformKeyframe& Candidate)
					{
						return Candidate.FrameIndex == FrameIndex;
					});
				if (bStored || !Grid.FrameNumbers.IsValidIndex(FrameIndex))
				{
					continue;
				}
				FAnimGenOfflineTargetTransformKeyframe& Keyframe = Keyframes.AddDefaulted_GetRef();
				Keyframe.KeyTick = Grid.FrameNumbers[FrameIndex];
				Keyframe.FrameIndex = FrameIndex;
				Keyframe.Transform = FTransform(FRotator(0.0, Transforms[TransformIndex].GetRotation().Rotator().Yaw, 0.0), Transforms[TransformIndex].GetLocation());
				StoredTicks.Add(Keyframe.KeyTick);
			}
			Keyframes.Sort([](const FAnimGenOfflineTargetTransformKeyframe& First, const FAnimGenOfflineTargetTransformKeyframe& Second)
				{
					return First.FrameIndex < Second.FrameIndex;
				});
			Section->SetTargetTransformKeyframes(MoveTemp(Keyframes));
			MarkTargetKeysAsReconciled(*Section, StoredTicks, true);
		}

		for (int32 TransformIndex = 0; TransformIndex < Transforms.Num() && TransformIndex < FrameIndices.Num(); ++TransformIndex)
		{
			const int32 FrameIndex = FrameIndices[TransformIndex];
			const FAnimGenOfflineTargetTransformKeyframe* Keyframe = Section->GetTargetPoseData().TransformKeyframes.FindByPredicate(
				[FrameIndex](const FAnimGenOfflineTargetTransformKeyframe& Candidate)
				{
					return Candidate.FrameIndex == FrameIndex;
				});
			if (Keyframe)
			{
				Section->SetTargetTransformKeyframe(Keyframe->KeyTick, MakeStoredTargetTransform(Transforms[TransformIndex], Keyframe->Transform));
			}
		}
		NotifySectionEdited(*Context.Sequencer, *Section);
		return JsonToString(MakeCurrentTargetsJson(*Context.Sequencer, *Section, *Context.MovieScene, false));
	}
}

FString UAnimGenOfflineScriptingSubsystem::AddTargetPoseKeys(UAnimGenOfflineGeneratorSection* Section, const TArray<int32>& Frames, bool bRecapture)
{
	using namespace UE::AnimGenOffline::Scripting;

	return SectionHelpers::AddPoseTargetKeys(TEXT("AddTargetPoseKeys"), LOCTEXT("AddTargetPoseKeys", "Add Target Pose Keys"), Section, Frames, false, bRecapture,
		[](const UAnimGenOfflineGeneratorSection& TargetSection, UAnimGenOfflinePoseGenerator& Generator,
			TArray<FMovieSceneAudioTriggerChannel*>& OutChannels, FString& OutError)
		{
			FMovieSceneAudioTriggerChannel* PoseChannel = Generator.GetSupportsTargetPoses() ? Generator.GetTargetPoseChannel() : nullptr;
			if (!PoseChannel)
			{
				OutError = FString::Printf(TEXT("the pose generator %s does not support target poses"), *Generator.GetClass()->GetName());
				return false;
			}
			OutChannels.Reset();
			OutChannels.Add(PoseChannel);
			return true;
		});
}

FString UAnimGenOfflineScriptingSubsystem::AddEffectorTargetKeys(UAnimGenOfflineGeneratorSection* Section, const TArray<EAnimGenOfflineEffector>& Effectors,
	const TArray<int32>& Frames, bool bFromGeneratedPose, bool bRecapture)
{
	using namespace UE::AnimGenOffline::Scripting;

	return SectionHelpers::AddPoseTargetKeys(TEXT("AddEffectorTargetKeys"), LOCTEXT("AddEffectorTargetKeys", "Add Effector Target Keys"), Section, Frames,
		bFromGeneratedPose, bRecapture,
		[&Effectors](const UAnimGenOfflineGeneratorSection& TargetSection, UAnimGenOfflinePoseGenerator& Generator,
			TArray<FMovieSceneAudioTriggerChannel*>& OutChannels, FString& OutError)
		{
			return SectionHelpers::ResolveEffectorChannels(Generator, Effectors, OutChannels, OutError);
		});
}

FString UAnimGenOfflineScriptingSubsystem::AddPoseTargetChannelKeys(UAnimGenOfflineGeneratorSection* Section, const TArray<FName>& ChannelIds,
	const TArray<int32>& Frames, bool bFromGeneratedPose, bool bRecapture)
{
	using namespace UE::AnimGenOffline::Scripting;

	return SectionHelpers::AddPoseTargetKeys(TEXT("AddPoseTargetChannelKeys"), LOCTEXT("AddPoseTargetChannelKeys", "Add Pose Target Keys"), Section, Frames,
		bFromGeneratedPose, bRecapture,
		[&ChannelIds](const UAnimGenOfflineGeneratorSection& TargetSection, UAnimGenOfflinePoseGenerator& Generator,
			TArray<FMovieSceneAudioTriggerChannel*>& OutChannels, FString& OutError)
		{
			return SectionHelpers::ResolvePoseTargetChannels(TargetSection, Generator, ChannelIds, OutChannels, OutError);
		});
}

FString UAnimGenOfflineScriptingSubsystem::AddTargetTransformKeys(UAnimGenOfflineGeneratorSection* Section, const TArray<int32>& Frames,
	const TArray<FTransform>& Transforms)
{
	using namespace UE::AnimGenOffline::Scripting;
	const TCHAR* FunctionName = TEXT("AddTargetTransformKeys");

	if (!Transforms.IsEmpty() && Transforms.Num() != Frames.Num())
	{
		RaiseScriptError(FunctionName, FString::Printf(
			TEXT("Frames has %d entries and Transforms has %d. Pass one transform per frame, or no transforms to capture the visible character"),
			Frames.Num(), Transforms.Num()));
		return FString();
	}
	return SectionHelpers::AddTargetTransformKeys(FunctionName, Section, Frames, Transforms);
}

FString UAnimGenOfflineScriptingSubsystem::AddTargetLocationKeys(UAnimGenOfflineGeneratorSection* Section, const TArray<int32>& Frames,
	const TArray<FVector>& Locations, const TArray<float>& FacingYaws)
{
	using namespace UE::AnimGenOffline::Scripting;
	const TCHAR* FunctionName = TEXT("AddTargetLocationKeys");

	FString Error;
	if (!ValidateGeneratorSection(Section, Error) || !Section)
	{
		RaiseScriptError(FunctionName, Error);
		return FString();
	}
	if (Frames.IsEmpty() || Locations.Num() != Frames.Num() || FacingYaws.Num() != Frames.Num())
	{
		RaiseScriptError(FunctionName, FString::Printf(
			TEXT("Frames has %d entries, Locations %d and FacingYaws %d. Pass one location and one facing yaw per frame, and at least one frame"),
			Frames.Num(), Locations.Num(), FacingYaws.Num()));
		return FString();
	}
	const UAnimGenOfflinePoseGenerator* Generator = Section->GetPoseGenerator();
	if (!Generator)
	{
		RaiseScriptError(FunctionName, SectionHelpers::MakeNoGeneratorError());
		return FString();
	}

	// The stored yaw turns the facing axis of the generator, so the yaw of that axis is taken off the requested direction.
	const double FacingAxisYaw = SectionHelpers::GetYawDegrees(Generator->GetModelFacingAxis());
	TArray<FTransform> Transforms;
	Transforms.Reserve(Frames.Num());
	for (int32 KeyIndex = 0; KeyIndex < Frames.Num(); ++KeyIndex)
	{
		if (!FMath::IsFinite(FacingYaws[KeyIndex]) || !SectionHelpers::IsUsableLocation(Locations[KeyIndex]))
		{
			RaiseScriptError(FunctionName, FString::Printf(
				TEXT("the location or facing yaw of frame %d is not usable. Every number must be finite and every coordinate between -%.0f and %.0f cm"),
				Frames[KeyIndex], SectionHelpers::MaxWorldCoordinate, SectionHelpers::MaxWorldCoordinate));
			return FString();
		}
		Transforms.Emplace(FRotator(0.0, FacingYaws[KeyIndex] - FacingAxisYaw, 0.0), Locations[KeyIndex]);
	}
	return SectionHelpers::AddTargetTransformKeys(FunctionName, Section, Frames, Transforms);
}

void UAnimGenOfflineScriptingSubsystem::SetTargetTransform(UAnimGenOfflineGeneratorSection* Section, int32 Frame, const FTransform& Transform)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Scripting;
	const TCHAR* FunctionName = TEXT("SetTargetTransform");

	SectionHelpers::FSectionContext Context;
	FString Error;
	if (!SectionHelpers::OpenSection(Section, true, Context, Error) || !Section || !Context.MovieScene || !Context.Sequencer.IsValid())
	{
		RaiseScriptError(FunctionName, Error);
		return;
	}
	UAnimGenOfflinePoseGenerator* Generator = Section->GetPoseGenerator();
	if (!Generator || !Generator->GetTargetTransformChannel())
	{
		RaiseScriptError(FunctionName, Generator
			? FString::Printf(TEXT("the pose generator %s does not support target transforms"), *Generator->GetClass()->GetName())
			: SectionHelpers::MakeNoGeneratorError());
		return;
	}

	if (!SectionHelpers::IsUsableTransform(Transform))
	{
		RaiseScriptError(FunctionName, FString::Printf(
			TEXT("Transform is not usable. Every number must be finite and every coordinate between -%.0f and %.0f cm"),
			SectionHelpers::MaxWorldCoordinate, SectionHelpers::MaxWorldCoordinate));
		return;
	}

	SectionHelpers::FTargetGrid Grid;
	TArray<int32> FrameIndices;
	if (!SectionHelpers::BuildTargetGrid(*Section, *Context.MovieScene, *Generator, Grid, Error)
		|| !SectionHelpers::ResolveGridFrames(*Section, *Context.MovieScene, Grid, MakeArrayView(&Frame, 1), FrameIndices, Error))
	{
		RaiseScriptError(FunctionName, Error);
		return;
	}

	// A key that was added outside these functions gets its stored transform here, inside the undo step of the call.
	SectionHelpers::FScriptingTransaction Transaction(LOCTEXT("SetTargetTransform", "Set Target Transform"));
	Section->Modify();
	const FAnimGenOfflineTargetPoseData TargetsBefore = Section->GetTargetPoseData();
	const bool bReconciled = SectionHelpers::ReconcileStoredTargets(*Context.Sequencer, *Section, *Generator, false, true, false, Error);
	const bool bReconcileChangedTargets = !SectionHelpers::AreTargetsIdentical(TargetsBefore, Section->GetTargetPoseData());
	if (!bReconciled)
	{
		RaiseScriptError(FunctionName, SectionHelpers::MakeRolledBackError(Transaction, Error));
		return;
	}

	const int32 FrameIndex = FrameIndices.IsEmpty() ? INDEX_NONE : FrameIndices[0];
	const TArray<FAnimGenOfflineTargetTransformKeyframe>& Keyframes = Section->GetTargetPoseData().TransformKeyframes;
	const FAnimGenOfflineTargetTransformKeyframe* Keyframe = Keyframes.FindByPredicate([FrameIndex](const FAnimGenOfflineTargetTransformKeyframe& Candidate)
		{
			return Candidate.FrameIndex == FrameIndex;
		});
	if (!Keyframe)
	{
		TArray<int32> KeyFrames;
		KeyFrames.Reserve(Keyframes.Num());
		for (const FAnimGenOfflineTargetTransformKeyframe& Candidate : Keyframes)
		{
			if (Grid.FrameNumbers.IsValidIndex(Candidate.FrameIndex))
			{
				KeyFrames.Add(TickToDisplayFrame(Context.MovieScene, Grid.FrameNumbers[Candidate.FrameIndex]));
			}
		}
		if (!bReconcileChangedTargets)
		{
			Transaction.CancelUnchanged();
		}
		RaiseScriptError(FunctionName, FString::Printf(
			TEXT("there is no target transform key at frame %d. Target transform keys exist at frames: %s. Add one with AddTargetLocationKeys or AddTargetTransformKeys first"),
			Frame, *SectionHelpers::JoinFrames(KeyFrames)));
		return;
	}

	Section->SetTargetTransformKeyframe(Keyframe->KeyTick, SectionHelpers::MakeStoredTargetTransform(Transform, Keyframe->Transform));
	SectionHelpers::NotifySectionEdited(*Context.Sequencer, *Section);
}

FString UAnimGenOfflineScriptingSubsystem::RemoveTargetKeys(UAnimGenOfflineGeneratorSection* Section, const TArray<int32>& Frames, bool bPoseTargets,
	bool bTransformTargets)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Scripting;
	const TCHAR* FunctionName = TEXT("RemoveTargetKeys");

	SectionHelpers::FSectionContext Context;
	FString Error;
	if (!SectionHelpers::OpenSection(Section, true, Context, Error) || !Section || !Context.MovieScene || !Context.Sequencer.IsValid())
	{
		RaiseScriptError(FunctionName, Error);
		return FString();
	}
	UAnimGenOfflinePoseGenerator* Generator = Section->GetPoseGenerator();
	if (!Generator)
	{
		RaiseScriptError(FunctionName, SectionHelpers::MakeNoGeneratorError());
		return FString();
	}
	if (!bPoseTargets && !bTransformTargets)
	{
		RaiseScriptError(FunctionName, TEXT("bPoseTargets and bTransformTargets are both false, so there is nothing to remove"));
		return FString();
	}

	SectionHelpers::FTargetGrid Grid;
	TArray<int32> FrameIndices;
	if (!SectionHelpers::BuildTargetGrid(*Section, *Context.MovieScene, *Generator, Grid, Error)
		|| !SectionHelpers::ResolveGridFrames(*Section, *Context.MovieScene, Grid, Frames, FrameIndices, Error))
	{
		RaiseScriptError(FunctionName, Error);
		return FString();
	}
	const TSet<int32> FrameIndexSet(FrameIndices);
	const TSet<int32>* FramesToRemove = Frames.IsEmpty() ? nullptr : &FrameIndexSet;

	SectionHelpers::FScriptingTransaction Transaction(LOCTEXT("RemoveTargetKeys", "Remove Target Keys"));
	Section->Modify();
	const bool bTargetsWereStale = !SectionHelpers::AreStoredTargetsCurrent(*Generator, Grid, Section->GetTargetPoseData());
	int32 NumRemovedKeys = 0;
	if (bPoseTargets)
	{
		TArray<FMovieSceneAudioTriggerChannel*> PoseChannels;
		SectionHelpers::GatherPoseTargetChannels(*Generator, PoseChannels);
		for (FMovieSceneAudioTriggerChannel* PoseChannel : PoseChannels)
		{
			if (PoseChannel)
			{
				NumRemovedKeys += SectionHelpers::RemoveKeysOnFrames(*PoseChannel, Grid, FramesToRemove);
			}
		}
	}
	if (bTransformTargets)
	{
		if (FMovieSceneAudioTriggerChannel* TransformChannel = Generator->GetTargetTransformChannel())
		{
			NumRemovedKeys += SectionHelpers::RemoveKeysOnFrames(*TransformChannel, Grid, FramesToRemove);
		}
	}

	// The reconcile drops the stored targets of the removed keys. When the character cannot be sampled right now
	// the stored targets of those frames are dropped here, so no stored target outlives its key.
	if (!SectionHelpers::ReconcileStoredTargets(*Context.Sequencer, *Section, *Generator, bPoseTargets, bTransformTargets, false, Error))
	{
		FAnimGenOfflineTargetPoseData Data = Section->GetTargetPoseData();
		if (bPoseTargets)
		{
			Data.PoseKeyframes.RemoveAll([FramesToRemove](const FAnimGenOfflineTargetPoseKeyframe& Keyframe)
				{
					return !FramesToRemove || FramesToRemove->Contains(Keyframe.FrameIndex);
				});
		}
		if (bTransformTargets)
		{
			Data.TransformKeyframes.RemoveAll([FramesToRemove](const FAnimGenOfflineTargetTransformKeyframe& Keyframe)
				{
					return !FramesToRemove || FramesToRemove->Contains(Keyframe.FrameIndex);
				});
		}
		Section->SetTargetPoseData(MoveTemp(Data));
	}
	if (NumRemovedKeys > 0)
	{
		SectionHelpers::NotifySectionEdited(*Context.Sequencer, *Section);
	}

	const TSharedRef<FJsonObject> Json = SectionHelpers::MakeCurrentTargetsJson(*Context.Sequencer, *Section, *Context.MovieScene, false);
	if (NumRemovedKeys == 0 && !bTargetsWereStale)
	{
		Transaction.CancelUnchanged();
	}
	Json->SetNumberField(TEXT("num_removed_keys"), NumRemovedKeys);
	return JsonToString(Json);
}

FString UAnimGenOfflineScriptingSubsystem::MoveTargetKeys(UAnimGenOfflineGeneratorSection* Section, const TArray<int32>& FromFrames,
	const TArray<int32>& ToFrames, bool bPoseTargets, bool bTransformTargets, bool bOverwrite)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Scripting;
	const TCHAR* FunctionName = TEXT("MoveTargetKeys");

	SectionHelpers::FSectionContext Context;
	FString Error;
	if (!SectionHelpers::OpenSection(Section, true, Context, Error) || !Section || !Context.MovieScene || !Context.Sequencer.IsValid())
	{
		RaiseScriptError(FunctionName, Error);
		return FString();
	}
	ISequencer& Sequencer = *Context.Sequencer;
	const UMovieScene& MovieScene = *Context.MovieScene;
	UAnimGenOfflinePoseGenerator* Generator = Section->GetPoseGenerator();
	if (!Generator)
	{
		RaiseScriptError(FunctionName, SectionHelpers::MakeNoGeneratorError());
		return FString();
	}
	if (FromFrames.IsEmpty() || FromFrames.Num() != ToFrames.Num())
	{
		RaiseScriptError(FunctionName, FString::Printf(
			TEXT("FromFrames has %d entries and ToFrames has %d. Pass one destination frame per source frame, and at least one"),
			FromFrames.Num(), ToFrames.Num()));
		return FString();
	}
	if (!bPoseTargets && !bTransformTargets)
	{
		RaiseScriptError(FunctionName, TEXT("bPoseTargets and bTransformTargets are both false, so there is nothing to move"));
		return FString();
	}

	SectionHelpers::FTargetGrid Grid;
	TArray<SectionHelpers::FTargetKeyMove> Moves;
	if (!SectionHelpers::BuildTargetGrid(*Section, MovieScene, *Generator, Grid, Error)
		|| !SectionHelpers::ResolveTargetKeyMoves(*Section, MovieScene, Grid, FromFrames, ToFrames, Moves, Error)
		|| !SectionHelpers::ValidateCaptureCharacter(Sequencer, *Section, Error))
	{
		RaiseScriptError(FunctionName, Error);
		return FString();
	}

	// Every source needs a key of a kind that is asked for. A destination that holds a key of the same kind blocks its
	// move, unless that key may be overwritten. All of this is settled before anything changes.
	TArray<FMovieSceneAudioTriggerChannel*> PoseChannels;
	if (bPoseTargets)
	{
		SectionHelpers::GatherPoseTargetChannels(*Generator, PoseChannels);
	}
	FMovieSceneAudioTriggerChannel* TransformChannel = bTransformTargets ? Generator->GetTargetTransformChannel() : nullptr;
	int32 NumUnblockedMoves = 0;
	for (SectionHelpers::FTargetKeyMove& Move : Moves)
	{
		bool bPoseDestinationKeyed = false;
		for (const FMovieSceneAudioTriggerChannel* PoseChannel : PoseChannels)
		{
			if (!PoseChannel)
			{
				continue;
			}
			Move.bHasPoseKey |= SectionHelpers::HasKeyOnFrame(*PoseChannel, Grid, Move.FromFrameIndex);
			bPoseDestinationKeyed |= SectionHelpers::HasKeyOnFrame(*PoseChannel, Grid, Move.ToFrameIndex);
		}
		bool bTransformDestinationKeyed = false;
		if (TransformChannel)
		{
			Move.bHasTransformKey = SectionHelpers::HasKeyOnFrame(*TransformChannel, Grid, Move.FromFrameIndex);
			bTransformDestinationKeyed = SectionHelpers::HasKeyOnFrame(*TransformChannel, Grid, Move.ToFrameIndex);
		}
		if (!Move.bHasPoseKey && !Move.bHasTransformKey)
		{
			TArray<int32> PoseKeyFrames;
			TArray<int32> TransformKeyFrames;
			SectionHelpers::GatherKeyDisplayFrames(PoseChannels, MovieScene, Grid, PoseKeyFrames);
			SectionHelpers::GatherKeyDisplayFrames(MakeArrayView(&TransformChannel, 1), MovieScene, Grid, TransformKeyFrames);
			RaiseScriptError(FunctionName, FString::Printf(
				TEXT("there is no target key to move at frame %d. Pose target keys exist at frames: %s. Target transform keys exist at frames: %s"),
				Move.FromFrame, *SectionHelpers::JoinFrames(PoseKeyFrames), *SectionHelpers::JoinFrames(TransformKeyFrames)));
			return FString();
		}
		Move.bBlocked = !bOverwrite && ((Move.bHasPoseKey && bPoseDestinationKeyed) || (Move.bHasTransformKey && bTransformDestinationKeyed));
		NumUnblockedMoves += Move.bBlocked ? 0 : 1;
	}

	SectionHelpers::FScriptingTransaction Transaction(LOCTEXT("MoveTargetKeys", "Move Target Keys"));
	Section->Modify();

	// The reconcile tells a moved key from a new one by the key handles it saw last, so it sees the keys once before they move.
	const bool bTargetsWereStale = !SectionHelpers::AreStoredTargetsCurrent(*Generator, Grid, Section->GetTargetPoseData());
	if (!SectionHelpers::ReconcileStoredTargets(Sequencer, *Section, *Generator, bPoseTargets, bTransformTargets, false, Error))
	{
		RaiseScriptError(FunctionName, SectionHelpers::MakeRolledBackError(Transaction, Error));
		return FString();
	}

	// The frames that pose keys leave and arrive on, and which of the destinations hold rig keys of their own before the move.
	SectionHelpers::FControlRigWriteResult RigWrite;
	RigWrite.RigKind = SectionHelpers::GetControlRigKind(Sequencer, *Section);
	const bool bHasAuthoringRig = RigWrite.RigKind == SectionHelpers::EControlRigKind::Managed
		|| RigWrite.RigKind == SectionHelpers::EControlRigKind::Adopted;
	TArray<int32> PoseSourceFrameIndices;
	TArray<int32> PoseDestinationFrameIndices;
	PoseSourceFrameIndices.Reserve(NumUnblockedMoves);
	PoseDestinationFrameIndices.Reserve(NumUnblockedMoves);
	for (const SectionHelpers::FTargetKeyMove& Move : Moves)
	{
		if (!Move.bBlocked && Move.bHasPoseKey)
		{
			PoseSourceFrameIndices.Add(Move.FromFrameIndex);
			PoseDestinationFrameIndices.Add(Move.ToFrameIndex);
		}
	}
	TSet<int32> RigKeyedDestinationsBeforeMove;
	if (bHasAuthoringRig)
	{
		SectionHelpers::GatherControlRigKeyedFrames(Sequencer, *Section, Grid, PoseDestinationFrameIndices, RigKeyedDestinationsBeforeMove);
	}

	if (NumUnblockedMoves > 0)
	{
		if (bPoseTargets)
		{
			TArray<FAnimGenOfflineKeyMove> PoseKeyMoves;
			PoseKeyMoves.Reserve(NumUnblockedMoves);
			for (const SectionHelpers::FTargetKeyMove& Move : Moves)
			{
				if (!Move.bBlocked && Move.bHasPoseKey)
				{
					PoseKeyMoves.Add(FAnimGenOfflineKeyMove{Grid.FrameNumbers[Move.FromFrameIndex], Grid.FrameNumbers[Move.ToFrameIndex]});
				}
			}
			if (bOverwrite && !PoseKeyMoves.IsEmpty())
			{
				// A destination gives up every pose target key it holds, so its frame takes the pose that arrives and keeps
				// nothing of its own. Keys that leave the frame in this same call are no part of that.
				TArray<FFrameNumber> KeyTimes;
				TArray<FKeyHandle> KeyHandles;
				TArray<FKeyHandle> HandlesToDelete;
				for (FMovieSceneAudioTriggerChannel* PoseChannel : PoseChannels)
				{
					if (!PoseChannel)
					{
						continue;
					}
					KeyTimes.Reset();
					KeyHandles.Reset();
					HandlesToDelete.Reset();
					PoseChannel->GetKeys(TRange<FFrameNumber>::All(), &KeyTimes, &KeyHandles);
					for (int32 KeyIndex = 0; KeyIndex < KeyTimes.Num() && KeyIndex < KeyHandles.Num(); ++KeyIndex)
					{
						const int32 KeyFrameIndex = Grid.FindFrameIndex(KeyTimes[KeyIndex]);
						bool bIsDestination = false;
						bool bIsSource = false;
						for (const SectionHelpers::FTargetKeyMove& Move : Moves)
						{
							if (!Move.bBlocked && Move.bHasPoseKey)
							{
								bIsDestination |= Move.ToFrameIndex == KeyFrameIndex;
								bIsSource |= Move.FromFrameIndex == KeyFrameIndex;
							}
						}
						if (bIsDestination && !bIsSource)
						{
							HandlesToDelete.Add(KeyHandles[KeyIndex]);
						}
					}
					if (!HandlesToDelete.IsEmpty())
					{
						PoseChannel->DeleteKeys(HandlesToDelete);
					}
				}
			}
			if (!PoseKeyMoves.IsEmpty())
			{
				MoveTargetPoseKeysForTicks(Sequencer, *Section, PoseKeyMoves, bOverwrite);
			}
		}
		if (TransformChannel)
		{
			// The keys keep their handles, which is how the reconcile below knows them as moved and keeps their stored transforms.
			TArray<FFrameNumber> KeyTimes;
			TArray<FKeyHandle> KeyHandles;
			TransformChannel->GetKeys(TRange<FFrameNumber>::All(), &KeyTimes, &KeyHandles);
			TArray<FKeyHandle> HandlesToMove;
			TArray<FFrameNumber> NewKeyTimes;
			TArray<FKeyHandle> HandlesToDelete;
			for (const SectionHelpers::FTargetKeyMove& Move : Moves)
			{
				if (Move.bBlocked || !Move.bHasTransformKey)
				{
					continue;
				}
				for (int32 KeyIndex = 0; KeyIndex < KeyTimes.Num() && KeyIndex < KeyHandles.Num(); ++KeyIndex)
				{
					const int32 KeyFrameIndex = Grid.FindFrameIndex(KeyTimes[KeyIndex]);
					if (KeyFrameIndex == Move.FromFrameIndex)
					{
						HandlesToMove.Add(KeyHandles[KeyIndex]);
						NewKeyTimes.Add(Grid.FrameNumbers[Move.ToFrameIndex]);
					}
					else if (KeyFrameIndex == Move.ToFrameIndex)
					{
						HandlesToDelete.Add(KeyHandles[KeyIndex]);
					}
				}
			}
			HandlesToDelete.RemoveAll([&HandlesToMove](const FKeyHandle& HandleToDelete)
				{
					return HandlesToMove.Contains(HandleToDelete);
				});
			if (!HandlesToDelete.IsEmpty())
			{
				TransformChannel->DeleteKeys(HandlesToDelete);
			}
			if (!HandlesToMove.IsEmpty())
			{
				TransformChannel->SetKeyTimes(HandlesToMove, NewKeyTimes);
			}
		}

		// The stored targets follow their keys now, inside this undo step. The rig keys of a pose follow it onto a frame without rig keys.
		if (!SectionHelpers::ReconcileStoredTargets(Sequencer, *Section, *Generator, bPoseTargets, bTransformTargets, false, Error))
		{
			RaiseScriptError(FunctionName, SectionHelpers::MakeRolledBackError(Transaction,
				FString::Printf(TEXT("the stored targets could not follow the moved keys. %s"), *Error)));
			return FString();
		}
		if (bHasAuthoringRig && !PoseDestinationFrameIndices.IsEmpty())
		{
			RigWrite = SectionHelpers::SyncControlRigWithMovedPoses(Sequencer, *Section, *Generator, Grid, PoseSourceFrameIndices,
				PoseDestinationFrameIndices, RigKeyedDestinationsBeforeMove);
		}
		SectionHelpers::NotifySectionEdited(Sequencer, *Section);
	}
	else if (!bTargetsWereStale)
	{
		Transaction.CancelUnchanged();
	}

	const TSharedRef<FJsonObject> Json = SectionHelpers::MakeCurrentTargetsJson(Sequencer, *Section, MovieScene, false);
	Json->SetArrayField(TEXT("moved"), SectionHelpers::MakeJsonKeyMoves(Moves, false));
	Json->SetArrayField(TEXT("blocked_moves"), SectionHelpers::MakeJsonKeyMoves(Moves, true));
	SectionHelpers::SetControlRigWriteFields(*Json, RigWrite);
	return JsonToString(Json);
}

FString UAnimGenOfflineScriptingSubsystem::GetTargets(UAnimGenOfflineGeneratorSection* Section, bool bIncludeBoneTransforms)
{
	using namespace UE::AnimGenOffline::Scripting;
	const TCHAR* FunctionName = TEXT("GetTargets");

	SectionHelpers::FSectionContext Context;
	FString Error;
	if (!SectionHelpers::OpenSection(Section, false, Context, Error) || !Section || !Context.MovieScene || !Context.Sequencer.IsValid())
	{
		RaiseScriptError(FunctionName, Error);
		return FString();
	}
	return JsonToString(SectionHelpers::MakeTargetsJson(*Context.Sequencer, *Section, *Context.MovieScene, bIncludeBoneTransforms));
}

FString UAnimGenOfflineScriptingSubsystem::SetTargetPoseBoneTransforms(UAnimGenOfflineGeneratorSection* Section, int32 Frame, const TArray<FName>& BoneNames,
	const TArray<FTransform>& WorldTransforms, const TArray<FName>& PinnedBoneNames)
{
	using namespace UE::AnimGenOffline::Scripting;
	const TCHAR* FunctionName = TEXT("SetTargetPoseBoneTransforms");

	if (BoneNames.IsEmpty() || BoneNames.Num() != WorldTransforms.Num())
	{
		RaiseScriptError(FunctionName, FString::Printf(TEXT("BoneNames has %d entries and WorldTransforms has %d. Pass one world transform per bone, and at least one bone"),
			BoneNames.Num(), WorldTransforms.Num()));
		return FString();
	}

	SectionHelpers::FPoseEditSession Session;
	FString Error;
	TArray<int32> BoneIndices;
	if (!SectionHelpers::BeginPoseEdit(Section, Frame, Session, Error) || !Section
		|| !SectionHelpers::ResolvePoseBones(Session.Skeleton, BoneNames, BoneIndices, Error))
	{
		RaiseScriptError(FunctionName, Error);
		return FString();
	}

	TMap<int32, SectionHelpers::FPoseEdit> Edits;
	Edits.Reserve(BoneIndices.Num() + PinnedBoneNames.Num());
	for (int32 EditIndex = 0; EditIndex < BoneIndices.Num(); ++EditIndex)
	{
		if (!SectionHelpers::IsUsableTransform(WorldTransforms[EditIndex]))
		{
			RaiseScriptError(FunctionName, FString::Printf(TEXT("the transform of bone %s is not a valid transform"), *BoneNames[EditIndex].ToString()));
			return FString();
		}
		SectionHelpers::FPoseEdit& Edit = Edits.Add(BoneIndices[EditIndex]);
		Edit.Type = SectionHelpers::EPoseEditType::Place;
		Edit.WorldTransform = FTransform(WorldTransforms[EditIndex].GetRotation().GetNormalized(), WorldTransforms[EditIndex].GetLocation());
	}
	if (!SectionHelpers::AddPinnedBones(Session.Skeleton, PinnedBoneNames, Edits, Error)
		|| !SectionHelpers::LoadPoseForEdit(*Section, LOCTEXT("SetTargetPoseBoneTransforms", "Set Target Pose Bones"), Session, Error))
	{
		RaiseScriptError(FunctionName, Error);
		return FString();
	}

	FAnimGenOfflineTargetPoseKeyframe& Keyframe = Session.Data.PoseKeyframes[Session.KeyframeIndex];
	if (!SectionHelpers::ApplyPoseEdits(Session.Skeleton, Edits, SectionHelpers::GetPoseForward(Session.Skeleton, Keyframe), Keyframe, Error))
	{
		SectionHelpers::AbandonPoseEdit(Session);
		RaiseScriptError(FunctionName, Error);
		return FString();
	}
	return SectionHelpers::MakePoseEditResult(*Section, Frame, SectionHelpers::CommitPoseEdit(*Section, Session, Session.FrameIndex));
}

FString UAnimGenOfflineScriptingSubsystem::OffsetTargetPoseBones(UAnimGenOfflineGeneratorSection* Section, int32 Frame, const TArray<FName>& BoneNames,
	const TArray<FRotator>& RotationOffsets, const TArray<FVector>& TranslationOffsets, const TArray<FName>& PinnedBoneNames,
	EAnimGenOfflineTargetSpace Space)
{
	using namespace UE::AnimGenOffline::Scripting;
	const TCHAR* FunctionName = TEXT("OffsetTargetPoseBones");

	if (BoneNames.IsEmpty() || (RotationOffsets.IsEmpty() && TranslationOffsets.IsEmpty())
		|| (!RotationOffsets.IsEmpty() && RotationOffsets.Num() != BoneNames.Num())
		|| (!TranslationOffsets.IsEmpty() && TranslationOffsets.Num() != BoneNames.Num()))
	{
		RaiseScriptError(FunctionName, FString::Printf(
			TEXT("BoneNames has %d entries, RotationOffsets %d and TranslationOffsets %d. Pass at least one bone, and for rotations and translations either one entry per bone or an empty list"),
			BoneNames.Num(), RotationOffsets.Num(), TranslationOffsets.Num()));
		return FString();
	}
	for (int32 EditIndex = 0; EditIndex < BoneNames.Num(); ++EditIndex)
	{
		const bool bUsableRotation = !RotationOffsets.IsValidIndex(EditIndex) || !RotationOffsets[EditIndex].ContainsNaN();
		const bool bUsableTranslation = !TranslationOffsets.IsValidIndex(EditIndex) || SectionHelpers::IsUsableLocation(TranslationOffsets[EditIndex]);
		if (!bUsableRotation || !bUsableTranslation)
		{
			RaiseScriptError(FunctionName, FString::Printf(TEXT("the offset of bone %s is not a valid number"), *BoneNames[EditIndex].ToString()));
			return FString();
		}
	}

	SectionHelpers::FPoseEditSession Session;
	FString Error;
	TArray<int32> BoneIndices;
	TArray<int32> PinnedBoneIndices;
	if (!SectionHelpers::BeginPoseEdit(Section, Frame, Session, Error) || !Section
		|| !SectionHelpers::ResolvePoseBones(Session.Skeleton, BoneNames, BoneIndices, Error)
		|| !SectionHelpers::ResolvePoseBones(Session.Skeleton, PinnedBoneNames, PinnedBoneIndices, Error)
		|| !SectionHelpers::LoadPoseForEdit(*Section, LOCTEXT("OffsetTargetPoseBones", "Offset Target Pose Bones"), Session, Error))
	{
		RaiseScriptError(FunctionName, Error);
		return FString();
	}

	FAnimGenOfflineTargetPoseKeyframe& Keyframe = Session.Data.PoseKeyframes[Session.KeyframeIndex];
	const FVector CharacterForward = SectionHelpers::GetPoseForward(Session.Skeleton, Keyframe);
	const FQuat SpaceRotation = Space == EAnimGenOfflineTargetSpace::Character ? SectionHelpers::MakeCharacterRotation(CharacterForward) : FQuat::Identity;
	const bool bBoneSpace = Space == EAnimGenOfflineTargetSpace::Bone;

	TMap<int32, SectionHelpers::FPoseEdit> Edits;
	Edits.Reserve(BoneIndices.Num() + PinnedBoneNames.Num());
	for (int32 EditIndex = 0; EditIndex < BoneIndices.Num(); ++EditIndex)
	{
		const FQuat Rotation = RotationOffsets.IsValidIndex(EditIndex) ? RotationOffsets[EditIndex].Quaternion() : FQuat::Identity;
		const FVector Translation = TranslationOffsets.IsValidIndex(EditIndex) ? TranslationOffsets[EditIndex] : FVector::ZeroVector;
		SectionHelpers::FPoseEdit& Edit = Edits.Add(BoneIndices[EditIndex]);
		Edit.Type = SectionHelpers::EPoseEditType::Offset;
		Edit.bBoneSpace = bBoneSpace;
		Edit.Rotation = bBoneSpace ? Rotation : SpaceRotation * Rotation * SpaceRotation.Inverse();
		Edit.Translation = bBoneSpace ? Translation : SpaceRotation.RotateVector(Translation);
	}
	if (!SectionHelpers::AddPinnedBones(Session.Skeleton, PinnedBoneNames, Edits, Error)
		|| !SectionHelpers::ApplyPoseEdits(Session.Skeleton, Edits, CharacterForward, Keyframe, Error))
	{
		SectionHelpers::AbandonPoseEdit(Session);
		RaiseScriptError(FunctionName, Error);
		return FString();
	}
	return SectionHelpers::MakePoseEditResult(*Section, Frame, SectionHelpers::CommitPoseEdit(*Section, Session, Session.FrameIndex));
}

FString UAnimGenOfflineScriptingSubsystem::AimTargetPoseBones(UAnimGenOfflineGeneratorSection* Section, int32 Frame, const TArray<FName>& BoneNames,
	const TArray<FVector>& Directions, const TArray<FName>& PinnedBoneNames, EAnimGenOfflineTargetSpace Space)
{
	using namespace UE::AnimGenOffline::Scripting;
	const TCHAR* FunctionName = TEXT("AimTargetPoseBones");

	if (BoneNames.IsEmpty() || BoneNames.Num() != Directions.Num())
	{
		RaiseScriptError(FunctionName, FString::Printf(TEXT("BoneNames has %d entries and Directions has %d. Pass one direction per bone, and at least one bone"),
			BoneNames.Num(), Directions.Num()));
		return FString();
	}
	if (Space == EAnimGenOfflineTargetSpace::Bone)
	{
		RaiseScriptError(FunctionName, TEXT("Space must be Character or World, a direction in bone space has no meaning here"));
		return FString();
	}
	for (int32 EditIndex = 0; EditIndex < BoneNames.Num(); ++EditIndex)
	{
		if (Directions[EditIndex].ContainsNaN() || Directions[EditIndex].GetSafeNormal().IsNearlyZero())
		{
			RaiseScriptError(FunctionName, FString::Printf(TEXT("the direction of bone %s has no length. Pass a vector such as (1,0,0)"), *BoneNames[EditIndex].ToString()));
			return FString();
		}
	}

	SectionHelpers::FPoseEditSession Session;
	FString Error;
	TArray<int32> BoneIndices;
	if (!SectionHelpers::BeginPoseEdit(Section, Frame, Session, Error) || !Section
		|| !SectionHelpers::ResolvePoseBones(Session.Skeleton, BoneNames, BoneIndices, Error))
	{
		RaiseScriptError(FunctionName, Error);
		return FString();
	}
	for (const int32 BoneIndex : BoneIndices)
	{
		if (!Session.Skeleton.MainChildIndices.IsValidIndex(BoneIndex) || Session.Skeleton.MainChildIndices[BoneIndex] == INDEX_NONE)
		{
			RaiseScriptError(FunctionName, FString::Printf(TEXT("the bone %s has no child bone, so it does not point anywhere. Aim its parent, or rotate it with OffsetTargetPoseBones"),
				*Session.Skeleton.BoneNames[BoneIndex].ToString()));
			return FString();
		}
	}
	if (!SectionHelpers::LoadPoseForEdit(*Section, LOCTEXT("AimTargetPoseBones", "Aim Target Pose Bones"), Session, Error))
	{
		RaiseScriptError(FunctionName, Error);
		return FString();
	}

	FAnimGenOfflineTargetPoseKeyframe& Keyframe = Session.Data.PoseKeyframes[Session.KeyframeIndex];
	const FVector CharacterForward = SectionHelpers::GetPoseForward(Session.Skeleton, Keyframe);
	const FQuat CharacterRotation = SectionHelpers::MakeCharacterRotation(CharacterForward);
	const bool bCharacterSpace = Space == EAnimGenOfflineTargetSpace::Character;
	const FQuat SpaceRotation = bCharacterSpace ? CharacterRotation : FQuat::Identity;

	// A character space direction along the world facing of a character that does not face world X was most likely meant in world space.
	constexpr double SameDirectionCosine = 0.985;
	const bool bFacesWorldForward = FVector::DotProduct(CharacterForward, FVector::ForwardVector) >= SameDirectionCosine;
	TMap<int32, SectionHelpers::FPoseEdit> Edits;
	Edits.Reserve(BoneIndices.Num() + PinnedBoneNames.Num());
	TArray<TSharedPtr<FJsonValue>> AimedValues;
	AimedValues.Reserve(BoneIndices.Num());
	TArray<TSharedPtr<FJsonValue>> DirectionWarningValues;
	for (int32 EditIndex = 0; EditIndex < BoneIndices.Num(); ++EditIndex)
	{
		const FVector RequestedDirection = Directions[EditIndex].GetSafeNormal();
		const FVector WorldDirection = SpaceRotation.RotateVector(RequestedDirection).GetSafeNormal();
		const FVector CharacterDirection = CharacterRotation.UnrotateVector(WorldDirection);
		SectionHelpers::FPoseEdit& Edit = Edits.Add(BoneIndices[EditIndex]);
		Edit.Type = SectionHelpers::EPoseEditType::Aim;
		Edit.Direction = WorldDirection;

		const FString BoneName = Session.Skeleton.BoneNames[BoneIndices[EditIndex]].ToString();
		const TSharedRef<FJsonObject> AimedJson = MakeShared<FJsonObject>();
		AimedJson->SetStringField(TEXT("bone"), BoneName);
		AimedJson->SetObjectField(TEXT("requested_direction"), MakeJsonVector(Directions[EditIndex]));
		AimedJson->SetObjectField(TEXT("character_direction"), MakeJsonVector(CharacterDirection));
		AimedJson->SetObjectField(TEXT("world_direction"), MakeJsonVector(WorldDirection));
		AimedValues.Add(MakeShared<FJsonValueObject>(AimedJson));
		if (bCharacterSpace && !bFacesWorldForward && FVector::DotProduct(RequestedDirection, CharacterForward) >= SameDirectionCosine)
		{
			const TSharedRef<FJsonObject> WarningJson = MakeShared<FJsonObject>();
			WarningJson->SetStringField(TEXT("code"), TEXT("AnimGenOffline.DirectionLooksLikeWorldSpace"));
			WarningJson->SetStringField(TEXT("bone"), BoneName);
			WarningJson->SetStringField(TEXT("message"), FString::Printf(
				TEXT("The direction (%.2f, %.2f, %.2f) of bone %s is read in Character space, where +X is forward, +Y right and +Z up of the character. The same vector is the world direction the character faces. If you meant forward, pass (1, 0, 0), or pass Space World for world directions. If you meant this direction relative to the character, ignore this warning."),
				RequestedDirection.X, RequestedDirection.Y, RequestedDirection.Z, *BoneName));
			DirectionWarningValues.Add(MakeShared<FJsonValueObject>(WarningJson));
		}
	}
	if (!SectionHelpers::AddPinnedBones(Session.Skeleton, PinnedBoneNames, Edits, Error)
		|| !SectionHelpers::ApplyPoseEdits(Session.Skeleton, Edits, CharacterForward, Keyframe, Error))
	{
		SectionHelpers::AbandonPoseEdit(Session);
		RaiseScriptError(FunctionName, Error);
		return FString();
	}
	const TSharedRef<FJsonObject> Json = SectionHelpers::MakePoseEditResultJson(*Section, Frame,
		SectionHelpers::CommitPoseEdit(*Section, Session, Session.FrameIndex));
	Json->SetStringField(TEXT("space"), bCharacterSpace ? TEXT("Character") : TEXT("World"));
	Json->SetObjectField(TEXT("character_forward"), MakeJsonVector(CharacterForward));
	Json->SetArrayField(TEXT("aimed"), AimedValues);
	Json->SetArrayField(TEXT("direction_warnings"), DirectionWarningValues);
	return JsonToString(Json);
}

FString UAnimGenOfflineScriptingSubsystem::CopyTargetPose(UAnimGenOfflineGeneratorSection* Section, int32 SourceFrame, int32 DestinationFrame,
	bool bFollowCharacter, FVector CharacterSpaceOffset)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Scripting;
	const TCHAR* FunctionName = TEXT("CopyTargetPose");

	SectionHelpers::FPoseEditSession Session;
	FString Error;
	TArray<int32> DestinationFrameIndices;
	if (!SectionHelpers::BeginPoseEdit(Section, SourceFrame, Session, Error) || !Section || !Session.Generator || !Session.Context.MovieScene
		|| !Session.Context.Sequencer.IsValid()
		|| !SectionHelpers::ResolveGridFrames(*Section, *Session.Context.MovieScene, Session.Grid, MakeArrayView(&DestinationFrame, 1), DestinationFrameIndices, Error))
	{
		RaiseScriptError(FunctionName, Error);
		return FString();
	}
	ISequencer& Sequencer = *Session.Context.Sequencer;
	const int32 DestinationFrameIndex = DestinationFrameIndices.IsEmpty() ? INDEX_NONE : DestinationFrameIndices[0];
	if (DestinationFrameIndex == Session.FrameIndex)
	{
		RaiseScriptError(FunctionName, TEXT("SourceFrame and DestinationFrame are the same frame of the generator"));
		return FString();
	}
	if (!SectionHelpers::IsUsableLocation(CharacterSpaceOffset))
	{
		RaiseScriptError(FunctionName, TEXT("CharacterSpaceOffset is not a valid vector"));
		return FString();
	}
	if (!SectionHelpers::LoadPoseForEdit(*Section, LOCTEXT("CopyTargetPose", "Copy Target Pose"), Session, Error))
	{
		RaiseScriptError(FunctionName, Error);
		return FString();
	}
	const FAnimGenOfflineTargetPoseKeyframe SourceKeyframe = Session.Data.PoseKeyframes[Session.KeyframeIndex];

	// A missing destination gets keys on the channels that key the source, so it constrains the same things.
	SectionHelpers::FControlRigPinResult Pin;
	if (SectionHelpers::FindPoseKeyframeIndex(Session.Data, DestinationFrameIndex) == INDEX_NONE)
	{
		TArray<FMovieSceneAudioTriggerChannel*> PoseChannels;
		SectionHelpers::GatherPoseTargetChannels(*Session.Generator, PoseChannels);
		TArray<SectionHelpers::FAddedKey> AddedKeys;
		for (FMovieSceneAudioTriggerChannel* PoseChannel : PoseChannels)
		{
			if (PoseChannel && SectionHelpers::HasKeyOnFrame(*PoseChannel, Session.Grid, SourceKeyframe.FrameIndex))
			{
				SectionHelpers::AddKeysOnFrames(*PoseChannel, Session.Grid, DestinationFrameIndices, AddedKeys);
			}
		}
		Pin = SectionHelpers::PinControlRigForNewKeys(Sequencer, *Section, AddedKeys);
		if (!SectionHelpers::ReconcileStoredTargets(Sequencer, *Section, *Session.Generator, true, false, false, Error))
		{
			// The rig keys that pinned the new keys are taken back with the rest of the call.
			SectionHelpers::RemoveAddedKeys(AddedKeys);
			RaiseScriptError(FunctionName, Session.Transaction.IsSet() ? SectionHelpers::MakeRolledBackError(*Session.Transaction, Error) : Error);
			return FString();
		}
		Session.bReconcileChangedTargets = true;
		Session.Data = Section->GetTargetPoseData();
	}

	const int32 DestinationKeyframeIndex = SectionHelpers::FindPoseKeyframeIndex(Session.Data, DestinationFrameIndex);
	if (!Session.Data.PoseKeyframes.IsValidIndex(DestinationKeyframeIndex)
		|| !SectionHelpers::IsKeyframeOnSkeleton(Session.Data, Session.Data.PoseKeyframes[DestinationKeyframeIndex], Session.Skeleton))
	{
		SectionHelpers::AbandonPoseEdit(Session);
		RaiseScriptError(FunctionName, FString::Printf(TEXT("no target pose could be stored at frame %d"), DestinationFrame));
		return FString();
	}

	// The pose keeps its placement relative to the character by moving it from the character frame of the source
	// key to the one of the destination key. The anchors themselves stay as captured.
	FAnimGenOfflineTargetPoseKeyframe& DestinationKeyframe = Session.Data.PoseKeyframes[DestinationKeyframeIndex];
	const bool bHasBothAnchors = SourceKeyframe.bHasActorTransform && DestinationKeyframe.bHasActorTransform;
	const FTransform CharacterDelta = bFollowCharacter && bHasBothAnchors
		? SourceKeyframe.ActorTransform.Inverse() * DestinationKeyframe.ActorTransform
		: FTransform::Identity;
	const FQuat DeltaRotation = CharacterDelta.GetRotation();
	const FVector CopiedForward = DeltaRotation.RotateVector(SectionHelpers::GetPoseForward(Session.Skeleton, SourceKeyframe)).GetSafeNormal2D();
	const FVector WorldOffset = SectionHelpers::MakeCharacterRotation(CopiedForward.IsNearlyZero() ? FVector::ForwardVector : CopiedForward)
		.RotateVector(CharacterSpaceOffset);
	const int32 NumBones = SourceKeyframe.BonePositions.Num();
	for (int32 BoneIndex = 0; BoneIndex < NumBones; ++BoneIndex)
	{
		DestinationKeyframe.BonePositions[BoneIndex] = FVector3f(CharacterDelta.TransformPosition(FVector(SourceKeyframe.BonePositions[BoneIndex])) + WorldOffset);
		DestinationKeyframe.BoneRotations[BoneIndex] = FQuat4f((DeltaRotation * FQuat(SourceKeyframe.BoneRotations[BoneIndex])).GetNormalized());
	}
	const SectionHelpers::FControlRigWriteResult RigWrite = SectionHelpers::CommitPoseEdit(*Section, Session, DestinationFrameIndex);
	const TSharedRef<FJsonObject> Json = SectionHelpers::MakeCurrentTargetsJson(Sequencer, *Section, *Session.Context.MovieScene, false);
	SectionHelpers::SetControlRigWriteFields(*Json, RigWrite);
	Json->SetBoolField(TEXT("control_rig_pinned"), Pin.bPinned);
	return JsonToString(Json);
}

FString UAnimGenOfflineScriptingSubsystem::ApplyTargetPoseToControlRig(UAnimGenOfflineGeneratorSection* Section, const TArray<int32>& Frames)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Scripting;
	const TCHAR* FunctionName = TEXT("ApplyTargetPoseToControlRig");

	SectionHelpers::FSectionContext Context;
	FString Error;
	if (!SectionHelpers::OpenSection(Section, true, Context, Error) || !Section || !Context.MovieScene || !Context.Sequencer.IsValid())
	{
		RaiseScriptError(FunctionName, Error);
		return FString();
	}
	ISequencer& Sequencer = *Context.Sequencer;
	const UMovieScene& MovieScene = *Context.MovieScene;
	UAnimGenOfflinePoseGenerator* Generator = Section->GetPoseGenerator();
	if (!Generator || !Generator->GetSupportsTargetPoses())
	{
		RaiseScriptError(FunctionName, Generator
			? FString::Printf(TEXT("the pose generator %s does not support target poses"), *Generator->GetClass()->GetName())
			: SectionHelpers::MakeNoGeneratorError());
		return FString();
	}

	SectionHelpers::FTargetGrid Grid;
	TArray<int32> FrameIndices;
	if (!SectionHelpers::BuildTargetGrid(*Section, MovieScene, *Generator, Grid, Error)
		|| !SectionHelpers::ResolveGridFrames(*Section, MovieScene, Grid, Frames, FrameIndices, Error)
		|| !SectionHelpers::ValidateCaptureCharacter(Sequencer, *Section, Error))
	{
		RaiseScriptError(FunctionName, Error);
		return FString();
	}

	if (SectionHelpers::GetControlRigKind(Sequencer, *Section) == SectionHelpers::EControlRigKind::None)
	{
		RaiseScriptError(FunctionName,
			TEXT("the character has no Control Rig to write the stored target poses to. Call SetupControlRig on the section first"));
		return FString();
	}

	// Keys that were added or moved outside these functions get their stored pose first, inside the undo step of this call,
	// so the rig is keyed with the poses of the frames the keys sit on now.
	SectionHelpers::FScriptingTransaction Transaction(LOCTEXT("ApplyTargetPoseToControlRig", "Apply Target Pose To Control Rig"));
	const bool bTargetsWereStale = !SectionHelpers::AreStoredTargetsCurrent(*Generator, Grid, Section->GetTargetPoseData());
	if (bTargetsWereStale)
	{
		Section->Modify();
		if (!SectionHelpers::ReconcileStoredTargets(Sequencer, *Section, *Generator, true, false, false, Error))
		{
			RaiseScriptError(FunctionName, SectionHelpers::MakeRolledBackError(Transaction, Error));
			return FString();
		}
	}

	// Empty Frames means every stored target pose. A frame that is named must have one.
	const FAnimGenOfflineTargetPoseData& Data = Section->GetTargetPoseData();
	TArray<int32> StoredKeyFrames;
	SectionHelpers::GatherPoseKeyFrames(MovieScene, Grid, Data, StoredKeyFrames);
	if (Frames.IsEmpty())
	{
		FrameIndices.Reserve(Data.PoseKeyframes.Num());
		for (const FAnimGenOfflineTargetPoseKeyframe& Keyframe : Data.PoseKeyframes)
		{
			if (Grid.FrameNumbers.IsValidIndex(Keyframe.FrameIndex))
			{
				FrameIndices.AddUnique(Keyframe.FrameIndex);
			}
		}
	}
	for (const int32 FrameIndex : FrameIndices)
	{
		if (SectionHelpers::FindPoseKeyframeIndex(Data, FrameIndex) == INDEX_NONE)
		{
			if (!bTargetsWereStale)
			{
				Transaction.CancelUnchanged();
			}
			RaiseScriptError(FunctionName, FString::Printf(
				TEXT("there is no stored target pose at frame %d. Stored target poses exist at frames: %s. Add one with AddTargetPoseKeys or AddEffectorTargetKeys first"),
				TickToDisplayFrame(&MovieScene, Grid.FrameNumbers[FrameIndex]), *SectionHelpers::JoinFrames(StoredKeyFrames)));
			return FString();
		}
	}
	if (FrameIndices.IsEmpty())
	{
		if (!bTargetsWereStale)
		{
			Transaction.CancelUnchanged();
		}
		RaiseScriptError(FunctionName, TEXT("the section has no stored target pose to write. Add one with AddTargetPoseKeys or AddEffectorTargetKeys first"));
		return FString();
	}

	SectionHelpers::FControlRigWriteResult RigWrite;
	{
		// The rig keys mirror stored data, which is no change of a generation input, so the animation stays up to date.
		const FScopedAutoGenerateSuppression AutoGenerateSuppression;
		RigWrite = SectionHelpers::WriteStoredPosesToControlRig(Sequencer, *Section, Grid, FrameIndices, true);
	}
	if (!RigWrite.bKeyed)
	{
		if (RigWrite.bKeyedSomeLayeredFrames)
		{
			RaiseScriptError(FunctionName, SectionHelpers::MakeRolledBackError(Transaction, RigWrite.Warning));
			return FString();
		}
		if (!bTargetsWereStale)
		{
			Transaction.CancelUnchanged();
		}
		RaiseScriptError(FunctionName, RigWrite.Warning);
		return FString();
	}

	TArray<TSharedPtr<FJsonValue>> FrameValues;
	FrameValues.Reserve(FrameIndices.Num());
	for (int32 WrittenIndex = 0; WrittenIndex < FrameIndices.Num(); ++WrittenIndex)
	{
		const TSharedRef<FJsonObject> FrameJson = MakeShared<FJsonObject>();
		FrameJson->SetNumberField(TEXT("frame"), TickToDisplayFrame(&MovieScene, Grid.FrameNumbers[FrameIndices[WrittenIndex]]));
		if (RigWrite.MaxPositionErrors.IsValidIndex(WrittenIndex))
		{
			FrameJson->SetNumberField(TEXT("max_position_error"), RigWrite.MaxPositionErrors[WrittenIndex]);
		}
		FrameValues.Add(MakeShared<FJsonValueObject>(FrameJson));
	}
	const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
	Json->SetStringField(TEXT("section"), Section->GetPathName());
	SectionHelpers::SetControlRigWriteFields(*Json, RigWrite);
	Json->SetArrayField(TEXT("frames"), FrameValues);
	return JsonToString(Json);
}

FString UAnimGenOfflineScriptingSubsystem::AddKeysFromGeneratedPose(UAnimGenOfflineGeneratorSection* Section, const TArray<int32>& Frames)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Scripting;
	const TCHAR* FunctionName = TEXT("AddKeysFromGeneratedPose");

	SectionHelpers::FSectionContext Context;
	FString Error;
	if (!SectionHelpers::OpenSection(Section, true, Context, Error) || !Section || !Context.MovieScene || !Context.Sequencer.IsValid())
	{
		RaiseScriptError(FunctionName, Error);
		return FString();
	}
	ISequencer& Sequencer = *Context.Sequencer;
	UAnimGenOfflinePoseGenerator* Generator = Section->GetPoseGenerator();
	FMovieSceneAudioTriggerChannel* PoseChannel = Generator && Generator->GetSupportsTargetPoses() ? Generator->GetTargetPoseChannel() : nullptr;
	if (!Generator || !PoseChannel)
	{
		RaiseScriptError(FunctionName, Generator
			? FString::Printf(TEXT("the pose generator %s does not support target poses"), *Generator->GetClass()->GetName())
			: SectionHelpers::MakeNoGeneratorError());
		return FString();
	}
	if (!SectionHelpers::HasGeneratedAnimation(*Section))
	{
		RaiseScriptError(FunctionName, MakeNoGeneratedAnimationError());
		return FString();
	}
	if (Frames.IsEmpty())
	{
		RaiseScriptError(FunctionName, TEXT("Frames is empty. Pass the display rate frames to capture"));
		return FString();
	}

	SectionHelpers::FTargetGrid Grid;
	TArray<int32> FrameIndices;
	if (!SectionHelpers::BuildTargetGrid(*Section, *Context.MovieScene, *Generator, Grid, Error)
		|| !SectionHelpers::ResolveGridFrames(*Section, *Context.MovieScene, Grid, Frames, FrameIndices, Error))
	{
		RaiseScriptError(FunctionName, Error);
		return FString();
	}
	TArray<FFrameNumber> GridTicks;
	GridTicks.Reserve(FrameIndices.Num());
	for (const int32 FrameIndex : FrameIndices)
	{
		GridTicks.Add(Grid.FrameNumbers[FrameIndex]);
	}

	if (!SectionHelpers::ValidateCaptureCharacter(Sequencer, *Section, Error))
	{
		RaiseScriptError(FunctionName, Error);
		return FString();
	}

	// The keys go on the pose target channels that Auto Key Channels turns on, as with the capture button. When none is
	// turned on the full body channel is keyed, so the call always stores a target.
	TArray<FMovieSceneAudioTriggerChannel*> KeyedChannels;
	TArray<FName> KeyedChannelIds;
	const bool bFullBodyFallback = !SectionHelpers::GatherAutoKeyChannels(*Section, *Generator, KeyedChannels, KeyedChannelIds);

	SectionHelpers::FScriptingTransaction Transaction(LOCTEXT("AddKeysFromGeneratedPose", "Add Keys From Generated Pose"));
	Section->Modify();

	// A character with an authoring Control Rig goes through the capture button at each frame, which keys the rig with
	// the generated pose. Without a usable rig only the target pose is captured.
	bool bControlRigKeyed = false;
	if (FAnimGenOfflineControlRigAuthoring::FindAvailableTrack(Sequencer, Section->GetBindingGuid()))
	{
		const FFrameTime OriginalTime = Sequencer.GetLocalTime().Time;
		bControlRigKeyed = true;
		for (const FFrameNumber GridTick : GridTicks)
		{
			Sequencer.SetLocalTimeDirectly(GridTick);
			FText CaptureError;
			if (!FAnimGenOfflineControlRigAuthoring::AddKeyFromGeneratedPose(Sequencer, *Section, CaptureError))
			{
				bControlRigKeyed = false;
				break;
			}
		}
		Sequencer.SetLocalTimeDirectly(OriginalTime);
	}

	// Every frame ends up with keys on those channels, and its stored pose is captured again from the generated animation.
	TArray<SectionHelpers::FAddedKey> AddedKeys;
	for (FMovieSceneAudioTriggerChannel* KeyedChannel : KeyedChannels)
	{
		if (KeyedChannel)
		{
			SectionHelpers::AddKeysOnFrames(*KeyedChannel, Grid, FrameIndices, AddedKeys);
		}
	}
	if (!SectionHelpers::CaptureGeneratedPoses(Sequencer, *Section, *Generator, Grid, FrameIndices, Error))
	{
		// A failed capture leaves nothing behind. The undo step of the call is taken back with all it holds. A transaction of
		// the caller cannot be taken back here, so there the keys and the pending captures of this call are removed.
		SectionHelpers::RemoveAddedKeys(AddedKeys);
		if (!Section->GetTargetPoseData().PendingRecaptureTicks.IsEmpty())
		{
			FAnimGenOfflineTargetPoseData Data = Section->GetTargetPoseData();
			Data.PendingRecaptureTicks.Reset();
			Section->SetTargetPoseData(MoveTemp(Data));
		}
		RaiseScriptError(FunctionName, SectionHelpers::MakeRolledBackError(Transaction, Error));
		return FString();
	}

	// When the capture button could not key the rig at every frame, the stored poses are written to its keys instead.
	SectionHelpers::FControlRigWriteResult RigWrite;
	RigWrite.RigKind = SectionHelpers::GetControlRigKind(Sequencer, *Section);
	if (bControlRigKeyed)
	{
		RigWrite.bKeyed = true;
	}
	else if (RigWrite.RigKind == SectionHelpers::EControlRigKind::Managed || RigWrite.RigKind == SectionHelpers::EControlRigKind::Adopted)
	{
		RigWrite = SectionHelpers::WriteStoredPosesToControlRig(Sequencer, *Section, Grid, FrameIndices, false);
	}

	SectionHelpers::NotifySectionEdited(Sequencer, *Section);
	const TSharedRef<FJsonObject> Json = SectionHelpers::MakeCurrentTargetsJson(Sequencer, *Section, *Context.MovieScene, false);
	SectionHelpers::SetControlRigWriteFields(*Json, RigWrite);
	TArray<TSharedPtr<FJsonValue>> KeyedChannelValues;
	KeyedChannelValues.Reserve(KeyedChannelIds.Num());
	for (const FName& KeyedChannelId : KeyedChannelIds)
	{
		KeyedChannelValues.Add(MakeShared<FJsonValueString>(KeyedChannelId.ToString()));
	}
	Json->SetArrayField(TEXT("keyed_channels"), KeyedChannelValues);
	Json->SetBoolField(TEXT("full_body_fallback"), bFullBodyFallback);
	return JsonToString(Json);
}

#undef LOCTEXT_NAMESPACE
