// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MirroringTestUtils.h"

#include "AnimOps/UAFMirrorAnimOp.h"

// The mirror anim op caches data indexed by skeleton bone, which a skeleton hierarchy change moves. The change regenerates
// the skeleton GUIDs, so the cache compares them.
//
// The up-to-date check does not look at the channel flags, so a rebuild must build the data of every channel.
// Otherwise a channel that turns on after a rebuild uses data sized for an older skeleton.

namespace UE::UAF::MirrorAnimOpCacheTests
{
	inline const FName LeftCurveName(TEXT("LeftCurve"));
	inline const FName RightCurveName(TEXT("RightCurve"));

	// Gives the tests access to the cache build, which is protected
	struct FTestMirrorAnimOp : public FUAFMirrorAnimOp
	{
		using FUAFMirrorAnimOp::EnsureCache;

		const FUAFMirrorAnimOpCache& GetCache() const
		{
			return Cache;
		}
	};

	// Creates a skeletal mesh and a skeleton with the same bones, every bone parented to the root
	USkeletalMesh* CreateSkeletalMeshWithSkeleton(TConstArrayView<FName> BoneNames)
	{
		USkeletalMesh* SkeletalMesh = MirroringTests::CreateSkeletalMesh(BoneNames);

		USkeleton* Skeleton = NewObject<USkeleton>(GetTransientPackage());
		REQUIRE(Skeleton->MergeAllBonesToBoneTree(SkeletalMesh));
		SkeletalMesh->SetSkeleton(Skeleton);

		return SkeletalMesh;
	}

	inline const FName FrontCurveName(TEXT("FrontCurve"));
	inline const FName BackCurveName(TEXT("BackCurve"));

	// Creates a mirror data table with one bone pair and one curve pair
	UMirrorDataTable* CreateMirrorDataTableWithCurves(FName CurveNameA = LeftCurveName, FName CurveNameB = RightCurveName)
	{
		UMirrorDataTable* MirrorDataTable = MirroringTests::CreateMirrorDataTable(MirroringTests::LeftBoneName, MirroringTests::RightBoneName);

		FMirrorTableRow Row;
		Row.MirrorEntryType = EMirrorRowType::Curve;

		Row.Name = CurveNameA;
		Row.MirroredName = CurveNameB;
		MirrorDataTable->AddRow(CurveNameA, Row);

		Row.Name = CurveNameB;
		Row.MirroredName = CurveNameA;
		MirrorDataTable->AddRow(CurveNameB, Row);

		return MirrorDataTable;
	}

	// Returns true if the cache pairs the two curves, in either order.
	bool HasCurvePair(const FUAFMirrorAnimOpCache& Cache, FName CurveNameA, FName CurveNameB)
	{
		return Cache.MirrorCurvePairs.ContainsByPredicate([CurveNameA, CurveNameB](const TPair<FName, FName>& Pair)
			{
				return (Pair.Key == CurveNameA && Pair.Value == CurveNameB) || (Pair.Key == CurveNameB && Pair.Value == CurveNameA);
			});
	}

	// Checks that the cache has the data of every channel for a skeleton with NumBones bones
	void CheckCacheHasAllChannels(const FUAFMirrorAnimOpCache& Cache, int32 NumBones)
	{
		CHECK(Cache.SkeletonBoneIndexToMirroredMap.Num() == NumBones);
		CHECK(Cache.MeshSpaceRefRotations.Num() == NumBones);
		CHECK(Cache.MeshSpaceRefRotationCorrections.Num() == NumBones);
		CHECK(Cache.MirrorCurvePairs.Num() == 1);
	}
}

TEST_CASE("UAFMirroring.MirrorAnimOpCache.BuildsAllChannelsWhileChannelsOff", "[UAF][UAFMirroring][unit][MustPass]")
{
	using namespace UE::UAF::MirroringTests;
	using namespace UE::UAF::MirrorAnimOpCacheTests;

	USkeletalMesh* SkeletalMesh = CreateSkeletalMeshWithSkeleton({ RootBoneName, LeftBoneName, RightBoneName });

	FTestMirrorAnimOp AnimOp;
	AnimOp.Initialize(CreateMirrorDataTableWithCurves(), true, false, false, false);

	AnimOp.EnsureCache(SkeletalMesh);
	REQUIRE(AnimOp.GetCache().IsValid());
	CheckCacheHasAllChannels(AnimOp.GetCache(), 3);
}

TEST_CASE("UAFMirroring.MirrorAnimOpCache.RebuildsAllChannelsForLargerSkeletonWhileChannelsOff", "[UAF][UAFMirroring][unit][MustPass]")
{
	using namespace UE::UAF::MirroringTests;
	using namespace UE::UAF::MirrorAnimOpCacheTests;

	USkeletalMesh* SkeletalMesh = CreateSkeletalMeshWithSkeleton({ RootBoneName, LeftBoneName, RightBoneName });
	USkeletalMesh* LargerSkeletalMesh = CreateSkeletalMeshWithSkeleton({ RootBoneName, LeftBoneName, RightBoneName, ExtraBoneName });

	FTestMirrorAnimOp AnimOp;
	AnimOp.Initialize(CreateMirrorDataTableWithCurves());

	AnimOp.EnsureCache(SkeletalMesh);
	REQUIRE(AnimOp.GetCache().IsValid());
	CheckCacheHasAllChannels(AnimOp.GetCache(), 3);

	// The channels are off when the cache rebuilds for the larger skeleton
	AnimOp.SetShouldMirrorBones(false);
	AnimOp.SetShouldMirrorCurves(false);
	AnimOp.SetShouldMirrorAttributes(false);
	AnimOp.EnsureCache(LargerSkeletalMesh);
	REQUIRE(AnimOp.GetCache().IsValid());

	// The cache is up to date, so it does not rebuild when the channels turn on again. Bone mirroring then reads the
	// rotation arrays through the bone map, so they must have the same size.
	CheckCacheHasAllChannels(AnimOp.GetCache(), 4);
}

