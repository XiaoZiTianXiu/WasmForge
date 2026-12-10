// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "TestHarness.h"

#include "Animation/BuiltInAttributeTypes.h"
#include "Animation/Skeleton.h"
#include "Animation/SkeletonRemapping.h"
#include "Engine/SkeletalMesh.h"
#include "GenerationTools.h"
#include "Graph/RigUnit_AnimNextRetargetPose.h"
#include "LODPose.h"
#include "ReferencePose.h"
#include "ReferencePoseTestUtils.h"
#include "RemapPoseData.h"
#include "RemapPoseDataPool.h"
#include "RetargetingTools.h"
#include "UAF/ValueRuntime/PoseValueBundleRetargetingTools.h"
#include "UAF/ValueRuntime/Transformers/TransformerTestUtil.h"

#include <catch2/catch_test_macros.hpp>

// Regression coverage for UE-305872.
//
// A reference pose stores skeleton bone indices, which change when the skeleton hierarchy changes.
// The systems that hold a pose run their initialization once, so FGenerationTools::UpdateSkeletonBoneIndices updates the pose in place.
// The caches built from a pose compare its serial number to detect the update, or a new pose at the same address.

TEST_CASE("UAF.UpdateSkeletonBoneIndices.MapsBoneAddedToSkeleton", "[UAF][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ReferencePoseTests;

	const FName RootBoneName(TEXT("Root"));
	const FName ChildBoneName(TEXT("Child"));

	UE::UAF::FReferencePose ReferencePose;
	USkeletalMesh* SkeletalMesh = CreateSkeletalMeshAndReferencePose({ RootBoneName, ChildBoneName }, { RootBoneName }, ReferencePose);
	USkeleton* Skeleton = SkeletalMesh->GetSkeleton();

	const FBoneIndexType ChildLODBoneIndex = ReferencePose.GetLODBoneIndexFromMeshBoneIndex(1);
	const int32 NumLODBones = ReferencePose.GetNumBonesForLOD(0);
	const uint32 SerialNumber = ReferencePose.GetSerialNumber();
	REQUIRE(ReferencePose.GetSkeletonBoneIndexFromLODBoneIndex(ChildLODBoneIndex) == INVALID_BONE_INDEX);

	// Change the skeleton hierarchy after the generation.
	REQUIRE(Skeleton->MergeAllBonesToBoneTree(SkeletalMesh));
	REQUIRE(Skeleton->GetReferenceSkeleton().GetNum() == 2);
	const FBoneIndexType ChildSkeletonBoneIndex = static_cast<FBoneIndexType>(Skeleton->GetReferenceSkeleton().FindBoneIndex(ChildBoneName));

	REQUIRE(FGenerationTools::UpdateSkeletonBoneIndices(ReferencePose));

	CHECK(ReferencePose.GetSerialNumber() != SerialNumber);
	CHECK(ReferencePose.GetSkeletonBoneIndexFromLODBoneIndex(ChildLODBoneIndex) == ChildSkeletonBoneIndex);

	// GetLODBoneIndexFromSkeletonBoneIndex fails a check for an index out of range, and the check stops the whole run.
	REQUIRE(ChildSkeletonBoneIndex < ReferencePose.GetSkeletonBoneIndexToLODBoneIndexMap().Num());
	CHECK(ReferencePose.GetLODBoneIndexFromSkeletonBoneIndex(ChildSkeletonBoneIndex) == ChildLODBoneIndex);

	// The LOD bones come from the mesh, so they do not change.
	CHECK(ReferencePose.GetNumBonesForLOD(0) == NumLODBones);
	CHECK(ReferencePose.GetLODBoneIndexFromMeshBoneIndex(1) == ChildLODBoneIndex);
}

TEST_CASE("UAF.UpdateSkeletonBoneIndices.IgnoresEmptyPose", "[UAF][unit][MustPass]")
{
	UE::UAF::FReferencePose ReferencePose;
	CHECK_FALSE(UE::UAF::FGenerationTools::UpdateSkeletonBoneIndices(ReferencePose));
	CHECK(ReferencePose.GetSerialNumber() == 0);
}

