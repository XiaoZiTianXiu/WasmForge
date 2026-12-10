// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "TestHarness.h"

#include "MirroringTestUtils.h"

#include <catch2/catch_test_macros.hpp>

// Regression coverage for UE-305872.
// A reference pose maps a mesh bone that the skeleton does not have to INVALID_BONE_INDEX.
// The mirroring task must skip that bone and not read a skeleton bone name out of range.

TEST_CASE("UAFMirroring.MirroringTask.SkipsBoneMissingFromSkeleton", "[UAF][UAFMirroring][unit][MustPass]")
{
	using namespace UE::UAF::MirroringTests;

	// The skeleton does not have the extra bone, which has no mirror partner.
	UE::UAF::FReferencePose ReferencePose;
	CreateSkeletalMeshAndReferencePose({ RootBoneName, LeftBoneName, RightBoneName, ExtraBoneName }, { RootBoneName, LeftBoneName, RightBoneName }, ReferencePose);

	const FBoneIndexType ExtraLODBoneIndex = ReferencePose.GetLODBoneIndexFromMeshBoneIndex(3);
	REQUIRE(ReferencePose.GetSkeletonBoneIndexFromLODBoneIndex(ExtraLODBoneIndex) == INVALID_BONE_INDEX);

	FAnimNextEvaluationMirroringTask Task;
	Task.Setup.MirrorDataTable = CreateMirrorDataTable(LeftBoneName, RightBoneName);

	RunMirroringTask(Task, ReferencePose);

	// The mesh bone index is the index into the mirror map.
	const TArray<FBoneIndexType>& MirrorMap = Task.Cache.MeshBoneIndexToMirroredMeshBoneIndexMap;
	REQUIRE(MirrorMap.Num() == 4);
	CHECK(MirrorMap[0] == INVALID_BONE_INDEX);
	CHECK(MirrorMap[1] == 2);
	CHECK(MirrorMap[2] == 1);
	CHECK(MirrorMap[3] == INVALID_BONE_INDEX);

	// The LOD bone index is the index into the compact pose mirror map.
	const FCompactPoseBoneIndex LeftLODBoneIndex(ReferencePose.GetLODBoneIndexFromMeshBoneIndex(1));
	const FCompactPoseBoneIndex RightLODBoneIndex(ReferencePose.GetLODBoneIndexFromMeshBoneIndex(2));

	const TCustomBoneIndexArray<FCompactPoseBoneIndex, FCompactPoseBoneIndex>& CompactPoseMirrorMap = Task.Cache.CompactPoseBoneIndexToMirroredCompactPoseBoneIndexMap;
	REQUIRE(CompactPoseMirrorMap.Num() == 4);
	CHECK(CompactPoseMirrorMap[LeftLODBoneIndex] == RightLODBoneIndex);
	CHECK(CompactPoseMirrorMap[RightLODBoneIndex] == LeftLODBoneIndex);
	CHECK_FALSE(CompactPoseMirrorMap[FCompactPoseBoneIndex(ExtraLODBoneIndex)].IsValid());
}

TEST_CASE("UAFMirroring.MirroringTask.SkipsBoneMissingFromSkeletonBeforeMirroredBones", "[UAF][UAFMirroring][unit][MustPass]")
{
	using namespace UE::UAF::MirroringTests;

	// The missing bone comes before the mirrored bones, so the bone container index of each mirrored bone differs from its LOD bone index.
	UE::UAF::FReferencePose ReferencePose;
	CreateSkeletalMeshAndReferencePose({ RootBoneName, ExtraBoneName, LeftBoneName, RightBoneName }, { RootBoneName, LeftBoneName, RightBoneName }, ReferencePose);

	const FBoneIndexType ExtraLODBoneIndex = ReferencePose.GetLODBoneIndexFromMeshBoneIndex(1);
	REQUIRE(ReferencePose.GetSkeletonBoneIndexFromLODBoneIndex(ExtraLODBoneIndex) == INVALID_BONE_INDEX);

	FAnimNextEvaluationMirroringTask Task;
	Task.Setup.MirrorDataTable = CreateMirrorDataTable(LeftBoneName, RightBoneName);

	RunMirroringTask(Task, ReferencePose);

	// The mesh bone index is the index into the mirror map.
	const TArray<FBoneIndexType>& MirrorMap = Task.Cache.MeshBoneIndexToMirroredMeshBoneIndexMap;
	REQUIRE(MirrorMap.Num() == 4);
	CHECK(MirrorMap[0] == INVALID_BONE_INDEX);
	CHECK(MirrorMap[1] == INVALID_BONE_INDEX);
	CHECK(MirrorMap[2] == 3);
	CHECK(MirrorMap[3] == 2);

	// The LOD bone index is the index into the compact pose mirror map.
	const FCompactPoseBoneIndex RootLODBoneIndex(ReferencePose.GetLODBoneIndexFromMeshBoneIndex(0));
	const FCompactPoseBoneIndex LeftLODBoneIndex(ReferencePose.GetLODBoneIndexFromMeshBoneIndex(2));
	const FCompactPoseBoneIndex RightLODBoneIndex(ReferencePose.GetLODBoneIndexFromMeshBoneIndex(3));

	const TCustomBoneIndexArray<FCompactPoseBoneIndex, FCompactPoseBoneIndex>& CompactPoseMirrorMap = Task.Cache.CompactPoseBoneIndexToMirroredCompactPoseBoneIndexMap;
	REQUIRE(CompactPoseMirrorMap.Num() == 4);
	CHECK(CompactPoseMirrorMap[LeftLODBoneIndex] == RightLODBoneIndex);
	CHECK(CompactPoseMirrorMap[RightLODBoneIndex] == LeftLODBoneIndex);
	CHECK_FALSE(CompactPoseMirrorMap[RootLODBoneIndex].IsValid());
	CHECK_FALSE(CompactPoseMirrorMap[FCompactPoseBoneIndex(ExtraLODBoneIndex)].IsValid());
}
