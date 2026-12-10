// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TestHarness.h"

#include "AnimNode/UAFWarpToTargetNode.h"
#include "Misc/MemStack.h"
#include "UAFWarpingTestFixtures.h"

#include <catch2/catch_test_macros.hpp>

namespace UE::UAF::WarpToTargetTests
{
	using WarpingTests::Tolerance;

	static const FTransform RootBone(FQuat(FVector::UpVector, 0.3), FVector(100.0, 20.0, 0.0));
	static const FTransform TargetRootBone(FQuat(FVector::UpVector, 0.9), FVector(160.0, 80.0, 0.0));

	// Returns the root motion the AnimOp leaves on a pose carrying InIncomingRootMotion.
	[[nodiscard]] static FTransform Evaluate(FUAFWarpToTargetPostAnimOp& AnimOp, const FTransform& InIncomingRootMotion)
	{
		WarpingTests::FRootMotionPoseFixture Fixture;
		REQUIRE(Fixture.Setup());
		return Fixture.Evaluate(AnimOp, InIncomingRootMotion).RootMotion;
	}
}

TEST_CASE("FUAFWarpToTargetPostAnimOp.WritesTargetRelativeToRootAsRootMotion", "[UAF][UAFWarping][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::WarpToTargetTests;

	FMemMark MemMark(FMemStack::Get());

	FUAFWarpToTargetPostAnimOp AnimOp;
	AnimOp.RootBoneTransform = RootBone;
	AnimOp.TargetRootBoneTransform = TargetRootBone;

	const FTransform RootMotion = Evaluate(AnimOp, FTransform::Identity);

	CHECK(RootMotion.Equals(TargetRootBone.GetRelativeTransform(RootBone), Tolerance));
	CHECK((RootMotion * RootBone).Equals(TargetRootBone, Tolerance));
}

TEST_CASE("FUAFWarpToTargetPostAnimOp.ReplacesIncomingRootMotion", "[UAF][UAFWarping][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::WarpToTargetTests;

	FMemMark MemMark(FMemStack::Get());

	FUAFWarpToTargetPostAnimOp AnimOp;
	AnimOp.RootBoneTransform = RootBone;
	AnimOp.TargetRootBoneTransform = TargetRootBone;

	const FTransform FromIdentity = Evaluate(AnimOp, FTransform::Identity);
	const FTransform FromAuthored = Evaluate(AnimOp, FTransform(FQuat(FVector::UpVector, 0.2), FVector(10.0, 0.0, 0.0)));

	CHECK(FromAuthored.Equals(FromIdentity, Tolerance));
}