TEST_CASE("UAF.UpdateSkeletonBoneIndices.IgnoresUnsupportedPose", "[UAF][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ReferencePoseTests;

	const FName RootBoneName(TEXT("Root"));
	const FName ChildBoneName(TEXT("Child"));

	UE::UAF::FReferencePose ReferencePose;
	USkeletalMesh* SkeletalMesh = CreateSkeletalMeshAndReferencePose({ RootBoneName, ChildBoneName }, { RootBoneName }, ReferencePose);
	const uint32 SerialNumber = ReferencePose.GetSerialNumber();
	const FBoneIndexType ChildLODBoneIndex = ReferencePose.GetLODBoneIndexFromMeshBoneIndex(1);

	SECTION("No skeleton")
	{
		ReferencePose.Skeleton = nullptr;
		CHECK_FALSE(FGenerationTools::UpdateSkeletonBoneIndices(ReferencePose));
		CHECK(ReferencePose.GetSerialNumber() == SerialNumber);
	}

	SECTION("No skeletal mesh")
	{
		ReferencePose.SkeletalMesh = nullptr;
		CHECK_FALSE(FGenerationTools::UpdateSkeletonBoneIndices(ReferencePose));
		CHECK(ReferencePose.GetSerialNumber() == SerialNumber);
	}

	SECTION("Not a fast path pose")
	{
		ReferencePose.GenerationFlags = EReferencePoseGenerationFlags::None;
		CHECK_FALSE(FGenerationTools::UpdateSkeletonBoneIndices(ReferencePose));
		CHECK(ReferencePose.GetSerialNumber() == SerialNumber);
	}

	SECTION("No LOD bone maps")
	{
		ReferencePose.LODBoneIndexToMeshBoneIndexMapPerLOD.Reset();
		CHECK_FALSE(FGenerationTools::UpdateSkeletonBoneIndices(ReferencePose));
		CHECK(ReferencePose.GetSerialNumber() == SerialNumber);
	}

	SECTION("No skeleton bone maps")
	{
		ReferencePose.LODBoneIndexToSkeletonBoneIndexMapPerLOD.Reset();
		CHECK_FALSE(FGenerationTools::UpdateSkeletonBoneIndices(ReferencePose));
		CHECK(ReferencePose.GetSerialNumber() == SerialNumber);
	}

	SECTION("Mesh bones changed after the generation")
	{
		// A virtual bone edit rebuilds the bones of the mesh, so the mesh bone indices of the pose no longer match the mesh.
		{
			FReferenceSkeletonModifier RefSkeletonModifier(SkeletalMesh->GetRefSkeleton(), nullptr);
			RefSkeletonModifier.Add(FMeshBoneInfo(TEXT("Extra"), TEXT("Extra"), 0), FTransform::Identity);
		}

		// Add the child bone to the skeleton, so that an update that writes the pose would map the child bone.
		REQUIRE(SkeletalMesh->GetSkeleton()->MergeAllBonesToBoneTree(CreateSkeletalMesh({ RootBoneName, ChildBoneName })));

		CHECK_FALSE(FGenerationTools::UpdateSkeletonBoneIndices(ReferencePose));
		CHECK(ReferencePose.GetSerialNumber() == SerialNumber);
		CHECK(ReferencePose.GetSkeletonBoneIndexFromLODBoneIndex(ChildLODBoneIndex) == INVALID_BONE_INDEX);
	}

	SECTION("Mesh bone renamed after the generation")
	{
		// A virtual bone rename keeps the number of mesh bones, so only the bone names show the change.
		const FName RenamedBoneName(TEXT("Renamed"));
		{
			FReferenceSkeletonModifier RefSkeletonModifier(SkeletalMesh->GetRefSkeleton(), nullptr);
			RefSkeletonModifier.Rename(ChildBoneName, RenamedBoneName);
		}

		REQUIRE(SkeletalMesh->GetSkeleton()->MergeAllBonesToBoneTree(CreateSkeletalMesh({ RootBoneName, ChildBoneName })));

		CHECK_FALSE(FGenerationTools::UpdateSkeletonBoneIndices(ReferencePose));
		CHECK(ReferencePose.GetSerialNumber() == SerialNumber);
		CHECK(ReferencePose.GetSkeletonBoneIndexFromLODBoneIndex(ChildLODBoneIndex) == INVALID_BONE_INDEX);
	}

	SECTION("Mesh uses another skeleton")
	{
		// The caches of the pose read the skeleton of the mesh, so an update must not pair the mesh bones with the old skeleton of the pose.
		USkeleton* Skeleton = SkeletalMesh->GetSkeleton();
		USkeleton* OtherSkeleton = NewObject<USkeleton>(GetTransientPackage());
		REQUIRE(OtherSkeleton->MergeAllBonesToBoneTree(CreateSkeletalMesh({ RootBoneName, ChildBoneName })));
		SkeletalMesh->SetSkeleton(OtherSkeleton);

		// Add the child bone to the old skeleton, so that an update that writes the pose would map the child bone.
		REQUIRE(Skeleton->MergeAllBonesToBoneTree(CreateSkeletalMesh({ RootBoneName, ChildBoneName })));

		CHECK_FALSE(FGenerationTools::UpdateSkeletonBoneIndices(ReferencePose));
		CHECK(ReferencePose.GetSerialNumber() == SerialNumber);
		CHECK(ReferencePose.GetSkeletonBoneIndexFromLODBoneIndex(ChildLODBoneIndex) == INVALID_BONE_INDEX);
	}

	SECTION("Mesh has no skeleton")
	{
		USkeleton* Skeleton = SkeletalMesh->GetSkeleton();
		SkeletalMesh->SetSkeleton(nullptr);

		REQUIRE(Skeleton->MergeAllBonesToBoneTree(CreateSkeletalMesh({ RootBoneName, ChildBoneName })));

		CHECK_FALSE(FGenerationTools::UpdateSkeletonBoneIndices(ReferencePose));
		CHECK(ReferencePose.GetSerialNumber() == SerialNumber);
		CHECK(ReferencePose.GetSkeletonBoneIndexFromLODBoneIndex(ChildLODBoneIndex) == INVALID_BONE_INDEX);
	}
}

