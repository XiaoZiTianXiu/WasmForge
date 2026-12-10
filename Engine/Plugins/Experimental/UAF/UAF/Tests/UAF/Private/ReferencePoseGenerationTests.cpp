// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "TestHarness.h"

#include "Animation/Skeleton.h"
#include "Async/Async.h"
#include "Engine/SkeletalMesh.h"
#include "GenerationTools.h"
#include "ReferencePose.h"
#include "ReferencePoseTestUtils.h"
#include "UObject/Package.h"

#include <catch2/catch_test_macros.hpp>

// Regression coverage for UE-305872.
// FGenerationTools::GenerateReferencePose must return false when the mesh has no skeleton.
// Off the game thread, GenerateReferencePose must map mesh bones to skeleton bones by name.
// The editor automation tests Animation.UAF.ReferencePose.* cover the paths that only exist in the editor.

TEST_CASE("UAF.GenerateReferencePose.MeshWithoutSkeleton", "[UAF][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ReferencePoseTests;

	USkeletalMesh* SkeletalMesh = CreateSkeletalMesh({ FName(TEXT("Root")), FName(TEXT("Child")) });
	REQUIRE(SkeletalMesh->GetSkeleton() == nullptr);

	UE::UAF::FReferencePose ReferencePose;
	CHECK_FALSE(FGenerationTools::GenerateReferencePose(nullptr, SkeletalMesh, ReferencePose));
	CHECK_FALSE(ReferencePose.IsValid());
}

TEST_CASE("UAF.GenerateReferencePose.SkeletonMissingMeshBoneOffGameThread", "[UAF][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ReferencePoseTests;

	const FName RootBoneName(TEXT("Root"));
	const FName ChildBoneName(TEXT("Child"));

	// The skeleton only has the root bone.
	USkeleton* Skeleton = NewObject<USkeleton>(GetTransientPackage());
	REQUIRE(Skeleton->MergeAllBonesToBoneTree(CreateSkeletalMesh({ RootBoneName })));
	REQUIRE(Skeleton->GetReferenceSkeleton().GetNum() == 1);

	USkeletalMesh* SkeletalMesh = CreateSkeletalMesh({ RootBoneName, ChildBoneName });
	SkeletalMesh->SetSkeleton(Skeleton);

	// Use a dedicated thread, because a task that the caller waits on can run inline on the game thread.
	UE::UAF::FReferencePose ReferencePose;
	const bool bGenerated = Async(EAsyncExecution::Thread, [SkeletalMesh, &ReferencePose]()
		{
			check(!IsInGameThread());
			return FGenerationTools::GenerateReferencePose(nullptr, SkeletalMesh, ReferencePose);
		}).Get();

	REQUIRE(bGenerated);

	// This target builds without the editor, so no code adds bones to the skeleton here.
	// The check guards a future run of this test with the editor.
	CHECK(Skeleton->GetReferenceSkeleton().GetNum() == 1);

	const FBoneIndexType RootLODBoneIndex = ReferencePose.GetLODBoneIndexFromMeshBoneIndex(0);
	const FBoneIndexType ChildLODBoneIndex = ReferencePose.GetLODBoneIndexFromMeshBoneIndex(1);
	CHECK(ReferencePose.GetSkeletonBoneIndexFromLODBoneIndex(RootLODBoneIndex) == 0);
	CHECK(ReferencePose.GetSkeletonBoneIndexFromLODBoneIndex(ChildLODBoneIndex) == INVALID_BONE_INDEX);
}
