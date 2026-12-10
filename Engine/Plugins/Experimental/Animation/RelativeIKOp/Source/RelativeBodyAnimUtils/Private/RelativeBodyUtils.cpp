// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RelativeBodyUtils.h"

#include "Engine/SkeletalMesh.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "PhysicsEngine/SkeletalBodySetup.h"
#include "Rendering/SkeletalMeshRenderData.h"

FName FRelativeBodyAnimUtils::FindParentBodyBoneName(const FName BoneName, const FReferenceSkeleton& RefSkeleton, const UPhysicsAsset* PhysicsAsset)
{
	if (!PhysicsAsset)
	{
		return NAME_None;
	}
	
	const int32 StartBoneIndex = RefSkeleton.FindBoneIndex(BoneName);
	if (StartBoneIndex == INDEX_NONE)
	{
		return NAME_None;
	}
	
	const int32 ParentBodyIndex = PhysicsAsset->FindParentBodyIndex(RefSkeleton, StartBoneIndex);
    if (!PhysicsAsset->SkeletalBodySetups.IsValidIndex(ParentBodyIndex) || !PhysicsAsset->SkeletalBodySetups[ParentBodyIndex])
    {
    	return NAME_None;
    }

	return PhysicsAsset->SkeletalBodySetups[ParentBodyIndex]->BoneName;;
}

void FRelativeBodyAnimUtils::GetRefGlobalPos(TArray<FTransform>& GlobalRefPose, const FReferenceSkeleton& RefSkeleton)
{
	// record the name of the retarget pose (prevents re-initialization if profile swaps it)
	TArray<FTransform> RetargetLocalPose = RefSkeleton.GetRefBonePose();
	GlobalRefPose = RetargetLocalPose;

	int32 NumBones = RefSkeleton.GetNum();

	// convert to global space
	for (int32 BoneIndex = 0; BoneIndex < NumBones; ++BoneIndex)
	{
		const int32 ParentIndex = RefSkeleton.GetParentIndex(BoneIndex);
		if (ParentIndex == INDEX_NONE)
		{
			// root always in global space already, no conversion required
			GlobalRefPose[BoneIndex] = RetargetLocalPose[BoneIndex];
			continue;
		}
		const FTransform& ChildLocalTransform = RetargetLocalPose[BoneIndex];
		const FTransform& ParentGlobalTransform = GlobalRefPose[ParentIndex];
		GlobalRefPose[BoneIndex] = ChildLocalTransform * ParentGlobalTransform;
	}

	// strip scale (done AFTER generating global pose so that scales are baked into translation)
	for (int32 BoneIndex = 0; BoneIndex < NumBones; ++BoneIndex)
	{
		RetargetLocalPose[BoneIndex].SetScale3D(FVector::OneVector);
		GlobalRefPose[BoneIndex].SetScale3D(FVector::OneVector);
	}
}

void FRelativeBodyAnimUtils::BuildRefPoseSkinMatrices(TArray<FMatrix44f>& OutRefToPose, TObjectPtr<USkeletalMesh> SkeletalMeshAsset, int32 LODIndex, const TArray<FTransform>& RetargetGlobalPose)
{
	const TArray<FMatrix44f>& RefBasesInvMatrix = SkeletalMeshAsset->GetRefBasesInvMatrix();
	OutRefToPose.Init(FMatrix44f::Identity, RefBasesInvMatrix.Num());

	const FSkeletalMeshLODRenderData& LOD = SkeletalMeshAsset->GetResourceForRendering()->LODRenderData[LODIndex];
	const TArray<FBoneIndexType>* RequiredBoneSets[3] = { &LOD.ActiveBoneIndices, nullptr, NULL };
	for (int32 RequiredBoneSetIndex = 0; RequiredBoneSets[RequiredBoneSetIndex] != NULL; RequiredBoneSetIndex++)
	{
		const TArray<FBoneIndexType>& RequiredBoneIndices = *RequiredBoneSets[RequiredBoneSetIndex];
		for (int32 BoneIndex = 0; BoneIndex < RequiredBoneIndices.Num(); BoneIndex++)
		{
			const int32 ThisBoneIndex = RequiredBoneIndices[BoneIndex];
			if (RefBasesInvMatrix.IsValidIndex(ThisBoneIndex))
			{
				OutRefToPose[ThisBoneIndex] = FMatrix44f::Identity;
				if (RetargetGlobalPose.IsValidIndex(ThisBoneIndex))
				{
					OutRefToPose[ThisBoneIndex] = static_cast<FMatrix44f>(RetargetGlobalPose[ThisBoneIndex].ToMatrixWithScale());
				}
			}
		}
	}

	for (int32 ThisBoneIndex = 0; ThisBoneIndex < OutRefToPose.Num(); ++ThisBoneIndex)
	{
		OutRefToPose[ThisBoneIndex] = RefBasesInvMatrix[ThisBoneIndex] * OutRefToPose[ThisBoneIndex];
	}
}