TEST_CASE("UAF.RemapPoseData.RebuildsAfterSkeletonUpdate", "[UAF][unit][MustPass]")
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

	// Only the root bone maps, because the source skeleton does not have the child bone.
	{
		const FRemapPoseData& RemapData = FRemapPoseDataPool::Get().GetRemapData(SourceReferencePose, TargetReferencePose);
		REQUIRE(RemapData.SourceToTargetBoneIndexMapPerLOD.Num() == 1);
		REQUIRE(RemapData.SourceToTargetBoneIndexMapPerLOD[0].Num() == 1);
		CHECK(RemapData.SourceToTargetBoneIndexMapPerLOD[0][0].BoneIndexMap.Num() == 1);
	}

	// Add the child bone to the source skeleton, and update the source pose in place.
	REQUIRE(SourceSkeletalMesh->GetSkeleton()->MergeAllBonesToBoneTree(SourceSkeletalMesh));
	REQUIRE(FGenerationTools::UpdateSkeletonBoneIndices(SourceReferencePose));

	// The pool must rebuild the mapping, even though the poses keep their address and their mesh.
	{
		const FRemapPoseData& RemapData = FRemapPoseDataPool::Get().GetRemapData(SourceReferencePose, TargetReferencePose);
		REQUIRE(RemapData.SourceToTargetBoneIndexMapPerLOD.Num() == 1);
		REQUIRE(RemapData.SourceToTargetBoneIndexMapPerLOD[0].Num() == 1);

		// Reinit adds the target LOD bones in order, so the child bone is the second entry.
		const TArray<FRemappedBone>& BoneIndexMap = RemapData.SourceToTargetBoneIndexMapPerLOD[0][0].BoneIndexMap;
		REQUIRE(BoneIndexMap.Num() == 2);
		CHECK(BoneIndexMap[1].SourceBoneIndex == SourceReferencePose.GetLODBoneIndexFromMeshBoneIndex(1));
		CHECK(BoneIndexMap[1].TargetBoneIndex == TargetReferencePose.GetLODBoneIndexFromMeshBoneIndex(1));
	}
}