TEST_CASE("UAFMirroring.MirrorAnimOpCache.RebuildsCurvePairsForNewTableWhileCurvesOff", "[UAF][UAFMirroring][unit][MustPass]")
{
	using namespace UE::UAF::MirroringTests;
	using namespace UE::UAF::MirrorAnimOpCacheTests;

	USkeletalMesh* SkeletalMesh = CreateSkeletalMeshWithSkeleton({ RootBoneName, LeftBoneName, RightBoneName });

	FTestMirrorAnimOp AnimOp;
	AnimOp.Initialize(CreateMirrorDataTableWithCurves());

	AnimOp.EnsureCache(SkeletalMesh);
	REQUIRE(AnimOp.GetCache().IsValid());
	REQUIRE(AnimOp.GetCache().MirrorCurvePairs.Num() == 1);
	REQUIRE(HasCurvePair(AnimOp.GetCache(), LeftCurveName, RightCurveName));

	// The curve channel is off when the cache rebuilds for a table with other curves.
	// The curve pairs depend on the table, so they must come from the new table.
	AnimOp.SetShouldMirrorCurves(false);
	AnimOp.SetMirrorDataTable(CreateMirrorDataTableWithCurves(FrontCurveName, BackCurveName));
	AnimOp.EnsureCache(SkeletalMesh);
	REQUIRE(AnimOp.GetCache().IsValid());

	CHECK(AnimOp.GetCache().MirrorCurvePairs.Num() == 1);
	CHECK(HasCurvePair(AnimOp.GetCache(), FrontCurveName, BackCurveName));
}

TEST_CASE("UAFMirroring.MirrorAnimOpCache.SkeletonWithNoBonesLeavesCacheInvalid", "[UAF][UAFMirroring][unit][MustPass]")
{
	using namespace UE::UAF::MirroringTests;
	using namespace UE::UAF::MirrorAnimOpCacheTests;

	// The skeleton has no bones, because no mesh merged its bones into the skeleton.
	USkeletalMesh* SkeletalMesh = CreateSkeletalMesh({ RootBoneName });
	SkeletalMesh->SetSkeleton(NewObject<USkeleton>(GetTransientPackage()));
	REQUIRE(SkeletalMesh->GetSkeleton()->GetReferenceSkeleton().GetNum() == 0);

	// The bone and attribute channels are off, so only the curve channel uses the cache.
	FTestMirrorAnimOp AnimOp;
	AnimOp.Initialize(CreateMirrorDataTableWithCurves());
	AnimOp.SetShouldMirrorBones(false);
	AnimOp.SetShouldMirrorAttributes(false);

	AnimOp.EnsureCache(SkeletalMesh);
	CHECK_FALSE(AnimOp.GetCache().IsValid());
}

TEST_CASE("UAFMirroring.MirrorAnimOpCache.StaleAfterSkeletonGuidChange", "[UAF][UAFMirroring][unit][MustPass]")
{
	using namespace UE::UAF::MirroringTests;

	USkeletalMesh* SkeletalMesh = CreateSkeletalMesh({ RootBoneName, LeftBoneName, RightBoneName });
	UMirrorDataTable* MirrorDataTable = CreateMirrorDataTable(LeftBoneName, RightBoneName);
	const FGuid SkeletonGuid = FGuid::NewGuid();
	const FGuid VirtualBoneGuid = FGuid::NewGuid();

	UE::UAF::FUAFMirrorAnimOpCache Cache;
	CHECK_FALSE(Cache.IsUpToDate(SkeletalMesh, MirrorDataTable, SkeletonGuid, VirtualBoneGuid));

	Cache.CachedSkeletalMesh = SkeletalMesh;
	Cache.CachedMirrorTable = MirrorDataTable;
	Cache.CachedSkeletonGuid = SkeletonGuid;
	Cache.CachedVirtualBoneGuid = VirtualBoneGuid;
	CHECK(Cache.IsUpToDate(SkeletalMesh, MirrorDataTable, SkeletonGuid, VirtualBoneGuid));

	// A skeleton hierarchy change regenerates the skeleton GUID, and a virtual bone change regenerates the virtual bone GUID
	CHECK_FALSE(Cache.IsUpToDate(SkeletalMesh, MirrorDataTable, FGuid::NewGuid(), VirtualBoneGuid));
	CHECK_FALSE(Cache.IsUpToDate(SkeletalMesh, MirrorDataTable, SkeletonGuid, FGuid::NewGuid()));

	Cache.Clear();
	CHECK_FALSE(Cache.IsUpToDate(SkeletalMesh, MirrorDataTable, SkeletonGuid, VirtualBoneGuid));
}
