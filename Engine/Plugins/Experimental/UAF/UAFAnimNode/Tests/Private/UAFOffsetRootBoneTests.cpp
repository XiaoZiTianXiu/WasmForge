// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TestHarness.h"

#include "Misc/MemStack.h"
#include "UAFWarpingTestFixtures.h"
#include "UAF/AnimOps/UAFOffsetRootBoneAnimOp.h"

#include <catch2/catch_test_macros.hpp>

namespace UE::UAF::OffsetRootBoneTests
{
	using WarpingTests::DeltaTime;
	using WarpingTests::FRootMotionPoseFixture;
	using WarpingTests::MeshTransform;
	using WarpingTests::Tolerance;

	static const FTransform RootMotionDelta(FQuat(FVector::UpVector, 0.1), FVector(10.0, 0.0, 0.0));

	// Accumulates both channels with no ground projection or limits, so each frame adds one delta.
	static void ConfigureAccumulate(FUAFOffsetRootBoneAnimOp& AnimOp)
	{
		AnimOp.DeltaTime = DeltaTime;
		AnimOp.Alpha = 1.0f;
		AnimOp.TranslationMode = EUAFOffsetRootBoneNodeMode::Accumulate;
		AnimOp.RotationMode = EUAFOffsetRootBoneNodeMode::Accumulate;
		AnimOp.bOnGround = false;
		AnimOp.MaxTranslationError = -1.0f;
		AnimOp.MaxRotationErrorDegrees = -1.0f;
		AnimOp.MeshComponentTransformWorld = MeshTransform;
	}

	[[nodiscard]] static FTransform GetSimulatedTransform(const FUAFOffsetRootBoneAnimOp& AnimOp)
	{
		return FTransform(AnimOp.SimulatedRotation, AnimOp.SimulatedTranslation);
	}

	[[nodiscard]] static double GetTranslationOffset(const FUAFOffsetRootBoneAnimOp& AnimOp)
	{
		return FVector::Distance(AnimOp.MeshComponentTransformWorld.GetLocation(), AnimOp.SimulatedTranslation);
	}
}

TEST_CASE("FUAFOffsetRootBoneAnimOp.AlphaZeroLeavesPoseAndResets", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::OffsetRootBoneTests;

	FMemMark MemMark(FMemStack::Get());

	FRootMotionPoseFixture Fixture;
	REQUIRE(Fixture.Setup());

	FUAFOffsetRootBoneAnimOp AnimOp;
	ConfigureAccumulate(AnimOp);
	AnimOp.Alpha = 0.0f;
	AnimOp.bIsFirstUpdate = false;

	const FTransform RootBone = Fixture.Evaluate(AnimOp, RootMotionDelta).RootBone;

	CHECK(RootBone.Equals(FTransform::Identity, Tolerance));
	CHECK(AnimOp.bIsFirstUpdate);
}

TEST_CASE("FUAFOffsetRootBoneAnimOp.ZeroDeltaTimeBeforeTheFirstUpdateLeavesPose", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::OffsetRootBoneTests;

	FMemMark MemMark(FMemStack::Get());

	FRootMotionPoseFixture Fixture;
	REQUIRE(Fixture.Setup());

	FUAFOffsetRootBoneAnimOp AnimOp;
	ConfigureAccumulate(AnimOp);
	AnimOp.DeltaTime = 0.0f;

	const FTransform RootBone = Fixture.Evaluate(AnimOp, RootMotionDelta).RootBone;

	CHECK(RootBone.Equals(FTransform::Identity, Tolerance));
	CHECK(AnimOp.bIsFirstUpdate);
}