TEST_CASE("UAF.PoseValueBundleRetarget.RebuildsAfterSkeletonUpdate", "[UAF][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ReferencePoseTests;

	// The set binding helper uses fixed object names, so remove its objects before the next test creates them again.
	ON_SCOPE_EXIT{ CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS); };

	const FName RootBoneName(TEXT("Root"));
	const FName ChildBoneName(TEXT("Child"));

	// The target skeleton reads the retarget modes from the source skeleton.
	// The retarget data then reads each mode through the skeleton bone index of the source pose.
	TValueOrError<TStrongObjectPtr<UAbstractSkeletonSetBinding>, FString> SetBindingResult = UE::UAF::Tests::BuildSetBinding(
		[RootBoneName, ChildBoneName](TNonNullPtr<USkeleton> TargetSkeleton)
		{
			TargetSkeleton->MergeAllBonesToBoneTree(CreateSkeletalMesh({ RootBoneName, ChildBoneName }));
			TargetSkeleton->SetUseRetargetModesFromCompatibleSkeleton(true);
		});
	REQUIRE_MESSAGE((SetBindingResult.HasError() ? *SetBindingResult.GetError() : *FString()), !SetBindingResult.HasError());

	TStrongObjectPtr<UAbstractSkeletonSetBinding> SetBinding = SetBindingResult.GetValue();
	const FUAFSetGuid SetAGuid = SetBinding->GetSetCollection()->FindSetGuid(TEXT("SetA"));
	REQUIRE(SetBinding->AddBoneToSet(RootBoneName, SetAGuid));
	REQUIRE(SetBinding->AddBoneToSet(ChildBoneName, SetAGuid));
	SetBinding->AddAttributeToSet(TEXT("TestCurve"), FFloatAnimationAttribute::StaticStruct(), SetAGuid);

	const UUAFAttributeSchema* Schema = SetBinding->GetOrAddAttributeSchema(nullptr);
	REQUIRE(Schema != nullptr);
	const FNamedSetSchema* TargetNamedSet = Schema->FindNamedSet(TEXT("SetA"));
	REQUIRE(TargetNamedSet != nullptr);
	REQUIRE(TargetNamedSet->GetUseSourceRetargetModes());

	const FTypedSetSchema* TargetBoneSet = TargetNamedSet->FindTypedSet<FBoneTransformAnimationAttribute>();
	REQUIRE(TargetBoneSet != nullptr);
	const FAttributeSetIndex ChildSetIndex = TargetBoneSet->FindIndex(ChildBoneName);
	REQUIRE(ChildSetIndex.IsValid());

	const auto HasSkeletonEntryForChild = [ChildSetIndex](const FPoseValueBundleRetargetData& RetargetData)
		{
			return RetargetData.SkeletonEntries.ContainsByPredicate([ChildSetIndex](const FPoseValueBundleRetargetData::FSkeletonEntry& Entry)
				{
					return Entry.BoneIndex == ChildSetIndex.GetInt();
				});
		};

	// The source skeleton has only the root bone, so the child bone keeps the default mode of the target.
	UE::UAF::FReferencePose SourceReferencePose;
	USkeletalMesh* SourceSkeletalMesh = CreateSkeletalMeshAndReferencePose({ RootBoneName, ChildBoneName }, { RootBoneName }, SourceReferencePose);

	FPoseValueBundleRetargetData RetargetData;
	FPoseValueBundleRetargetingTools::BuildRetargetData(SourceReferencePose, *TargetNamedSet, RetargetData);
	REQUIRE(RetargetData.IsBuiltFor(SourceReferencePose, *TargetNamedSet));
	REQUIRE_FALSE(HasSkeletonEntryForChild(RetargetData));

	// Add the child bone to the source skeleton with the Skeleton retarget mode, and update the source pose in place.
	USkeleton* SourceSkeleton = SourceSkeletalMesh->GetSkeleton();
	REQUIRE(SourceSkeleton->MergeAllBonesToBoneTree(SourceSkeletalMesh));
	SourceSkeleton->SetBoneTranslationRetargetingMode(SourceSkeleton->GetReferenceSkeleton().FindBoneIndex(ChildBoneName), EBoneTranslationRetargetingMode::Skeleton);
	REQUIRE(FGenerationTools::UpdateSkeletonBoneIndices(SourceReferencePose));

	// The retarget data stores a retarget mode for each source skeleton bone, so it is stale after the update.
	CHECK_FALSE(RetargetData.IsBuiltFor(SourceReferencePose, *TargetNamedSet));

	// The rebuild reads the mode of the child bone through its new skeleton bone index.
	FPoseValueBundleRetargetingTools::BuildRetargetData(SourceReferencePose, *TargetNamedSet, RetargetData);
	CHECK(HasSkeletonEntryForChild(RetargetData));
}

