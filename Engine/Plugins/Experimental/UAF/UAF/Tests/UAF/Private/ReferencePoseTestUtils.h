// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "TestHarness.h"

#include "Animation/Skeleton.h"
#include "Async/Async.h"
#include "Engine/SkeletalMesh.h"
#include "GenerationTools.h"
#include "ReferencePose.h"
#include "ReferenceSkeleton.h"
#include "Rendering/SkeletalMeshLODRenderData.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "UObject/Package.h"

#include <catch2/catch_test_macros.hpp>

namespace UE::UAF::ReferencePoseTests
{
	// Creates a transient skeletal mesh with a single LOD that requires every bone.
	// By default, the bones form a chain.
	// With bParentToRoot, every bone after the first is a child of the first bone.
	inline USkeletalMesh* CreateSkeletalMesh(TConstArrayView<FName> BoneNames, bool bParentToRoot = false)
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

		FSkeletalMeshLODRenderData* LODRenderData = new FSkeletalMeshLODRenderData();
		for (int32 BoneIndex = 0; BoneIndex < BoneNames.Num(); ++BoneIndex)
		{
			LODRenderData->RequiredBones.Add(static_cast<FBoneIndexType>(BoneIndex));
		}

		SkeletalMesh->AllocateResourceForRendering();
		SkeletalMesh->GetResourceForRendering()->LODRenderData.Add(LODRenderData);
		SkeletalMesh->AddLODInfo();

		return SkeletalMesh;
	}

	// Creates a transient skeletal mesh with a skeleton that has all of its bones.
	inline USkeletalMesh* CreateSkeletalMeshWithSkeleton(TConstArrayView<FName> BoneNames)
	{
		USkeletalMesh* SkeletalMesh = CreateSkeletalMesh(BoneNames);
		USkeleton* Skeleton = NewObject<USkeleton>(GetTransientPackage());
		REQUIRE(Skeleton->MergeAllBonesToBoneTree(SkeletalMesh));
		SkeletalMesh->SetSkeleton(Skeleton);
		return SkeletalMesh;
	}

	// Creates a transient skeletal mesh and a skeleton that has only some of its bones, and generates the reference pose of the mesh.
	// The generation runs off the game thread, so it maps the bones by name and does not add the missing bones to the skeleton.
	inline USkeletalMesh* CreateSkeletalMeshAndReferencePose(TConstArrayView<FName> MeshBoneNames, TConstArrayView<FName> SkeletonBoneNames, UE::UAF::FReferencePose& OutReferencePose)
	{
		USkeleton* Skeleton = NewObject<USkeleton>(GetTransientPackage());
		REQUIRE(Skeleton->MergeAllBonesToBoneTree(CreateSkeletalMesh(SkeletonBoneNames)));

		USkeletalMesh* SkeletalMesh = CreateSkeletalMesh(MeshBoneNames);
		SkeletalMesh->SetSkeleton(Skeleton);

		// Use a dedicated thread, because a task that the caller waits on can run inline on the game thread.
		const bool bGenerated = Async(EAsyncExecution::Thread, [SkeletalMesh, &OutReferencePose]()
			{
				return UE::UAF::FGenerationTools::GenerateReferencePose(nullptr, SkeletalMesh, OutReferencePose);
			}).Get();
		REQUIRE(bGenerated);

		return SkeletalMesh;
	}
}
