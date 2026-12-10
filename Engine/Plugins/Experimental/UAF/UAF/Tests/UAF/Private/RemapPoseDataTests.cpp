// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "TestHarness.h"

#include "Animation/BuiltInAttributeTypes.h"
#include "Animation/Skeleton.h"
#include "Engine/SkeletalMesh.h"
#include "GenerationTools.h"
#include "LODPose.h"
#include "ReferencePose.h"
#include "ReferencePoseTestUtils.h"
#include "RemapPoseData.h"
#include "UObject/Package.h"

#include <catch2/catch_test_macros.hpp>

namespace UE::UAF::RemapPoseDataTests
{
	// Generates the reference pose of a mesh whose skeleton has the same bones in another order.
	// Every bone after the first is a child of the first bone, so both orders have the same hierarchy.
	inline void GenerateReferencePoseWithSkeletonOrder(TConstArrayView<FName> MeshBoneNames, TConstArrayView<FName> SkeletonBoneNames, FReferencePose& OutReferencePose)
	{
		constexpr bool bParentToRoot = true;

		USkeleton* Skeleton = NewObject<USkeleton>(GetTransientPackage());
		REQUIRE(Skeleton->MergeAllBonesToBoneTree(ReferencePoseTests::CreateSkeletalMesh(SkeletonBoneNames, bParentToRoot)));

		USkeletalMesh* SkeletalMesh = ReferencePoseTests::CreateSkeletalMesh(MeshBoneNames, bParentToRoot);
		SkeletalMesh->SetSkeleton(Skeleton);
		REQUIRE(FGenerationTools::GenerateReferencePose(nullptr, SkeletalMesh, OutReferencePose));
	}

	// Creates a transient skeletal mesh with a skeleton that has all of its bones.
	// Every bone after the first is a child of the first bone, so a test can remove a middle bone without its children.
	inline USkeletalMesh* CreateFlatSkeletalMeshWithSkeleton(TConstArrayView<FName> BoneNames)
	{
		constexpr bool bParentToRoot = true;
		USkeletalMesh* SkeletalMesh = ReferencePoseTests::CreateSkeletalMesh(BoneNames, bParentToRoot);
		USkeleton* Skeleton = NewObject<USkeleton>(GetTransientPackage());
		REQUIRE(Skeleton->MergeAllBonesToBoneTree(SkeletalMesh));
		SkeletalMesh->SetSkeleton(Skeleton);
		return SkeletalMesh;
	}

	// Removes a bone from a mesh after the generation of its pose, as a virtual bone removal does.
	// The later mesh bones move to lower mesh bone indices.
	inline void RemoveMeshBone(USkeletalMesh& SkeletalMesh, FName BoneName)
	{
		FReferenceSkeletonModifier RefSkeletonModifier(SkeletalMesh.GetRefSkeleton(), nullptr);
		constexpr bool bRemoveChildren = false;
		RefSkeletonModifier.Remove(BoneName, bRemoveChildren);
	}

	// Creates a transient skeletal mesh with two LODs and a skeleton that has all the mesh bones.
	// Every bone after the first is a child of the first bone.
	// LOD1 requires only the bones in LOD1BoneNames.
	// The generation puts the bones that LOD1 does not require after the other bones, so the LOD bone indices differ from the mesh bone indices.
	inline USkeletalMesh* CreateTwoLODSkeletalMeshWithSkeleton(TConstArrayView<FName> BoneNames, TConstArrayView<FName> LOD1BoneNames)
	{
		USkeletalMesh* SkeletalMesh = CreateFlatSkeletalMeshWithSkeleton(BoneNames);

		FSkeletalMeshLODRenderData* LOD1RenderData = new FSkeletalMeshLODRenderData();
		for (int32 BoneIndex = 0; BoneIndex < BoneNames.Num(); ++BoneIndex)
		{
			if (LOD1BoneNames.Contains(BoneNames[BoneIndex]))
			{
				LOD1RenderData->RequiredBones.Add(static_cast<FBoneIndexType>(BoneIndex));
			}
		}

		SkeletalMesh->GetResourceForRendering()->LODRenderData.Add(LOD1RenderData);
		SkeletalMesh->AddLODInfo();
		return SkeletalMesh;
	}

	// Returns the name of the mesh bone of a LOD bone of a pose.
	inline FName GetLODBoneName(const FReferencePose& ReferencePose, FBoneIndexType LODBoneIndex)
	{
		return ReferencePose.SkeletalMesh->GetRefSkeleton().GetBoneName(ReferencePose.GetMeshBoneIndexFromLODBoneIndex(LODBoneIndex));
	}