TEST_CASE("UAF.RetargetingTools.ReferencePoseRetargetSkipsBoneMissingFromSkeleton", "[UAF][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ReferencePoseTests;

	const FName RootBoneName(TEXT("Root"));
	const FName ChildBoneName(TEXT("Child"));

	// The target skeleton does not have the child bone, so the target pose maps the child bone to INVALID_BONE_INDEX.
	// An update after a bone removal from the skeleton gives the same map.
	UE::UAF::FReferencePose TargetReferencePose;
	USkeletalMesh* TargetSkeletalMesh = CreateSkeletalMeshAndReferencePose({ RootBoneName, ChildBoneName }, { RootBoneName }, TargetReferencePose);
	const USkeleton* TargetSkeleton = TargetSkeletalMesh->GetSkeleton();

	const FBoneIndexType ChildLODBoneIndex = TargetReferencePose.GetLODBoneIndexFromMeshBoneIndex(1);
	REQUIRE(TargetReferencePose.GetSkeletonBoneIndexFromLODBoneIndex(ChildLODBoneIndex) == INVALID_BONE_INDEX);

	// The retargeting table of the remapping has one entry for each target skeleton bone.
	const USkeleton* SourceSkeleton = CreateSkeletalMeshWithSkeleton({ RootBoneName, ChildBoneName })->GetSkeleton();
	const FSkeletonRemapping SkeletonRemapping(SourceSkeleton, TargetSkeleton);
	REQUIRE(SkeletonRemapping.RequiresReferencePoseRetarget());

	constexpr bool bSetRefPose = true;
	constexpr bool bAdditive = false;
	FLODPoseHeap TargetPose(TargetReferencePose, 0, bSetRefPose, bAdditive);
	REQUIRE(TargetPose.LocalTransformsView.Num() == 2);
	const FQuat ChildRotation = TargetPose.LocalTransformsView[ChildLODBoneIndex].GetRotation();

	// The retarget must skip the child bone.
	// A read of the retargeting table at INVALID_BONE_INDEX fails a check, and the check stops the whole run.
	constexpr bool bUseSourceRetargetModes = false;
	constexpr bool bDisableRetargeting = false;
	FRetargetingTools::ReferencePoseRetarget(SourceSkeleton, TargetSkeleton, SkeletonRemapping, bUseSourceRetargetModes, bDisableRetargeting, AAT_None, TargetPose);

	CHECK(TargetPose.LocalTransformsView[ChildLODBoneIndex].GetRotation().Equals(ChildRotation));
}

