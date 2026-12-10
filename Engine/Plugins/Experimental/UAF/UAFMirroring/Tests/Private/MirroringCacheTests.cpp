// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "TestHarness.h"

#include "MirroringTestUtils.h"

#include <catch2/catch_test_macros.hpp>

// Regression coverage for UE-305872.
//
// The mirroring task caches mirror maps that it builds through the skeleton bone indices of the reference pose.
// After a skeleton hierarchy change, the registry updates those indices in place, so the cache must rebuild even though the pose and the mesh stay the same.

TEST_CASE("UAFMirroring.MirroringTask.RebuildsCacheAfterSkeletonUpdate", "[UAF][UAFMirroring][unit][MustPass]")
{
	using namespace UE::UAF::MirroringTests;

	// The skeleton does not have the mirrored bones yet, so they do not mirror.
	UE::UAF::FReferencePose ReferencePose;
	USkeletalMesh* SkeletalMesh = CreateSkeletalMeshAndReferencePose({ RootBoneName, LeftBoneName, RightBoneName }, { RootBoneName }, ReferencePose);

	FAnimNextEvaluationMirroringTask Task;
	Task.Setup.MirrorDataTable = CreateMirrorDataTable(LeftBoneName, RightBoneName);

	RunMirroringTask(Task, ReferencePose);
	REQUIRE(Task.Cache.MeshBoneIndexToMirroredMeshBoneIndexMap.Num() == 3);
	REQUIRE(Task.Cache.MeshBoneIndexToMirroredMeshBoneIndexMap[1] == INVALID_BONE_INDEX);

	// The build leaves the rotation corrections of unmapped bones uninitialized.
	// Fill them with a value that no build produces, so a correction that does not rebuild is visible.
	const FQuat StaleCorrection(0.5, 0.5, 0.5, 0.5);
	for (FQuat& Correction : Task.Cache.MeshSpaceReferenceRotationCorrections)
	{
		Correction = StaleCorrection;
	}

	// Add the bones to the skeleton, and update the pose in place like the registry does after a skeleton hierarchy change.
	USkeleton* Skeleton = SkeletalMesh->GetSkeleton();
	REQUIRE(Skeleton->MergeAllBonesToBoneTree(SkeletalMesh));
	REQUIRE(UE::UAF::FGenerationTools::UpdateSkeletonBoneIndices(ReferencePose));

	// The pose and the mesh are the same, but the cache must rebuild.
	RunMirroringTask(Task, ReferencePose);
	REQUIRE(Task.Cache.MeshBoneIndexToMirroredMeshBoneIndexMap.Num() == 3);
	CHECK(Task.Cache.MeshBoneIndexToMirroredMeshBoneIndexMap[1] == 2);
	CHECK(Task.Cache.MeshBoneIndexToMirroredMeshBoneIndexMap[2] == 1);

	// The rotation corrections use the mirror map, so they must match the corrections of a new cache.
	FAnimNextEvaluationMirroringTask ExpectedTask;
	ExpectedTask.Setup.MirrorDataTable = Task.Setup.MirrorDataTable;
	RunMirroringTask(ExpectedTask, ReferencePose);

	const TArray<FQuat>& Corrections = Task.Cache.MeshSpaceReferenceRotationCorrections;
	const TArray<FQuat>& ExpectedCorrections = ExpectedTask.Cache.MeshSpaceReferenceRotationCorrections;
	REQUIRE(Corrections.Num() == ExpectedCorrections.Num());
	for (int32 MeshBoneIndex = 0; MeshBoneIndex < Corrections.Num(); ++MeshBoneIndex)
	{
		INFO("Mesh bone " << MeshBoneIndex);
		CHECK(Corrections[MeshBoneIndex].Equals(ExpectedCorrections[MeshBoneIndex]));
	}
}

