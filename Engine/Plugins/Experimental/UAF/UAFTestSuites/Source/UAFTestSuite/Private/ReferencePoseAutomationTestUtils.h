// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Engine/SkeletalMesh.h"
#include "ReferenceSkeleton.h"
#include "Rendering/SkeletalMeshLODRenderData.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "UObject/Package.h"

namespace UE::UAF::Tests::ReferencePoseTestUtils
{
	// Gives a skeletal mesh render data with a single LOD that requires every bone of the mesh, as a build of the mesh does.
	inline void AddRenderData(USkeletalMesh* SkeletalMesh)
	{
		FSkeletalMeshLODRenderData* LODRenderData = new FSkeletalMeshLODRenderData();
		for (int32 BoneIndex = 0; BoneIndex < SkeletalMesh->GetRefSkeleton().GetNum(); ++BoneIndex)
		{
			LODRenderData->RequiredBones.Add(static_cast<FBoneIndexType>(BoneIndex));
		}

		SkeletalMesh->AllocateResourceForRendering();
		SkeletalMesh->GetResourceForRendering()->LODRenderData.Add(LODRenderData);
	}

	// Creates a transient skeletal mesh with a chain of bones and a single LOD.
	// With bParentToRoot, every bone after the first is a child of the first bone.
	// Without bAddRenderData, the mesh has no render data, as a mesh that is not built yet, so a reference pose generation fails.
	inline USkeletalMesh* CreateSkeletalMesh(TConstArrayView<FName> BoneNames, bool bParentToRoot = false, bool bAddRenderData = true)
	{
		USkeletalMesh* SkeletalMesh = NewObject<USkeletalMesh>(GetTransientPackage());

		{
			FReferenceSkeletonModifier RefSkeletonModifier(SkeletalMesh->GetRefSkeleton(), nullptr);
			for (int32 BoneIndex = 0; BoneIndex < BoneNames.Num(); ++BoneIndex)
			{
				const int32 ParentIndex = (bParentToRoot && BoneIndex > 0) ? 0 : BoneIndex - 1;
				RefSkeletonModifier.Add(FMeshBoneInfo(BoneNames[BoneIndex], BoneNames[BoneIndex].ToString(), ParentIndex), FTransform::Identity);
			}
		}

		if (bAddRenderData)
		{
			AddRenderData(SkeletalMesh);
		}

		// FRemapPoseData reads the LOD count from the LOD info, not from the render data.
		SkeletalMesh->AddLODInfo();

		return SkeletalMesh;
	}
}