TEST_CASE("FUAFOffsetRootBoneAnimOp.ZeroDeltaTimeHoldsTheOffset", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::OffsetRootBoneTests;

	FMemMark MemMark(FMemStack::Get());

	FRootMotionPoseFixture Fixture;
	REQUIRE(Fixture.Setup());

	FUAFOffsetRootBoneAnimOp AnimOp;
	ConfigureAccumulate(AnimOp);

	const FTransform MovingRootBone = Fixture.Evaluate(AnimOp, RootMotionDelta).RootBone;
	const FTransform MovingSimulatedRoot = GetSimulatedTransform(AnimOp);
	REQUIRE_FALSE(MovingRootBone.Equals(FTransform::Identity, Tolerance));

	// A paused frame has no root motion. The pose keeps the offset and the simulation does not advance.
	AnimOp.DeltaTime = 0.0f;
	const FTransform PausedRootBone = Fixture.Evaluate(AnimOp, FTransform::Identity).RootBone;

	CHECK(PausedRootBone.Equals(MovingRootBone, Tolerance));
	CHECK(GetSimulatedTransform(AnimOp).Equals(MovingSimulatedRoot, Tolerance));
	CHECK(AnimOp.GetSimulatedRootTransformWorld().Equals(MovingSimulatedRoot, Tolerance));
}

TEST_CASE("FUAFOffsetRootBoneAnimOp.ZeroDeltaTimeAfterAFrameWithoutRootMotionLeavesPose", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::OffsetRootBoneTests;

	FMemMark MemMark(FMemStack::Get());

	FRootMotionPoseFixture Fixture;
	REQUIRE(Fixture.Setup());

	FRootMotionPoseFixture InPlaceFixture;
	InPlaceFixture.bBindRootMotion = false;
	REQUIRE(InPlaceFixture.Setup());

	FUAFOffsetRootBoneAnimOp AnimOp;
	ConfigureAccumulate(AnimOp);

	// The in-place frame writes no offset, but keeps the simulated root from the frame before.
	static_cast<void>(Fixture.Evaluate(AnimOp, RootMotionDelta));
	static_cast<void>(InPlaceFixture.Evaluate(AnimOp, FTransform::Identity));
	REQUIRE_FALSE(GetSimulatedTransform(AnimOp).Equals(MeshTransform, Tolerance));

	// The paused frame holds what the in-place frame wrote, which is no offset.
	AnimOp.DeltaTime = 0.0f;
	const FTransform PausedRootBone = Fixture.Evaluate(AnimOp, FTransform::Identity).RootBone;

	CHECK(PausedRootBone.Equals(FTransform::Identity, Tolerance));
	CHECK(AnimOp.GetSimulatedRootTransformWorld().Equals(MeshTransform, Tolerance));
}

TEST_CASE("FUAFOffsetRootBoneAnimOp.FirstUpdateSeedsAtMeshAndConsumesRootMotion", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::OffsetRootBoneTests;

	FMemMark MemMark(FMemStack::Get());

	FRootMotionPoseFixture Fixture;
	REQUIRE(Fixture.Setup());

	FUAFOffsetRootBoneAnimOp AnimOp;
	ConfigureAccumulate(AnimOp);

	const FTransform RootBone = Fixture.Evaluate(AnimOp, RootMotionDelta).RootBone;

	// The simulated root starts on the mesh and takes the delta.
	// The mesh stays, so the root bone carries the delta.
	CHECK_FALSE(AnimOp.bIsFirstUpdate);
	CHECK(GetSimulatedTransform(AnimOp).Equals(RootMotionDelta * MeshTransform, Tolerance));
	CHECK(RootBone.Equals(RootMotionDelta, Tolerance));
}

TEST_CASE("FUAFOffsetRootBoneAnimOp.AccumulateGrowsTheOffsetWhileTheMeshStays", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::OffsetRootBoneTests;

	FMemMark MemMark(FMemStack::Get());

	FRootMotionPoseFixture Fixture;
	REQUIRE(Fixture.Setup());

	FUAFOffsetRootBoneAnimOp AnimOp;
	ConfigureAccumulate(AnimOp);

	static_cast<void>(Fixture.Evaluate(AnimOp, RootMotionDelta));
	const FTransform RootBone = Fixture.Evaluate(AnimOp, RootMotionDelta).RootBone;

	CHECK(GetSimulatedTransform(AnimOp).Equals(RootMotionDelta * RootMotionDelta * MeshTransform, Tolerance));
	CHECK(RootBone.Equals(RootMotionDelta * RootMotionDelta, Tolerance));
}