	// Remaps one attribute on a source mesh bone, and returns the target LOD bone index of the attribute, or INDEX_NONE when the remap drops it.
	// Both poses use the given LOD.
	inline int32 RemapAttributeOnMeshBone(const FReferencePose& SourceReferencePose, const FReferencePose& TargetReferencePose, FBoneIndexType SourceMeshBoneIndex, int32 LODLevel = 0)
	{
		FRemapPoseData RemapData;
		RemapData.Reinit(SourceReferencePose, TargetReferencePose);

		constexpr bool bSetRefPose = true;
		constexpr bool bAdditive = false;
		const FLODPoseHeap SourcePose(SourceReferencePose, LODLevel, bSetRefPose, bAdditive);
		const FLODPoseHeap TargetPose(TargetReferencePose, LODLevel, bSetRefPose, bAdditive);

		const FCompactPoseBoneIndex SourceLODBoneIndex(SourceReferencePose.GetLODBoneIndexFromMeshBoneIndex(SourceMeshBoneIndex));
		UE::Anim::FHeapAttributeContainer SourceAttributes;
		SourceAttributes.Add<FVectorAnimationAttribute>(UE::Anim::FAttributeId(TEXT("TestAttribute"), SourceLODBoneIndex), FVectorAnimationAttribute());

		UE::Anim::FHeapAttributeContainer TargetAttributes;
		RemapData.RemapAttributes(SourcePose, SourceAttributes, TargetPose, TargetAttributes);

		const int32 TypeIndex = TargetAttributes.FindTypeIndex(FVectorAnimationAttribute::StaticStruct());
		if (TypeIndex == INDEX_NONE)
		{
			return INDEX_NONE;
		}

		const TConstArrayView<UE::Anim::FAttributeId> AttributeIds = TargetAttributes.GetIdentifiers(TypeIndex);
		REQUIRE(AttributeIds.Num() == 1);
		return AttributeIds[0].GetIndex();
	}
}

// FRemapPoseData::ShouldReinit compared the mesh of each input pose with the mesh of the pose pointer that Reinit stored.
// FRemapPoseDataPool keys on the pose addresses, so the stored pointer was the input pose and a mesh change was never found.

TEST_CASE("UAF.RemapPoseData.ReinitWhenMeshChanges", "[UAF][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ReferencePoseTests;

	const FName RootBoneName(TEXT("Root"));
	const FName ChildBoneName(TEXT("Child"));

	UE::UAF::FReferencePose SourceReferencePose;
	REQUIRE(FGenerationTools::GenerateReferencePose(nullptr, CreateSkeletalMeshWithSkeleton({ RootBoneName, ChildBoneName }), SourceReferencePose));

	UE::UAF::FReferencePose TargetReferencePose;
	REQUIRE(FGenerationTools::GenerateReferencePose(nullptr, CreateSkeletalMeshWithSkeleton({ RootBoneName, ChildBoneName }), TargetReferencePose));

	FRemapPoseData RemapData;
	CHECK(RemapData.ShouldReinit(SourceReferencePose, TargetReferencePose));

	RemapData.Reinit(SourceReferencePose, TargetReferencePose);
	CHECK_FALSE(RemapData.ShouldReinit(SourceReferencePose, TargetReferencePose));

	// Generate the source pose again for another mesh. The pose keeps its address.
	SourceReferencePose = UE::UAF::FReferencePose();
	REQUIRE(FGenerationTools::GenerateReferencePose(nullptr, CreateSkeletalMeshWithSkeleton({ RootBoneName }), SourceReferencePose));
	CHECK(RemapData.ShouldReinit(SourceReferencePose, TargetReferencePose));

	// The same for the target pose
	RemapData.Reinit(SourceReferencePose, TargetReferencePose);
	CHECK_FALSE(RemapData.ShouldReinit(SourceReferencePose, TargetReferencePose));

	TargetReferencePose = UE::UAF::FReferencePose();
	REQUIRE(FGenerationTools::GenerateReferencePose(nullptr, CreateSkeletalMeshWithSkeleton({ RootBoneName }), TargetReferencePose));
	CHECK(RemapData.ShouldReinit(SourceReferencePose, TargetReferencePose));
}

