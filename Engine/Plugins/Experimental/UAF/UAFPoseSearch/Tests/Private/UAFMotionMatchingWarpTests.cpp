// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TestHarness.h"

#include "AnimNode/MotionMatchingNode.h"
#include "Misc/MemStack.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/ObjectAndNameAsStringProxyArchive.h"
#include "UAFWarpingTestFixtures.h"

#include <catch2/catch_test_macros.hpp>

namespace UE::UAF::MotionMatchingWarpTests
{
	using WarpingTests::MeshTransform;
	using WarpingTests::SimulatedRoot;
	using WarpingTests::Tolerance;

	// Writes InSource through NetSerialize and reads the bytes back into OutTarget.
	static void RoundTrip(FUAFMotionMatchingWarpAnimOp& InSource, FUAFMotionMatchingWarpAnimOp& OutTarget)
	{
		TArray<uint8> Bytes;
		{
			FMemoryWriter Writer(Bytes);
			FObjectAndNameAsStringProxyArchive Archive(Writer, false);
			InSource.NetSerialize(Archive);
		}
		{
			FMemoryReader Reader(Bytes);
			FObjectAndNameAsStringProxyArchive Archive(Reader, false);
			OutTarget.NetSerialize(Archive);
		}
	}
}

TEST_CASE("FUAFMotionMatchingWarpAnimOp.DisabledLeavesThePose", "[UAF][UAFPoseSearch][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::MotionMatchingWarpTests;

	FMemMark MemMark(FMemStack::Get());

	WarpingTests::FRootMotionPoseFixture Fixture;
	REQUIRE(Fixture.Setup());

	// A valid role index, so only bEnabled can stop the warp.
	FUAFMotionMatchingWarpAnimOp AnimOp;
	AnimOp.bEnabled = false;
	AnimOp.CurrentResultRoleIndex = 0;
	AnimOp.ComponentTransform = MeshTransform;

	const FTransform IncomingRootMotion(FQuat(FVector::UpVector, 0.05), FVector(5.0, 0.0, 0.0));
	const WarpingTests::FEvaluatedPose Pose = Fixture.Evaluate(AnimOp, IncomingRootMotion);

	CHECK(Pose.RootMotion.Equals(IncomingRootMotion, Tolerance));
	CHECK(Pose.RootBone.Equals(FTransform::Identity, Tolerance));
}

TEST_CASE("FUAFMotionMatchingWarpAnimOp.NetSerializeRoundTripsTransforms", "[UAF][UAFPoseSearch][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::MotionMatchingWarpTests;

	FUAFMotionMatchingWarpAnimOp Source;
	Source.bEnabled = true;
	Source.ComponentTransform = MeshTransform;
	Source.RootTransform = SimulatedRoot;
	Source.CurrentResultRoleIndex = 1;

	FUAFMotionMatchingWarpAnimOp Target;
	RoundTrip(Source, Target);

	CHECK(Target.bEnabled);
	CHECK(Target.ComponentTransform.Equals(MeshTransform, Tolerance));
	CHECK(Target.RootTransform.Equals(SimulatedRoot, Tolerance));
	CHECK(Target.CurrentResultRoleIndex == 1);
}
