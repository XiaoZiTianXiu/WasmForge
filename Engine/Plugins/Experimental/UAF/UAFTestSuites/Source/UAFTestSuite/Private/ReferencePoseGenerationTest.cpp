// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "AnimNextTest.h"
#include "Animation/Skeleton.h"
#include "Async/Async.h"
#include "Engine/SkeletalMesh.h"
#include "GenerationTools.h"
#include "ReferencePose.h"
#include "ReferencePoseAutomationTestUtils.h"
#include "UObject/Package.h"

// Regression coverage for UE-305872.
// In the editor, USkeleton::BuildLinkupData adds the mesh bones that the skeleton does not have to the skeleton.
// That change is only safe on the game thread.
// Off the game thread, reference pose generation must not change the skeleton, and must leave the missing bones unmapped.
// On the game thread, reference pose generation must map the bones that the linkup adds.

namespace UE::UAF::Tests::ReferencePoseGeneration
{
	using ReferencePoseTestUtils::CreateSkeletalMesh;

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkeletonMissingMeshBoneOffGameThreadTest, "Animation.UAF.ReferencePose.SkeletonMissingMeshBoneOffGameThread", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FSkeletonMissingMeshBoneOffGameThreadTest::RunTest(const FString& InParameters)
	{
		ON_SCOPE_EXIT{ FUtils::CleanupAfterTests(); };

		const FName RootBoneName(TEXT("Root"));
		const FName ChildBoneName(TEXT("Child"));

		// The skeleton only has the root bone.
		USkeleton* Skeleton = NewObject<USkeleton>(GetTransientPackage());
		UE_RETURN_ON_ERROR(Skeleton->MergeAllBonesToBoneTree(CreateSkeletalMesh({ RootBoneName }), false), TEXT("Failed to build the test skeleton"));
		UE_RETURN_ON_ERROR(Skeleton->GetReferenceSkeleton().GetNum() == 1, TEXT("Expected 1 bone in the test skeleton"));

		USkeletalMesh* SkeletalMesh = CreateSkeletalMesh({ RootBoneName, ChildBoneName });
		SkeletalMesh->SetSkeleton(Skeleton);

		// The path that maps bones by name warns one time about the missing bone.
		AddExpectedMessagePlain(TEXT("is missing 1 bones that SkeletalMesh"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);

		// Use a dedicated thread, because a task that the caller waits on can run inline on the game thread.
		UE::UAF::FReferencePose ReferencePose;
		const bool bGenerated = Async(EAsyncExecution::Thread, [SkeletalMesh, &ReferencePose]()
			{
				check(!IsInGameThread());
				return FGenerationTools::GenerateReferencePose(nullptr, SkeletalMesh, ReferencePose);
			}).Get();

		UE_RETURN_ON_ERROR(bGenerated, TEXT("Reference pose generation failed"));
		TestEqual(TEXT("Skeleton bone count after generation off the game thread"), Skeleton->GetReferenceSkeleton().GetNum(), 1);

		const FBoneIndexType RootLODBoneIndex = ReferencePose.GetLODBoneIndexFromMeshBoneIndex(0);
		const FBoneIndexType ChildLODBoneIndex = ReferencePose.GetLODBoneIndexFromMeshBoneIndex(1);
		TestEqual(TEXT("Skeleton bone index of the root bone"), static_cast<int32>(ReferencePose.GetSkeletonBoneIndexFromLODBoneIndex(RootLODBoneIndex)), 0);
		TestEqual(TEXT("Skeleton bone index of the bone missing from the skeleton"), static_cast<int32>(ReferencePose.GetSkeletonBoneIndexFromLODBoneIndex(ChildLODBoneIndex)), static_cast<int32>(INVALID_BONE_INDEX));

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkeletonMissingMeshBoneOnGameThreadTest, "Animation.UAF.ReferencePose.SkeletonMissingMeshBoneOnGameThread", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FSkeletonMissingMeshBoneOnGameThreadTest::RunTest(const FString& InParameters)
	{
		ON_SCOPE_EXIT{ FUtils::CleanupAfterTests(); };

		const FName RootBoneName(TEXT("Root"));
		const FName ChildBoneName(TEXT("Child"));

		// The skeleton only has the root bone.
		USkeleton* Skeleton = NewObject<USkeleton>(GetTransientPackage());
		UE_RETURN_ON_ERROR(Skeleton->MergeAllBonesToBoneTree(CreateSkeletalMesh({ RootBoneName }), false), TEXT("Failed to build the test skeleton"));
		UE_RETURN_ON_ERROR(Skeleton->GetReferenceSkeleton().GetNum() == 1, TEXT("Expected 1 bone in the test skeleton"));

		USkeletalMesh* SkeletalMesh = CreateSkeletalMesh({ RootBoneName, ChildBoneName });
		SkeletalMesh->SetSkeleton(Skeleton);

		// On the game thread, the linkup of the skeleton adds the child bone to the skeleton during the generation.
		UE_RETURN_ON_ERROR(IsInGameThread(), TEXT("Expected the test to run on the game thread"));
		UE::UAF::FReferencePose ReferencePose;
		UE_RETURN_ON_ERROR(FGenerationTools::GenerateReferencePose(nullptr, SkeletalMesh, ReferencePose), TEXT("Reference pose generation failed"));
		UE_RETURN_ON_ERROR(Skeleton->GetReferenceSkeleton().GetNum() == 2, TEXT("Expected the linkup to add the child bone to the skeleton"));

		const int32 ChildSkeletonBoneIndex = Skeleton->GetReferenceSkeleton().FindBoneIndex(ChildBoneName);
		const FBoneIndexType ChildLODBoneIndex = ReferencePose.GetLODBoneIndexFromMeshBoneIndex(1);
		TestEqual(TEXT("Skeleton bone index of the child bone"), static_cast<int32>(ReferencePose.GetSkeletonBoneIndexFromLODBoneIndex(ChildLODBoneIndex)), ChildSkeletonBoneIndex);

		// Check the size first, because GetLODBoneIndexFromSkeletonBoneIndex fails a check for an index out of range.
		UE_RETURN_ON_ERROR(ReferencePose.GetSkeletonBoneIndexToLODBoneIndexMap().Num() == Skeleton->GetReferenceSkeleton().GetNum(), TEXT("Expected one entry for each skeleton bone in the map from skeleton bones to LOD bones"));
		TestEqual(TEXT("LOD bone index of the child bone"), static_cast<int32>(ReferencePose.GetLODBoneIndexFromSkeletonBoneIndex(static_cast<FBoneIndexType>(ChildSkeletonBoneIndex))), static_cast<int32>(ChildLODBoneIndex));

		return true;
	}
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