TEST_CASE("UAF.RemapPoseData.ReinitWhenPoseRegeneratedForSameMesh", "[UAF][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ReferencePoseTests;

	const FName RootBoneName(TEXT("Root"));
	const FName ChildBoneName(TEXT("Child"));

	USkeletalMesh* SourceSkeletalMesh = CreateSkeletalMeshWithSkeleton({ RootBoneName, ChildBoneName });

	UE::UAF::FReferencePose SourceReferencePose;
	REQUIRE(FGenerationTools::GenerateReferencePose(nullptr, SourceSkeletalMesh, SourceReferencePose));

	UE::UAF::FReferencePose TargetReferencePose;
	REQUIRE(FGenerationTools::GenerateReferencePose(nullptr, CreateSkeletalMeshWithSkeleton({ RootBoneName, ChildBoneName }), TargetReferencePose));

	FRemapPoseData RemapData;
	RemapData.Reinit(SourceReferencePose, TargetReferencePose);
	CHECK_FALSE(RemapData.ShouldReinit(SourceReferencePose, TargetReferencePose));

	// Generate a new source pose for the same mesh at the same address.
	// The registry does the same when it frees a pose and allocates the next pose in the same memory.
	SourceReferencePose = UE::UAF::FReferencePose();
	REQUIRE(FGenerationTools::GenerateReferencePose(nullptr, SourceSkeletalMesh, SourceReferencePose));

	// The address and the mesh are the same, so only the serial number shows that the mapping is stale.
	CHECK(RemapData.ShouldReinit(SourceReferencePose, TargetReferencePose));
}

TEST_CASE("UAF.RemapPoseData.ReinitAfterTargetSkeletonUpdate", "[UAF][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ReferencePoseTests;

	const FName RootBoneName(TEXT("Root"));
	const FName ChildBoneName(TEXT("Child"));

	UE::UAF::FReferencePose SourceReferencePose;
	REQUIRE(FGenerationTools::GenerateReferencePose(nullptr, CreateSkeletalMeshWithSkeleton({ RootBoneName, ChildBoneName }), SourceReferencePose));

	// The target skeleton has only the root bone.
	UE::UAF::FReferencePose TargetReferencePose;
	USkeletalMesh* TargetSkeletalMesh = CreateSkeletalMeshAndReferencePose({ RootBoneName, ChildBoneName }, { RootBoneName }, TargetReferencePose);

	FRemapPoseData RemapData;
	RemapData.Reinit(SourceReferencePose, TargetReferencePose);
	CHECK_FALSE(RemapData.ShouldReinit(SourceReferencePose, TargetReferencePose));

	// Add the child bone to the target skeleton, and update the target pose in place.
	REQUIRE(TargetSkeletalMesh->GetSkeleton()->MergeAllBonesToBoneTree(TargetSkeletalMesh));
	REQUIRE(FGenerationTools::UpdateSkeletonBoneIndices(TargetReferencePose));

	CHECK(RemapData.ShouldReinit(SourceReferencePose, TargetReferencePose));
}

TEST_CASE("UAF.RemapPoseData.ReinitIgnoresBonesAddedAfterGeneration", "[UAF][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ReferencePoseTests;

	const FName RootBoneName(TEXT("Root"));
	const FName ChildBoneName(TEXT("Child"));

	// The source skeleton has only the root bone.
	UE::UAF::FReferencePose SourceReferencePose;
	USkeletalMesh* SourceSkeletalMesh = CreateSkeletalMeshAndReferencePose({ RootBoneName, ChildBoneName }, { RootBoneName }, SourceReferencePose);

	UE::UAF::FReferencePose TargetReferencePose;
	REQUIRE(FGenerationTools::GenerateReferencePose(nullptr, CreateSkeletalMeshWithSkeleton({ RootBoneName, ChildBoneName }), TargetReferencePose));

	// A game thread generation can add the child bone to the source skeleton in the middle of a frame.
	// The registry updates the source pose only at the start of the next frame, so the pose does not have the new skeleton bone index yet.
	REQUIRE(SourceSkeletalMesh->GetSkeleton()->MergeAllBonesToBoneTree(SourceSkeletalMesh));
	REQUIRE(SourceReferencePose.GetSkeletonBoneIndexToLODBoneIndexMap().Num() == 1);

	FRemapPoseData RemapData;
	RemapData.Reinit(SourceReferencePose, TargetReferencePose);

	// Only the root bone maps, until the update gives the source pose the skeleton bone index of the child bone.
	REQUIRE(RemapData.SourceToTargetBoneIndexMapPerLOD.Num() == 1);
	REQUIRE(RemapData.SourceToTargetBoneIndexMapPerLOD[0].Num() == 1);
	CHECK(RemapData.SourceToTargetBoneIndexMapPerLOD[0][0].BoneIndexMap.Num() == 1);
}

// A virtual bone removal makes the target mesh shorter, and a target pose that the registry cannot update keeps its old mesh bone indices.
// Reinit must not read the target mesh with those indices.

