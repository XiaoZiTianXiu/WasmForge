// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineFootContactCalibration.h"

#include "AnimGenOfflineFootContactData.h"
#include "Animation/AnimData/IAnimationDataModel.h"
#include "Animation/AnimSequence.h"
#include "Engine/SkeletalMesh.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "ReferenceSkeleton.h"

namespace UE::AnimGenOffline
{
	void CaptureFootContactDirections(
		const USkeletalMesh& Mesh,
		const UAnimSequence& Animation,
		TConstArrayView<FName> ContactBoneNames,
		TConstArrayView<FTransform> Trajectory,
		FAnimGenOfflineFootContactDebugData& ContactData)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(AnimGenOffline_CaptureFootContactDirections);
		ContactData.ResetWorldDirections();
		const int32 NumFrames = ContactData.GetNumFrames();
		const IAnimationDataModel* Model = Animation.GetDataModel();
		if (Model == nullptr)
		{
			return;
		}
		if (!ContactData.IsValid() || ContactBoneNames.Num() != ContactData.GetNumContactPoints() ||
			Trajectory.Num() < NumFrames || Model->GetNumberOfKeys() < NumFrames ||
			Model->GetFrameRate() != ContactData.GetFrameRate())
		{
			return;
		}

		const FReferenceSkeleton& ReferenceSkeleton = Mesh.GetRefSkeleton();
		TArray<TArray<int32>> BoneChains;
		BoneChains.SetNum(ContactBoneNames.Num());
		TArray<TArray<FTransform>> BoneTracks;
		BoneTracks.SetNum(ReferenceSkeleton.GetNum());
		TArray<int32> RearPairCounts;
		RearPairCounts.Init(0, ContactBoneNames.Num());
		for (int32 PairIndex = 0; PairIndex < ContactData.GetNumFootPairs(); ++PairIndex)
		{
			const FAnimGenOfflineFootContactPair& Pair = ContactData.GetFootPair(PairIndex);
			if (!ContactBoneNames.IsValidIndex(Pair.RearPointIndex) || !ContactBoneNames.IsValidIndex(Pair.FrontPointIndex))
			{
				continue;
			}
			++RearPairCounts[Pair.RearPointIndex];
			for (const int32 PointIndex : {Pair.RearPointIndex, Pair.FrontPointIndex})
			{
				TArray<int32>& BoneChain = BoneChains[PointIndex];
				if (!BoneChain.IsEmpty())
				{
					continue;
				}
				int32 BoneIndex = ReferenceSkeleton.FindBoneIndex(ContactBoneNames[PointIndex]);
				if (BoneIndex == INDEX_NONE)
				{
					continue;
				}
				BoneChain.Reserve(ReferenceSkeleton.GetDepthBetweenBones(BoneIndex, 0) + 1);
				while (BoneIndex != INDEX_NONE)
				{
					BoneChain.Add(BoneIndex);
					TArray<FTransform>& BoneTransforms = BoneTracks[BoneIndex];
					if (BoneTransforms.IsEmpty())
					{
						const FName BoneName = ReferenceSkeleton.GetBoneName(BoneIndex);
						BoneTransforms.Reserve(NumFrames);
						if (Model->IsValidBoneTrackName(BoneName))
						{
							Model->GetBoneTrackTransforms(BoneName, BoneTransforms);
						}
						if (BoneTransforms.Num() < NumFrames)
						{
							BoneTransforms.Init(ReferenceSkeleton.GetRefBonePose()[BoneIndex], NumFrames);
						}
					}
					BoneIndex = ReferenceSkeleton.GetParentIndex(BoneIndex);
				}
			}
		}

		TArray<FVector> WorldDirections;
		WorldDirections.SetNumUninitialized(NumFrames);
		for (int32 PairIndex = 0; PairIndex < ContactData.GetNumFootPairs(); ++PairIndex)
		{
			const FAnimGenOfflineFootContactPair& Pair = ContactData.GetFootPair(PairIndex);
			if (!BoneChains.IsValidIndex(Pair.RearPointIndex) || !BoneChains.IsValidIndex(Pair.FrontPointIndex) ||
				RearPairCounts[Pair.RearPointIndex] != 1)
			{
				continue;
			}
			const TArray<int32>& RearChain = BoneChains[Pair.RearPointIndex];
			const TArray<int32>& FrontChain = BoneChains[Pair.FrontPointIndex];
			if (RearChain.IsEmpty() || FrontChain.IsEmpty())
			{
				continue;
			}
			for (int32 FrameIndex = 0; FrameIndex < NumFrames; ++FrameIndex)
			{
				FTransform RearTransform = FTransform::Identity;
				FTransform FrontTransform = FTransform::Identity;
				for (int32 ChainIndex = RearChain.Num() - 1; ChainIndex >= 0; --ChainIndex)
				{
					RearTransform = BoneTracks[RearChain[ChainIndex]][FrameIndex] * RearTransform;
				}
				for (int32 ChainIndex = FrontChain.Num() - 1; ChainIndex >= 0; --ChainIndex)
				{
					FrontTransform = BoneTracks[FrontChain[ChainIndex]][FrameIndex] * FrontTransform;
				}
				WorldDirections[FrameIndex] = Trajectory[FrameIndex].TransformVector(
					FrontTransform.GetLocation() - RearTransform.GetLocation()).GetSafeNormal();
			}
			ContactData.SetWorldDirections(Pair.RearPointIndex, WorldDirections);
		}
	}

	bool TryGetFootContactRotation(const FVector& WorldForward, FRotator& OutRotation)
	{
		OutRotation = FRotator::ZeroRotator;
		if (WorldForward.ContainsNaN() || WorldForward.SizeSquared2D() <= UE_DOUBLE_SMALL_NUMBER ||
			WorldForward.SizeSquared2D() < 0.01 * WorldForward.SizeSquared())
		{
			return false;
		}
		OutRotation.Yaw = FMath::RadiansToDegrees(FMath::Atan2(WorldForward.Y, WorldForward.X));
		return true;
	}
}