TEST_CASE("UAF.RetargetingTools.BuildRetargetingPairsKeepsBoneMissingFromTargetSkeleton", "[UAF][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ReferencePoseTests;

	const FName RootBoneName(TEXT("Root"));
	const FName ChildBoneName(TEXT("Child"));

	// The target skeleton does not have the child bone, so the target pose maps the child bone to INVALID_BONE_INDEX.
	UE::UAF::FReferencePose TargetReferencePose;
	USkeletalMesh* TargetSkeletalMesh = CreateSkeletalMeshAndReferencePose({ RootBoneName, ChildBoneName }, { RootBoneName }, TargetReferencePose);
	const USkeleton* TargetSkeleton = TargetSkeletalMesh->GetSkeleton();

	const int32 ChildTargetLODBoneIndex = TargetReferencePose.GetLODBoneIndexFromMeshBoneIndex(1);
	REQUIRE(TargetReferencePose.GetSkeletonBoneIndexFromLODBoneIndex(static_cast<FBoneIndexType>(ChildTargetLODBoneIndex)) == INVALID_BONE_INDEX);

	// The source skeleton has the child bone, with the Skeleton retarget mode.
	USkeletalMesh* SourceSkeletalMesh = CreateSkeletalMeshWithSkeleton({ RootBoneName, ChildBoneName });
	USkeleton* SourceSkeleton = SourceSkeletalMesh->GetSkeleton();
	const int32 ChildSourceSkeletonBoneIndex = SourceSkeleton->GetReferenceSkeleton().FindBoneIndex(ChildBoneName);
	SourceSkeleton->SetBoneTranslationRetargetingMode(ChildSourceSkeletonBoneIndex, EBoneTranslationRetargetingMode::Skeleton);

	UE::UAF::FReferencePose SourceReferencePose;
	REQUIRE(FGenerationTools::GenerateReferencePose(nullptr, SourceSkeletalMesh, SourceReferencePose));

	constexpr bool bSetRefPose = true;
	constexpr bool bAdditive = false;
	const FLODPoseHeap SourcePose(SourceReferencePose, 0, bSetRefPose, bAdditive);
	const FLODPoseHeap TargetPose(TargetReferencePose, 0, bSetRefPose, bAdditive);

	// The remap data maps the child bone, because it joins the bones through the source skeleton.
	FRemapPoseData RemapPoseData;
	RemapPoseData.Reinit(SourceReferencePose, TargetReferencePose);
	REQUIRE(RemapPoseData.SourceToTargetBoneIndexMapPerLOD.Num() == 1);
	REQUIRE(RemapPoseData.SourceToTargetBoneIndexMapPerLOD[0].Num() == 1);
	REQUIRE(RemapPoseData.SourceToTargetBoneIndexMapPerLOD[0][0].BoneIndexMap.Num() == 2);

	const auto HasSkeletonPairForChild = [&SourcePose, &TargetPose, &RemapPoseData, SourceSkeleton, TargetSkeleton, ChildTargetLODBoneIndex, ChildSourceSkeletonBoneIndex](bool bUseSourceRetargetModes)
		{
			constexpr bool bDisableRetargeting = false;
			BoneTrackArray SkeletonPairs;
			BoneTrackArray AnimScalePairs;
			BoneTrackArray AnimRelativePairs;
			BoneTrackArray OrientAndScalePairs;
			FRetargetingTools::BuildRetargetingPairs(SourcePose, TargetPose, RemapPoseData, SourceSkeleton, TargetSkeleton, bUseSourceRetargetModes, bDisableRetargeting,
				SkeletonPairs, AnimScalePairs, AnimRelativePairs, OrientAndScalePairs);

			return SkeletonPairs.ContainsByPredicate([ChildTargetLODBoneIndex, ChildSourceSkeletonBoneIndex](const BoneTrackPair& Pair)
				{
					return Pair.AtomIndex == ChildTargetLODBoneIndex && Pair.TrackIndex == ChildSourceSkeletonBoneIndex;
				});
		};

	// With the retarget modes of the source skeleton, the child bone gets a pair.
	// A pair holds a target LOD bone index and a source skeleton bone index, so it does not need the target skeleton bone.
	CHECK(HasSkeletonPairForChild(true));

	// With the retarget modes of the target skeleton, the child bone has the default Animation mode, so it gets no pair.
	CHECK_FALSE(HasSkeletonPairForChild(false));
}