TEST_CASE("UAF.RemapPoseData.ReinitSkipsTargetBoneMissingFromTargetMesh", "[UAF][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ReferencePoseTests;

	const FName RootBoneName(TEXT("Root"));
	const FName ChildBoneName(TEXT("Child"));

	UE::UAF::FReferencePose SourceReferencePose;
	REQUIRE(FGenerationTools::GenerateReferencePose(nullptr, CreateSkeletalMeshWithSkeleton({ RootBoneName, ChildBoneName }), SourceReferencePose));

	UE::UAF::FReferencePose TargetReferencePose;
	USkeletalMesh* TargetSkeletalMesh = CreateSkeletalMeshWithSkeleton({ RootBoneName, ChildBoneName });
	REQUIRE(FGenerationTools::GenerateReferencePose(nullptr, TargetSkeletalMesh, TargetReferencePose));

	// Remove the last bone from the target mesh after the generation, as a virtual bone removal does.
	{
		FReferenceSkeletonModifier RefSkeletonModifier(TargetSkeletalMesh->GetRefSkeleton(), nullptr);
		RefSkeletonModifier.Remove(ChildBoneName, true);
	}
	REQUIRE(TargetSkeletalMesh->GetRefSkeleton().GetNum() == 1);
	REQUIRE(TargetReferencePose.GetLODBoneIndexToMeshBoneIndexMap(0).Num() == 2);

	FRemapPoseData RemapData;
	RemapData.Reinit(SourceReferencePose, TargetReferencePose);

	// Only the root bone maps.
	REQUIRE(RemapData.SourceToTargetBoneIndexMapPerLOD.Num() == 1);
	REQUIRE(RemapData.SourceToTargetBoneIndexMapPerLOD[0].Num() == 1);
	REQUIRE(RemapData.SourceToTargetBoneIndexMapPerLOD[0][0].BoneIndexMap.Num() == 1);
	CHECK(RemapData.SourceToTargetBoneIndexMapPerLOD[0][0].BoneIndexMap[0].TargetBoneIndex == 0);
}

// The skeleton bone indices of a pose are not indices into the mesh, and a skeleton can have another bone order or miss mesh bones.
// RemapAttributes must get the bone name of a source attribute through its mesh bone index.

TEST_CASE("UAF.RemapPoseData.RemapAttributesOnBoneMissingFromSourceSkeleton", "[UAF][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ReferencePoseTests;
	using namespace UE::UAF::RemapPoseDataTests;

	const FName RootBoneName(TEXT("Root"));
	const FName ChildBoneName(TEXT("Child"));

	// The source skeleton does not have the child bone, so the source pose maps the child bone to INVALID_BONE_INDEX.
	UE::UAF::FReferencePose SourceReferencePose;
	CreateSkeletalMeshAndReferencePose({ RootBoneName, ChildBoneName }, { RootBoneName }, SourceReferencePose);
	REQUIRE(SourceReferencePose.GetSkeletonBoneIndexFromLODBoneIndex(SourceReferencePose.GetLODBoneIndexFromMeshBoneIndex(1)) == INVALID_BONE_INDEX);

	UE::UAF::FReferencePose TargetReferencePose;
	REQUIRE(FGenerationTools::GenerateReferencePose(nullptr, CreateSkeletalMeshWithSkeleton({ RootBoneName, ChildBoneName }), TargetReferencePose));

	// The source mesh has the child bone, so the attribute keeps its bone.
	CHECK(RemapAttributeOnMeshBone(SourceReferencePose, TargetReferencePose, 1) == TargetReferencePose.GetLODBoneIndexFromMeshBoneIndex(1));
}

TEST_CASE("UAF.RemapPoseData.RemapAttributesMapsBonesByMeshBoneName", "[UAF][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::RemapPoseDataTests;

	const FName RootBoneName(TEXT("Root"));
	const FName FirstBoneName(TEXT("First"));
	const FName SecondBoneName(TEXT("Second"));

	// The meshes have the bones in this order.
	// A skeleton with the other order gives each bone another index in the skeleton than in the mesh.
	const TArray<FName> MeshBoneNames = { RootBoneName, FirstBoneName, SecondBoneName };
	const TArray<FName> SwappedBoneNames = { RootBoneName, SecondBoneName, FirstBoneName };

	UE::UAF::FReferencePose SourceReferencePose;
	UE::UAF::FReferencePose TargetReferencePose;

	SECTION("Source skeleton order differs from the source mesh")
	{
		GenerateReferencePoseWithSkeletonOrder(MeshBoneNames, SwappedBoneNames, SourceReferencePose);
		GenerateReferencePoseWithSkeletonOrder(MeshBoneNames, MeshBoneNames, TargetReferencePose);
	}

	SECTION("Target skeleton order differs from the target mesh")
	{
		GenerateReferencePoseWithSkeletonOrder(MeshBoneNames, MeshBoneNames, SourceReferencePose);
		GenerateReferencePoseWithSkeletonOrder(MeshBoneNames, SwappedBoneNames, TargetReferencePose);
	}

	// The attribute on the first bone of the source must land on the first bone of the target.
	const FBoneIndexType FirstMeshBoneIndex = 1;
	REQUIRE(TargetReferencePose.GetLODBoneIndexFromMeshBoneIndex(1) != TargetReferencePose.GetLODBoneIndexFromMeshBoneIndex(2));
	CHECK(RemapAttributeOnMeshBone(SourceReferencePose, TargetReferencePose, FirstMeshBoneIndex) == TargetReferencePose.GetLODBoneIndexFromMeshBoneIndex(FirstMeshBoneIndex));
}