TEST_CASE("FUAFOffsetRootBoneAnimOp.ReleaseBlendsTheOffsetTowardTheMesh", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::OffsetRootBoneTests;

	FMemMark MemMark(FMemStack::Get());

	FRootMotionPoseFixture Fixture;
	REQUIRE(Fixture.Setup());

	FUAFOffsetRootBoneAnimOp AnimOp;
	ConfigureAccumulate(AnimOp);

	static_cast<void>(Fixture.Evaluate(AnimOp, RootMotionDelta));
	const double AccumulatedOffset = GetTranslationOffset(AnimOp);
	REQUIRE(AccumulatedOffset > 1.0);

	AnimOp.TranslationMode = EUAFOffsetRootBoneNodeMode::Release;
	AnimOp.RotationMode = EUAFOffsetRootBoneNodeMode::Release;

	static_cast<void>(Fixture.Evaluate(AnimOp, RootMotionDelta));
	const double FirstReleaseOffset = GetTranslationOffset(AnimOp);
	CHECK(FirstReleaseOffset < AccumulatedOffset);

	static_cast<void>(Fixture.Evaluate(AnimOp, RootMotionDelta));
	CHECK(GetTranslationOffset(AnimOp) < FirstReleaseOffset);
}

TEST_CASE("FUAFOffsetRootBoneAnimOp.MaxTranslationErrorClampsTheOffset", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::OffsetRootBoneTests;

	FMemMark MemMark(FMemStack::Get());

	FRootMotionPoseFixture Fixture;
	REQUIRE(Fixture.Setup());

	FUAFOffsetRootBoneAnimOp AnimOp;
	ConfigureAccumulate(AnimOp);
	AnimOp.MaxTranslationError = 4.0f;

	static_cast<void>(Fixture.Evaluate(AnimOp, RootMotionDelta));

	CHECK(FMath::IsNearlyEqual(GetTranslationOffset(AnimOp), 4.0, Tolerance));
}

TEST_CASE("FUAFOffsetRootBoneAnimOp.TeleportWithResetSnapsToTheNewMesh", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::OffsetRootBoneTests;

	FMemMark MemMark(FMemStack::Get());

	FRootMotionPoseFixture Fixture;
	REQUIRE(Fixture.Setup());

	FUAFOffsetRootBoneAnimOp AnimOp;
	ConfigureAccumulate(AnimOp);
	AnimOp.bResetOnTeleport = true;

	static_cast<void>(Fixture.Evaluate(AnimOp, RootMotionDelta));

	// A jump past the teleport threshold drops the accumulated offset.
	const FTransform TeleportedMesh = MeshTransform * FTransform(FVector(1000.0, 0.0, 0.0));
	REQUIRE(FVector::Distance(TeleportedMesh.GetLocation(), MeshTransform.GetLocation()) > AnimOp.TeleportDistanceThreshold);
	AnimOp.MeshComponentTransformWorld = TeleportedMesh;

	static_cast<void>(Fixture.Evaluate(AnimOp, RootMotionDelta));

	CHECK(GetSimulatedTransform(AnimOp).Equals(RootMotionDelta * TeleportedMesh, Tolerance));
}

TEST_CASE("FUAFOffsetRootBoneAnimOp.FrameWithoutRootMotionReportsTheMesh", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::OffsetRootBoneTests;

	FMemMark MemMark(FMemStack::Get());

	FRootMotionPoseFixture Fixture;
	REQUIRE(Fixture.Setup());

	// An in-place source produces a pose with no root motion attribute.
	FRootMotionPoseFixture InPlaceFixture;
	InPlaceFixture.bBindRootMotion = false;
	REQUIRE(InPlaceFixture.Setup());

	FUAFOffsetRootBoneAnimOp AnimOp;
	ConfigureAccumulate(AnimOp);

	static_cast<void>(Fixture.Evaluate(AnimOp, RootMotionDelta));
	REQUIRE(AnimOp.GetSimulatedRootTransformWorld().Equals(RootMotionDelta * MeshTransform, Tolerance));

	// The op leaves the root bone on the mesh, so it reports the mesh too.
	const FTransform RootBone = InPlaceFixture.Evaluate(AnimOp, FTransform::Identity).RootBone;
	CHECK(RootBone.Equals(FTransform::Identity, Tolerance));
	CHECK(AnimOp.GetSimulatedRootTransformWorld().Equals(MeshTransform, Tolerance));
}