TEST_CASE("UAFMirroring.MirroringTask.RebuildsAttributeMapAfterUpdateWhileChannelOff", "[UAF][UAFMirroring][unit][MustPass]")
{
	using namespace UE::UAF::MirroringTests;

	// The skeleton does not have the mirrored bones yet, so they do not mirror.
	UE::UAF::FReferencePose ReferencePose;
	USkeletalMesh* SkeletalMesh = CreateSkeletalMeshAndReferencePose({ RootBoneName, LeftBoneName, RightBoneName }, { RootBoneName }, ReferencePose);

	FAnimNextEvaluationMirroringTask Task;
	Task.Setup.MirrorDataTable = CreateMirrorDataTable(LeftBoneName, RightBoneName);

	const FCompactPoseBoneIndex LeftLODBoneIndex(ReferencePose.GetLODBoneIndexFromMeshBoneIndex(1));
	const FCompactPoseBoneIndex RightLODBoneIndex(ReferencePose.GetLODBoneIndexFromMeshBoneIndex(2));

	RunMirroringTask(Task, ReferencePose);
	REQUIRE(Task.Cache.CompactPoseBoneIndexToMirroredCompactPoseBoneIndexMap.Num() == 3);
	REQUIRE_FALSE(Task.Cache.CompactPoseBoneIndexToMirroredCompactPoseBoneIndexMap[LeftLODBoneIndex].IsValid());

	// Add the bones to the skeleton, and update the pose in place.
	REQUIRE(SkeletalMesh->GetSkeleton()->MergeAllBonesToBoneTree(SkeletalMesh));
	REQUIRE(UE::UAF::FGenerationTools::UpdateSkeletonBoneIndices(ReferencePose));

	// The attribute channel is off when the cache rebuilds after the update.
	Task.ApplyTo.bShouldMirrorAttributes = false;
	RunMirroringTask(Task, ReferencePose);

	// The attribute mirror map must rebuild when the channel turns on again.
	Task.ApplyTo.bShouldMirrorAttributes = true;
	RunMirroringTask(Task, ReferencePose);

	const TCustomBoneIndexArray<FCompactPoseBoneIndex, FCompactPoseBoneIndex>& CompactPoseMirrorMap = Task.Cache.CompactPoseBoneIndexToMirroredCompactPoseBoneIndexMap;
	REQUIRE(CompactPoseMirrorMap.Num() == 3);
	CHECK(CompactPoseMirrorMap[LeftLODBoneIndex] == RightLODBoneIndex);
	CHECK(CompactPoseMirrorMap[RightLODBoneIndex] == LeftLODBoneIndex);
}

TEST_CASE("UAFMirroring.MirroringTask.RebuildsBoneMapAfterUpdateWhileChannelOff", "[UAF][UAFMirroring][unit][MustPass]")
{
	using namespace UE::UAF::MirroringTests;

	// The skeleton does not have the mirrored bones yet, so they do not mirror.
	UE::UAF::FReferencePose ReferencePose;
	USkeletalMesh* SkeletalMesh = CreateSkeletalMeshAndReferencePose({ RootBoneName, LeftBoneName, RightBoneName }, { RootBoneName }, ReferencePose);

	FAnimNextEvaluationMirroringTask Task;
	Task.Setup.MirrorDataTable = CreateMirrorDataTable(LeftBoneName, RightBoneName);

	RunMirroringTask(Task, ReferencePose);
	REQUIRE(Task.Cache.MeshBoneIndexToMirroredMeshBoneIndexMap.Num() == 3);
	REQUIRE(Task.Cache.MeshBoneIndexToMirroredMeshBoneIndexMap[1] == INVALID_BONE_INDEX);

	// Add the bones to the skeleton, and update the pose in place.
	REQUIRE(SkeletalMesh->GetSkeleton()->MergeAllBonesToBoneTree(SkeletalMesh));
	REQUIRE(UE::UAF::FGenerationTools::UpdateSkeletonBoneIndices(ReferencePose));

	// The bone channel is off when the cache rebuilds after the update.
	Task.ApplyTo.bShouldMirrorBones = false;
	RunMirroringTask(Task, ReferencePose);

	// The bone mirror map must rebuild when the channel turns on again.
	Task.ApplyTo.bShouldMirrorBones = true;
	RunMirroringTask(Task, ReferencePose);

	REQUIRE(Task.Cache.MeshBoneIndexToMirroredMeshBoneIndexMap.Num() == 3);
	CHECK(Task.Cache.MeshBoneIndexToMirroredMeshBoneIndexMap[1] == 2);
	CHECK(Task.Cache.MeshBoneIndexToMirroredMeshBoneIndexMap[2] == 1);
}