TEST_CASE("UAF.RemapPoseData.RemapAttributesDropsBoneMissingFromTargetMesh", "[UAF][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ReferencePoseTests;
	using namespace UE::UAF::RemapPoseDataTests;

	const FName RootBoneName(TEXT("Root"));
	const FName ChildBoneName(TEXT("Child"));

	UE::UAF::FReferencePose SourceReferencePose;
	REQUIRE(FGenerationTools::GenerateReferencePose(nullptr, CreateSkeletalMeshWithSkeleton({ RootBoneName, ChildBoneName }), SourceReferencePose));

	// The target mesh does not have the child bone.
	UE::UAF::FReferencePose TargetReferencePose;
	REQUIRE(FGenerationTools::GenerateReferencePose(nullptr, CreateSkeletalMeshWithSkeleton({ RootBoneName }), TargetReferencePose));

	CHECK(RemapAttributeOnMeshBone(SourceReferencePose, TargetReferencePose, 1) == INDEX_NONE);
	CHECK(RemapAttributeOnMeshBone(SourceReferencePose, TargetReferencePose, 0) == TargetReferencePose.GetLODBoneIndexFromMeshBoneIndex(0));
}

// A virtual bone removal makes the source mesh shorter.
// A source pose that the registry cannot update keeps its old mesh bone indices, so RemapAttributes must skip the bones that the source mesh no longer has.
TEST_CASE("UAF.RemapPoseData.RemapAttributesSkipsBoneMissingFromSourceMesh", "[UAF][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ReferencePoseTests;
	using namespace UE::UAF::RemapPoseDataTests;

	const FName RootBoneName(TEXT("Root"));
	const FName ChildBoneName(TEXT("Child"));

	UE::UAF::FReferencePose SourceReferencePose;
	USkeletalMesh* SourceSkeletalMesh = CreateSkeletalMeshWithSkeleton({ RootBoneName, ChildBoneName });
	REQUIRE(FGenerationTools::GenerateReferencePose(nullptr, SourceSkeletalMesh, SourceReferencePose));

	UE::UAF::FReferencePose TargetReferencePose;
	REQUIRE(FGenerationTools::GenerateReferencePose(nullptr, CreateSkeletalMeshWithSkeleton({ RootBoneName, ChildBoneName }), TargetReferencePose));

	// Remove the last bone from the source mesh after the generation, as a virtual bone removal does.
	{
		FReferenceSkeletonModifier RefSkeletonModifier(SourceSkeletalMesh->GetRefSkeleton(), nullptr);
		RefSkeletonModifier.Remove(ChildBoneName, true);
	}
	REQUIRE(SourceSkeletalMesh->GetRefSkeleton().GetNum() == 1);
	REQUIRE(SourceReferencePose.GetLODBoneIndexToMeshBoneIndexMap(0).Num() == 2);

	CHECK(RemapAttributeOnMeshBone(SourceReferencePose, TargetReferencePose, 1) == INDEX_NONE);
	CHECK(RemapAttributeOnMeshBone(SourceReferencePose, TargetReferencePose, 0) == TargetReferencePose.GetLODBoneIndexFromMeshBoneIndex(0));
}

// A virtual bone removal can also move the later mesh bones to lower mesh bone indices.
// An old mesh bone index of a source pose that the registry cannot update can then name another bone, so RemapAttributes must skip that bone.
TEST_CASE("UAF.RemapPoseData.RemapAttributesSkipsBoneMovedInSourceMesh", "[UAF][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::RemapPoseDataTests;

	const FName RootBoneName(TEXT("Root"));
	const FName ChildBoneName(TEXT("Child"));
	const FName FirstBoneName(TEXT("First"));
	const FName SecondBoneName(TEXT("Second"));

	UE::UAF::FReferencePose SourceReferencePose;
	USkeletalMesh* SourceSkeletalMesh = CreateFlatSkeletalMeshWithSkeleton({ RootBoneName, ChildBoneName, FirstBoneName, SecondBoneName });
	REQUIRE(FGenerationTools::GenerateReferencePose(nullptr, SourceSkeletalMesh, SourceReferencePose));

	UE::UAF::FReferencePose TargetReferencePose;
	REQUIRE(FGenerationTools::GenerateReferencePose(nullptr, CreateFlatSkeletalMeshWithSkeleton({ RootBoneName, ChildBoneName, FirstBoneName, SecondBoneName }), TargetReferencePose));

	// Mesh bone 2 of the source pose is the first bone, and the source mesh now has the second bone at that index.
	RemoveMeshBone(*SourceSkeletalMesh, FirstBoneName);
	REQUIRE(SourceSkeletalMesh->GetRefSkeleton().GetBoneName(2) == SecondBoneName);

	CHECK(RemapAttributeOnMeshBone(SourceReferencePose, TargetReferencePose, 2) == INDEX_NONE);
	CHECK(RemapAttributeOnMeshBone(SourceReferencePose, TargetReferencePose, 1) == TargetReferencePose.GetLODBoneIndexFromMeshBoneIndex(1));
}