TEST_CASE("UAF.RetargetPoseData.RebuildsPairsAfterSkeletonUpdate", "[UAF][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ReferencePoseTests;

	const FName RootBoneName(TEXT("Root"));
	const FName ChildBoneName(TEXT("Child"));

	// The source skeleton has only the root bone.
	UE::UAF::FReferencePose SourceReferencePose;
	USkeletalMesh* SourceSkeletalMesh = CreateSkeletalMeshAndReferencePose({ RootBoneName, ChildBoneName }, { RootBoneName }, SourceReferencePose);
	USkeleton* SourceSkeleton = SourceSkeletalMesh->GetSkeleton();

	// The target skeleton gives the child bone the Skeleton retarget mode, so a mapped child bone gets a skeleton pair.
	USkeletalMesh* TargetSkeletalMesh = CreateSkeletalMeshWithSkeleton({ RootBoneName, ChildBoneName });
	USkeleton* TargetSkeleton = TargetSkeletalMesh->GetSkeleton();
	TargetSkeleton->SetBoneTranslationRetargetingMode(TargetSkeleton->GetReferenceSkeleton().FindBoneIndex(ChildBoneName), EBoneTranslationRetargetingMode::Skeleton);

	UE::UAF::FReferencePose TargetReferencePose;
	REQUIRE(FGenerationTools::GenerateReferencePose(nullptr, TargetSkeletalMesh, TargetReferencePose));

	const int32 ChildTargetLODBoneIndex = TargetReferencePose.GetLODBoneIndexFromMeshBoneIndex(1);
	const auto HasSkeletonPairForChild = [ChildTargetLODBoneIndex](const FRetargetPoseData& InRetargetPoseData)
		{
			return InRetargetPoseData.SkeletonPairs.ContainsByPredicate([ChildTargetLODBoneIndex](const BoneTrackPair& Pair)
				{
					return Pair.AtomIndex == ChildTargetLODBoneIndex;
				});
		};

	constexpr bool bSetRefPose = true;
	constexpr bool bAdditive = false;
	const FLODPoseHeap SourcePose(SourceReferencePose, 0, bSetRefPose, bAdditive);
	const FLODPoseHeap TargetPose(TargetReferencePose, 0, bSetRefPose, bAdditive);

	constexpr bool bUseSourceRetargetModes = false;
	constexpr bool bDisableRetargeting = false;

	// The remap data does not map the child bone, because the source skeleton does not have it.
	FRetargetPoseData RetargetPoseData;
	RetargetPoseData.UpdatePairs(SourcePose, TargetPose, FRemapPoseDataPool::Get().GetRemapData(SourceReferencePose, TargetReferencePose),
		SourceSkeleton, TargetSkeleton, bUseSourceRetargetModes, bDisableRetargeting);
	REQUIRE_FALSE(HasSkeletonPairForChild(RetargetPoseData));

	// Add the child bone to the source skeleton, and update the source pose in place.
	// The LODs of the poses do not change.
	REQUIRE(SourceSkeleton->MergeAllBonesToBoneTree(SourceSkeletalMesh));
	REQUIRE(FGenerationTools::UpdateSkeletonBoneIndices(SourceReferencePose));

	// The pairs must rebuild, because the remap data now maps the child bone.
	RetargetPoseData.UpdatePairs(SourcePose, TargetPose, FRemapPoseDataPool::Get().GetRemapData(SourceReferencePose, TargetReferencePose),
		SourceSkeleton, TargetSkeleton, bUseSourceRetargetModes, bDisableRetargeting);
	CHECK(HasSkeletonPairForChild(RetargetPoseData));
}
