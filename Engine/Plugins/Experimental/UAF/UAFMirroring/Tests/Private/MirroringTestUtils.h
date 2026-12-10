// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "TestHarness.h"

#include "Animation/MirrorDataTable.h"
#include "Animation/Skeleton.h"
#include "Async/Async.h"
#include "Engine/SkeletalMesh.h"
#include "EvaluationVM/EvaluationVM.h"
#include "EvaluationVM/KeyframeState.h"
#include "GenerationTools.h"
#include "MirroringTask.h"
#include "Misc/MemStack.h"
#include "ReferencePose.h"
#include "ReferenceSkeleton.h"
#include "Rendering/SkeletalMeshLODRenderData.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "UObject/Package.h"

#include <catch2/catch_test_macros.hpp>

namespace UE::UAF::MirroringTests
{
	inline const FName RootBoneName(TEXT("Root"));
	inline const FName LeftBoneName(TEXT("Left"));
	inline const FName RightBoneName(TEXT("Right"));
	inline const FName ExtraBoneName(TEXT("Extra"));

	// Creates a transient skeletal mesh with every bone parented to the root and a single LOD that requires every bone.
	inline USkeletalMesh* CreateSkeletalMesh(TConstArrayView<FName> BoneNames)
	{
		USkeletalMesh* SkeletalMesh = NewObject<USkeletalMesh>(GetTransientPackage());

		{
			FReferenceSkeletonModifier RefSkeletonModifier(SkeletalMesh->GetRefSkeleton(), nullptr);
			for (int32 BoneIndex = 0; BoneIndex < BoneNames.Num(); ++BoneIndex)
			{
				const int32 ParentIndex = BoneIndex == 0 ? INDEX_NONE : 0;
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

		return SkeletalMesh;
	}

	// Creates a skeletal mesh with the given bones and a skeleton that only has some of them.
	// Generates the reference pose off the game thread, which selects the path that maps bones by name.
	inline USkeletalMesh* CreateSkeletalMeshAndReferencePose(TConstArrayView<FName> MeshBoneNames, TConstArrayView<FName> SkeletonBoneNames, UE::UAF::FReferencePose& OutReferencePose)
	{
		USkeleton* Skeleton = NewObject<USkeleton>(GetTransientPackage());
		REQUIRE(Skeleton->MergeAllBonesToBoneTree(CreateSkeletalMesh(SkeletonBoneNames)));

		USkeletalMesh* SkeletalMesh = CreateSkeletalMesh(MeshBoneNames);
		SkeletalMesh->SetSkeleton(Skeleton);

		const bool bGenerated = Async(EAsyncExecution::Thread, [SkeletalMesh, &OutReferencePose]()
			{
				return FGenerationTools::GenerateReferencePose(nullptr, SkeletalMesh, OutReferencePose);
			}).Get();
		REQUIRE(bGenerated);

		return SkeletalMesh;
	}

	inline UMirrorDataTable* CreateMirrorDataTable(FName BoneNameA, FName BoneNameB)
	{
		UMirrorDataTable* MirrorDataTable = NewObject<UMirrorDataTable>(GetTransientPackage());
		MirrorDataTable->RowStruct = FMirrorTableRow::StaticStruct();

		FMirrorTableRow Row;
		Row.MirrorEntryType = EMirrorRowType::Bone;

		Row.Name = BoneNameA;
		Row.MirroredName = BoneNameB;
		MirrorDataTable->AddRow(BoneNameA, Row);

		Row.Name = BoneNameB;
		Row.MirroredName = BoneNameA;
		MirrorDataTable->AddRow(BoneNameB, Row);

		return MirrorDataTable;
	}

	// Runs the task on a reference keyframe, which builds the mirror cache of the task.
	inline void RunMirroringTask(const FAnimNextEvaluationMirroringTask& Task, const UE::UAF::FReferencePose& ReferencePose)
	{
		// Evaluation allocates from the memory stack, which an evaluation pass normally marks.
		FMemMark MemMark(FMemStack::Get());

		UE::UAF::FEvaluationVM VM(UE::UAF::EEvaluationFlags::All, ReferencePose, 0);
		VM.PushValue(UE::UAF::KEYFRAME_STACK_NAME, MakeUnique<UE::UAF::FKeyframeState>(VM.MakeReferenceKeyframe(false)));

		Task.Execute(VM);

		TUniquePtr<UE::UAF::FKeyframeState> Keyframe;
		REQUIRE(VM.PopValue(UE::UAF::KEYFRAME_STACK_NAME, Keyframe));
	}
}