// An old mesh bone index of a target pose that the registry cannot update can name another bone, so Reinit must skip that target bone.
TEST_CASE("UAF.RemapPoseData.ReinitSkipsTargetBoneMovedInTargetMesh", "[UAF][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::RemapPoseDataTests;

	const FName RootBoneName(TEXT("Root"));
	const FName ChildBoneName(TEXT("Child"));
	const FName FirstBoneName(TEXT("First"));
	const FName SecondBoneName(TEXT("Second"));

	UE::UAF::FReferencePose SourceReferencePose;
	REQUIRE(FGenerationTools::GenerateReferencePose(nullptr, CreateFlatSkeletalMeshWithSkeleton({ RootBoneName, ChildBoneName, FirstBoneName, SecondBoneName }), SourceReferencePose));

	UE::UAF::FReferencePose TargetReferencePose;
	USkeletalMesh* TargetSkeletalMesh = CreateFlatSkeletalMeshWithSkeleton({ RootBoneName, ChildBoneName, FirstBoneName, SecondBoneName });
	REQUIRE(FGenerationTools::GenerateReferencePose(nullptr, TargetSkeletalMesh, TargetReferencePose));

	// Mesh bone 2 of the target pose is the first bone, and the target mesh now has the second bone at that index.
	RemoveMeshBone(*TargetSkeletalMesh, FirstBoneName);
	REQUIRE(TargetSkeletalMesh->GetRefSkeleton().GetBoneName(2) == SecondBoneName);

	FRemapPoseData RemapData;
	RemapData.Reinit(SourceReferencePose, TargetReferencePose);

	// Only the root bone and the child bone keep their mesh bone indices, so only they map.
	REQUIRE(RemapData.SourceToTargetBoneIndexMapPerLOD.Num() == 1);
	REQUIRE(RemapData.SourceToTargetBoneIndexMapPerLOD[0].Num() == 1);
	CHECK(RemapData.SourceToTargetBoneIndexMapPerLOD[0][0].BoneIndexMap.Num() == 2);
}

// A virtual bone removal moves the later virtual bones of the skeleton to lower skeleton bone indices.
// A source pose that the registry cannot update keeps the skeleton bone indices from its generation, so Reinit must skip a source bone whose skeleton bone index changed.
TEST_CASE("UAF.RemapPoseData.ReinitSkipsSourceBoneMovedInSourceSkeleton", "[UAF][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ReferencePoseTests;
	using namespace UE::UAF::RemapPoseDataTests;

	const FName RootBoneName(TEXT("Root"));
	const FName ChildBoneName(TEXT("Child"));
	const FName FirstVirtualBoneName(TEXT("VB First"));
	const FName SecondVirtualBoneName(TEXT("VB Second"));

	// The skeleton adds each virtual bone to the meshes that use it.
	UE::UAF::FReferencePose SourceReferencePose;
	USkeletalMesh* SourceSkeletalMesh = CreateSkeletalMeshWithSkeleton({ RootBoneName, ChildBoneName });
	USkeleton* SourceSkeleton = SourceSkeletalMesh->GetSkeleton();
	REQUIRE(SourceSkeleton->AddNewNamedVirtualBone(RootBoneName, ChildBoneName, FirstVirtualBoneName));
	REQUIRE(SourceSkeleton->AddNewNamedVirtualBone(ChildBoneName, RootBoneName, SecondVirtualBoneName));
	REQUIRE(FGenerationTools::GenerateReferencePose(nullptr, SourceSkeletalMesh, SourceReferencePose));
	REQUIRE(SourceReferencePose.GetSkeletonBoneIndexToLODBoneIndexMap().Num() == 4);

	UE::UAF::FReferencePose TargetReferencePose;
	REQUIRE(FGenerationTools::GenerateReferencePose(nullptr, CreateFlatSkeletalMeshWithSkeleton({ RootBoneName, ChildBoneName, FirstVirtualBoneName, SecondVirtualBoneName }), TargetReferencePose));

	// The source skeleton now has SecondVirtualBoneName at skeleton bone index 2, where the source pose still has FirstVirtualBoneName.
	SourceSkeleton->RemoveVirtualBones({ FirstVirtualBoneName });
	REQUIRE(SourceSkeleton->GetReferenceSkeleton().FindBoneIndex(SecondVirtualBoneName) == 2);

	FRemapPoseData RemapData;
	RemapData.Reinit(SourceReferencePose, TargetReferencePose);

	// Only the root bone and the child bone keep their skeleton bone indices, so only they map.
	REQUIRE(RemapData.SourceToTargetBoneIndexMapPerLOD.Num() == 1);
	REQUIRE(RemapData.SourceToTargetBoneIndexMapPerLOD[0].Num() == 1);
	const TArray<FRemappedBone>& BoneIndexMap = RemapData.SourceToTargetBoneIndexMapPerLOD[0][0].BoneIndexMap;
	REQUIRE(BoneIndexMap.Num() == 2);
	CHECK(GetLODBoneName(SourceReferencePose, BoneIndexMap[0].SourceBoneIndex) == RootBoneName);
	CHECK(GetLODBoneName(SourceReferencePose, BoneIndexMap[1].SourceBoneIndex) == ChildBoneName);
}

