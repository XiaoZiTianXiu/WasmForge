// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TestHarness.h"

#include "AnimNode/UAFAlignWarpAnimNode.h"
#include "Misc/MemStack.h"
#include "UAFWarpingTestFixtures.h"

#include <catch2/catch_test_macros.hpp>

namespace UE::UAF::AlignWarpTests
{
	using WarpingTests::FRootMotionPoseFixture;
	using WarpingTests::Tolerance;

	static const FName RemainingRootMotionName("AlignWarpTests.RemainingRootMotion");
	static const FTransform RootBone(FQuat(FVector::UpVector, 0.3), FVector(100.0, 20.0, 0.0));
	static const FTransform AlignBone(FQuat(FVector::UpVector, 0.7), FVector(300.0, 100.0, 0.0));
	static const FTransform RemainingRootMotion(FQuat(FVector::UpVector, 0.2), FVector(50.0, 10.0, 0.0));
	static const FTransform IncomingRootMotion(FQuat(FVector::UpVector, 0.05), FVector(5.0, 0.0, 0.0));

	// The root lands here at the window end.
	static const FTransform WantedRootBone = RemainingRootMotion.Inverse() * AlignBone;

	// Aligns the root over a one second window with linear easing, from the remaining root motion only.
	static void Configure(FUAFAlignWarpPostAnimOp& AnimOp)
	{
		AnimOp.RemainingRootMotionName = RemainingRootMotionName;
		AnimOp.RootBoneTransform = RootBone;
		AnimOp.AlignBoneTransform = AlignBone;
		AnimOp.StartTime = 0.0f;
		AnimOp.EndTime = 1.0f;
		AnimOp.AddTranslationEasingFunc = EAlphaBlendOption::Linear;
	}

	// Evaluates the AnimOp at InTime.
	// Returns the root motion it leaves.
	static FTransform EvaluateAt(FRootMotionPoseFixture& Fixture, FUAFAlignWarpPostAnimOp& AnimOp, float InTime, bool bInPublishRemaining = true)
	{
		AnimOp.AccumulatedTime = InTime;
		return Fixture.Evaluate(AnimOp, IncomingRootMotion, [bInPublishRemaining](FRootMotionPoseFixture& InFixture)
		{
			if (bInPublishRemaining)
			{
				InFixture.SetUnboundTransform(RemainingRootMotionName, RemainingRootMotion);
			}
		}).RootMotion;
	}
}

TEST_CASE("FUAFAlignWarpPostAnimOp.OutsideTheWindowLeavesRootMotion", "[UAF][UAFWarping][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::AlignWarpTests;

	FMemMark MemMark(FMemStack::Get());

	FRootMotionPoseFixture Fixture;
	REQUIRE(Fixture.Setup());

	FUAFAlignWarpPostAnimOp AnimOp;
	Configure(AnimOp);

	CHECK(EvaluateAt(Fixture, AnimOp, 2.0f).Equals(IncomingRootMotion, Tolerance));
	CHECK_FALSE(AnimOp.bWarpAlignErrorValid);
}

TEST_CASE("FUAFAlignWarpPostAnimOp.NoWarpTargetLeavesRootMotion", "[UAF][UAFWarping][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::AlignWarpTests;

	FMemMark MemMark(FMemStack::Get());

	FRootMotionPoseFixture Fixture;
	REQUIRE(Fixture.Setup());

	FUAFAlignWarpPostAnimOp AnimOp;
	Configure(AnimOp);

	CHECK(EvaluateAt(Fixture, AnimOp, 0.5f, /*bInPublishRemaining=*/false).Equals(IncomingRootMotion, Tolerance));
	CHECK_FALSE(AnimOp.bWarpAlignErrorValid);
}

TEST_CASE("FUAFAlignWarpPostAnimOp.WindowStartKeepsTheRoot", "[UAF][UAFWarping][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::AlignWarpTests;

	FMemMark MemMark(FMemStack::Get());

	FRootMotionPoseFixture Fixture;
	REQUIRE(Fixture.Setup());

	FUAFAlignWarpPostAnimOp AnimOp;
	Configure(AnimOp);

	// The first frame in the window captures the whole error, so nothing moves yet.
	CHECK(EvaluateAt(Fixture, AnimOp, 0.0f).Equals(FTransform::Identity, Tolerance));
	CHECK(AnimOp.bWarpAlignErrorValid);
}

TEST_CASE("FUAFAlignWarpPostAnimOp.WindowEndReachesTheWantedRoot", "[UAF][UAFWarping][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::AlignWarpTests;

	FMemMark MemMark(FMemStack::Get());

	FRootMotionPoseFixture Fixture;
	REQUIRE(Fixture.Setup());

	FUAFAlignWarpPostAnimOp AnimOp;
	Configure(AnimOp);

	static_cast<void>(EvaluateAt(Fixture, AnimOp, 0.0f));
	const FTransform RootMotion = EvaluateAt(Fixture, AnimOp, 1.0f);

	CHECK(RootMotion.Equals(WantedRootBone.GetRelativeTransform(RootBone), Tolerance));
}

TEST_CASE("FUAFAlignWarpPostAnimOp.TranslationOnlyKeepsIncomingRotation", "[UAF][UAFWarping][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::AlignWarpTests;

	FMemMark MemMark(FMemStack::Get());

	FRootMotionPoseFixture Fixture;
	REQUIRE(Fixture.Setup());

	FUAFAlignWarpPostAnimOp AnimOp;
	Configure(AnimOp);
	AnimOp.bWarpRotation = false;

	static_cast<void>(EvaluateAt(Fixture, AnimOp, 0.0f));
	const FTransform RootMotion = EvaluateAt(Fixture, AnimOp, 1.0f);

	CHECK(RootMotion.GetRotation().Equals(IncomingRootMotion.GetRotation(), Tolerance));
	CHECK(RootMotion.GetTranslation().Equals(WantedRootBone.GetRelativeTransform(RootBone).GetTranslation(), Tolerance));
}
