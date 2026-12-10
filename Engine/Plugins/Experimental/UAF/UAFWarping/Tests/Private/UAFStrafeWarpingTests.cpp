// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TestHarness.h"

#include "AnimNode/UAFStrafeWarpingNode.h"
#include "Misc/MemStack.h"
#include "UAFWarpingTestFixtures.h"

#include <catch2/catch_test_macros.hpp>

namespace UE::UAF::StrafeWarpingTests
{
	using WarpingTests::DeltaTime;
	using WarpingTests::Tolerance;

	// Fast enough to clear the default minimum root motion speed.
	static const FVector IncomingTranslation(10.0, 0.0, 0.0);

	[[nodiscard]] static FQuat Yaw(double InDegrees)
	{
		return FQuat(FVector::UpVector, FMath::DegreesToRadians(InDegrees));
	}

	// Warps instantly, so one evaluation reaches the target angle.
	[[nodiscard]] static FUAFStrafeWarpingNodeDesc MakeDesc()
	{
		FUAFStrafeWarpingNodeDesc Desc;
		Desc.RotationInterpSpeed = 0.0f;
		return Desc;
	}

	static void Configure(FUAFStrafeWarpingPostAnimOp& AnimOp, const FUAFStrafeWarpingNodeDesc& InDesc, const FQuat& InRootRotation, const FQuat& InTargetOrientation)
	{
		AnimOp.SharedData = &InDesc;
		AnimOp.DeltaTime = DeltaTime;
		AnimOp.Alpha = 1.0f;
		AnimOp.RootBoneTransform = FTransform(InRootRotation, FVector(100.0, 20.0, 0.0));
		AnimOp.TargetOrientation = InTargetOrientation;
	}

	// Evaluates the AnimOp over a pose moving forward.
	// Returns the root motion translation it leaves.
	[[nodiscard]] static FVector Evaluate(FUAFStrafeWarpingPostAnimOp& AnimOp)
	{
		WarpingTests::FRootMotionPoseFixture Fixture;
		REQUIRE(Fixture.Setup());
		return Fixture.Evaluate(AnimOp, FTransform(IncomingTranslation)).RootMotion.GetTranslation();
	}
}

TEST_CASE("FUAFStrafeWarpingPostAnimOp.AlphaZeroLeavesRootMotion", "[UAF][UAFWarping][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::StrafeWarpingTests;

	FMemMark MemMark(FMemStack::Get());

	const FUAFStrafeWarpingNodeDesc Desc = MakeDesc();
	FUAFStrafeWarpingPostAnimOp AnimOp;
	Configure(AnimOp, Desc, FQuat::Identity, Yaw(30.0));
	AnimOp.Alpha = 0.0f;

	CHECK(Evaluate(AnimOp).Equals(IncomingTranslation, Tolerance));
}

TEST_CASE("FUAFStrafeWarpingPostAnimOp.ZeroDeltaTimeLeavesRootMotion", "[UAF][UAFWarping][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::StrafeWarpingTests;

	FMemMark MemMark(FMemStack::Get());

	const FUAFStrafeWarpingNodeDesc Desc = MakeDesc();
	FUAFStrafeWarpingPostAnimOp AnimOp;
	Configure(AnimOp, Desc, FQuat::Identity, Yaw(30.0));
	AnimOp.DeltaTime = 0.0f;

	CHECK(Evaluate(AnimOp).Equals(IncomingTranslation, Tolerance));
}

TEST_CASE("FUAFStrafeWarpingPostAnimOp.ZeroDeltaTimeHoldsThePoseWarp", "[UAF][UAFWarping][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::StrafeWarpingTests;

	FMemMark MemMark(FMemStack::Get());

	// Turns the root bone itself, so the one bone pose shows the pose warp.
	FUAFStrafeWarpingNodeDesc Desc = MakeDesc();
	Desc.PreserveOriginalRootRotation = false;
	FUAFStrafeWarpingPostAnimOp AnimOp;
	Configure(AnimOp, Desc, FQuat::Identity, Yaw(30.0));

	WarpingTests::FRootMotionPoseFixture Fixture;
	REQUIRE(Fixture.Setup());

	const FTransform MovingRootBone = Fixture.Evaluate(AnimOp, FTransform(IncomingTranslation)).RootBone;
	const float MovingAngle = AnimOp.OrientationAngleForPoseWarpRad;
	REQUIRE_FALSE(MovingRootBone.Equals(FTransform::Identity, Tolerance));

	// A paused frame has no root motion. The pose keeps the warp and the angle does not move.
	AnimOp.DeltaTime = 0.0f;
	const WarpingTests::FEvaluatedPose Paused = Fixture.Evaluate(AnimOp, FTransform::Identity);

	CHECK(Paused.RootBone.Equals(MovingRootBone, Tolerance));
	CHECK(Paused.RootMotion.Equals(FTransform::Identity, Tolerance));
	CHECK(AnimOp.OrientationAngleForPoseWarpRad == MovingAngle);
}

TEST_CASE("FUAFStrafeWarpingPostAnimOp.TargetAlignedWithRootLeavesRootMotion", "[UAF][UAFWarping][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::StrafeWarpingTests;

	FMemMark MemMark(FMemStack::Get());

	const FUAFStrafeWarpingNodeDesc Desc = MakeDesc();
	FUAFStrafeWarpingPostAnimOp AnimOp;
	Configure(AnimOp, Desc, Yaw(40.0), Yaw(40.0));

	CHECK(Evaluate(AnimOp).Equals(IncomingTranslation, Tolerance));
}

TEST_CASE("FUAFStrafeWarpingPostAnimOp.TargetOffTheRootTurnsRootMotion", "[UAF][UAFWarping][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::StrafeWarpingTests;

	FMemMark MemMark(FMemStack::Get());

	const FUAFStrafeWarpingNodeDesc Desc = MakeDesc();
	FUAFStrafeWarpingPostAnimOp AnimOp;
	Configure(AnimOp, Desc, FQuat::Identity, Yaw(30.0));

	CHECK(Evaluate(AnimOp).Equals(Yaw(30.0).RotateVector(IncomingTranslation), Tolerance));
}

TEST_CASE("FUAFStrafeWarpingPostAnimOp.ReadsTheTargetRelativeToTheRoot", "[UAF][UAFWarping][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::StrafeWarpingTests;

	FMemMark MemMark(FMemStack::Get());

	const FUAFStrafeWarpingNodeDesc Desc = MakeDesc();

	FUAFStrafeWarpingPostAnimOp UnturnedAnimOp;
	Configure(UnturnedAnimOp, Desc, FQuat::Identity, Yaw(30.0));

	// The same 30 degree offset, with the root and the target both turned.
	FUAFStrafeWarpingPostAnimOp TurnedAnimOp;
	Configure(TurnedAnimOp, Desc, Yaw(45.0), Yaw(75.0));

	CHECK(Evaluate(TurnedAnimOp).Equals(Evaluate(UnturnedAnimOp), Tolerance));
}