// A target pose that the registry cannot update keeps its old mesh bone indices.
// RemapAttributes must find the target bone through the name map of the target pose, which matches its LOD bones, and not through the current target mesh.
TEST_CASE("UAF.RemapPoseData.RemapAttributesMapsBoneMovedInTargetMesh", "[UAF][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::RemapPoseDataTests;

	const FName RootBoneName(TEXT("Root"));
	const FName ChildBoneName(TEXT("Child"));
	const FName FirstBoneName(TEXT("First"));
	const FName SecondBoneName(TEXT("Second"));

	UE::UAF::FReferencePose SourceReferencePose;
	REQUIRE(FGenerationTools::GenerateReferencePose(nullptr, CreateFlatSkeletalMeshWithSkeleton({ RootBoneName, ChildBoneName, FirstBoneName, SecondBoneName }), SourceReferencePose));

	UE::UAF::FReferencePose TargetReferencePose;
	USkeletalMesh* TargetSkeletalMesh = CreateFlatSkeletalMeshWithSkeleton({ RootBoneName, ChildBoneName, FirstBoneName, SecondBoneName });
	REQUIRE(FGenerationTools::GenerateReferencePose(nullptr, TargetSkeletalMesh, TargetReferencePose));

	// The target mesh now has SecondBoneName at mesh bone index 2, where the target pose still has FirstBoneName.
	RemoveMeshBone(*TargetSkeletalMesh, FirstBoneName);
	REQUIRE(TargetSkeletalMesh->GetRefSkeleton().GetBoneName(2) == SecondBoneName);

	CHECK(RemapAttributeOnMeshBone(SourceReferencePose, TargetReferencePose, 3) == TargetReferencePose.GetLODBoneIndexFromMeshBoneIndex(3));
}

// The name checks of RemapAttributes run in all builds, so they must keep every bone of poses that match their meshes.
// The two meshes have different bone orders, and LOD1 of each mesh leaves out another bone, so the LOD bone indices differ from the mesh bone indices.
TEST_CASE("UAF.RemapPoseData.RemapAttributesMapsEveryBoneOfValidPoses", "[UAF][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::RemapPoseDataTests;

	const FName RootBoneName(TEXT("Root"));
	const FName ABoneName(TEXT("A"));
	const FName BBoneName(TEXT("B"));
	const FName CBoneName(TEXT("C"));

	UE::UAF::FReferencePose SourceReferencePose;
	REQUIRE(FGenerationTools::GenerateReferencePose(nullptr, CreateTwoLODSkeletalMeshWithSkeleton({ RootBoneName, ABoneName, BBoneName, CBoneName }, { RootBoneName, BBoneName, CBoneName }), SourceReferencePose));

	UE::UAF::FReferencePose TargetReferencePose;
	REQUIRE(FGenerationTools::GenerateReferencePose(nullptr, CreateTwoLODSkeletalMeshWithSkeleton({ RootBoneName, CBoneName, ABoneName, BBoneName }, { RootBoneName, ABoneName, BBoneName }), TargetReferencePose));

	// The fixture must give LOD bone indices that differ from the mesh bone indices.
	REQUIRE(SourceReferencePose.GetLODBoneIndexFromMeshBoneIndex(2) == 1);
	REQUIRE(TargetReferencePose.GetLODBoneIndexFromMeshBoneIndex(1) == 3);

	const FReferenceSkeleton& SourceRefSkeleton = SourceReferencePose.SkeletalMesh->GetRefSkeleton();
	const FReferenceSkeleton& TargetRefSkeleton = TargetReferencePose.SkeletalMesh->GetRefSkeleton();
	auto GetTargetLODBoneIndex = [&TargetReferencePose, &TargetRefSkeleton](FName BoneName)
	{
		return static_cast<int32>(TargetReferencePose.GetLODBoneIndexFromMeshBoneIndex(static_cast<FBoneIndexType>(TargetRefSkeleton.FindBoneIndex(BoneName))));
	};

	SECTION("LOD0")
	{
		for (int32 SourceMeshBoneIndex = 0; SourceMeshBoneIndex < SourceRefSkeleton.GetNum(); ++SourceMeshBoneIndex)
		{
			INFO("Source mesh bone " << SourceMeshBoneIndex);
			CHECK(RemapAttributeOnMeshBone(SourceReferencePose, TargetReferencePose, static_cast<FBoneIndexType>(SourceMeshBoneIndex)) == GetTargetLODBoneIndex(SourceRefSkeleton.GetBoneName(SourceMeshBoneIndex)));
		}
	}

	SECTION("LOD1")
	{
		// LOD1 of the source leaves out A, and LOD1 of the target leaves out C.
		constexpr int32 LODLevel = 1;
		CHECK(RemapAttributeOnMeshBone(SourceReferencePose, TargetReferencePose, static_cast<FBoneIndexType>(SourceRefSkeleton.FindBoneIndex(RootBoneName)), LODLevel) == GetTargetLODBoneIndex(RootBoneName));
		CHECK(RemapAttributeOnMeshBone(SourceReferencePose, TargetReferencePose, static_cast<FBoneIndexType>(SourceRefSkeleton.FindBoneIndex(BBoneName)), LODLevel) == GetTargetLODBoneIndex(BBoneName));
		CHECK(RemapAttributeOnMeshBone(SourceReferencePose, TargetReferencePose, static_cast<FBoneIndexType>(SourceRefSkeleton.FindBoneIndex(ABoneName)), LODLevel) == INDEX_NONE);
		CHECK(RemapAttributeOnMeshBone(SourceReferencePose, TargetReferencePose, static_cast<FBoneIndexType>(SourceRefSkeleton.FindBoneIndex(CBoneName)), LODLevel) == INDEX_NONE);
	}
}

// The name checks of Reinit run in all builds, so they must keep every bone of poses that match their meshes.
TEST_CASE("UAF.RemapPoseData.ReinitMapsEveryBoneOfValidPoses", "[UAF][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::RemapPoseDataTests;

	const FName RootBoneName(TEXT("Root"));
	const FName ABoneName(TEXT("A"));
	const FName BBoneName(TEXT("B"));
	const FName CBoneName(TEXT("C"));

	UE::UAF::FReferencePose SourceReferencePose;
	REQUIRE(FGenerationTools::GenerateReferencePose(nullptr, CreateTwoLODSkeletalMeshWithSkeleton({ RootBoneName, ABoneName, BBoneName, CBoneName }, { RootBoneName, BBoneName, CBoneName }), SourceReferencePose));

	UE::UAF::FReferencePose TargetReferencePose;
	REQUIRE(FGenerationTools::GenerateReferencePose(nullptr, CreateTwoLODSkeletalMeshWithSkeleton({ RootBoneName, CBoneName, ABoneName, BBoneName }, { RootBoneName, ABoneName, BBoneName }), TargetReferencePose));

	FRemapPoseData RemapData;
	RemapData.Reinit(SourceReferencePose, TargetReferencePose);
	REQUIRE(RemapData.SourceToTargetBoneIndexMapPerLOD.Num() == 2);

	// The expected number of mapped bones for each source LOD and target LOD.
	// LOD1 of the source leaves out A, and LOD1 of the target leaves out C.
	const int32 ExpectedNumMappedBones[2][2] = { { 4, 3 }, { 3, 2 } };

	for (int32 SourceLODLevel = 0; SourceLODLevel < 2; ++SourceLODLevel)
	{
		REQUIRE(RemapData.SourceToTargetBoneIndexMapPerLOD[SourceLODLevel].Num() == 2);
		for (int32 TargetLODLevel = 0; TargetLODLevel < 2; ++TargetLODLevel)
		{
			INFO("Source LOD " << SourceLODLevel << ", target LOD " << TargetLODLevel);
			const TArray<FRemappedBone>& BoneIndexMap = RemapData.SourceToTargetBoneIndexMapPerLOD[SourceLODLevel][TargetLODLevel].BoneIndexMap;
			CHECK(BoneIndexMap.Num() == ExpectedNumMappedBones[SourceLODLevel][TargetLODLevel]);

			// Each mapped pair must name the same bone.
			for (const FRemappedBone& RemappedBone : BoneIndexMap)
			{
				CHECK(GetLODBoneName(SourceReferencePose, static_cast<FBoneIndexType>(RemappedBone.SourceBoneIndex)) == GetLODBoneName(TargetReferencePose, static_cast<FBoneIndexType>(RemappedBone.TargetBoneIndex)));
			}
		}
	}
}
