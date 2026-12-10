// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "TestHarness.h"

#include "Misc/MemStack.h"
#include "UAFWarpingTestFixtures.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonLabelCollection.h"
#include "UAF/AnimNodes/UAFSteeringNode.h"
#include "UAF/AnimOps/UAFNullAnimOp.h"
#include "UAF/AnimOps/UAFSteeringAnimOp.h"
#include "UObject/StrongObjectPtr.h"

#include <catch2/catch_test_macros.hpp>

namespace UE::UAF::SteeringNodeTests
{
	using WarpingTests::FTestLeafNode;

	// Owns a steering node wrapping a leaf, plus the asset instance that resolves the bindable
	// values. Anim nodes must be created and destroyed inside a live update context, so every step
	// opens its own scope.
	struct FTestGraph
	{
		FUAFAssetInstance Instance;
		FUAFAnimNodeReferenceCollector GCReferences;
		FUAFSteeringNodeDesc Desc;
		FUAFAnimNodePtr Root;

		FTestGraph()
		{
			// Keep the fade deterministic rather than rely on the engine wide default
			Desc.BlendSettings.BlendOption = EAlphaBlendOption::Linear;
		}

		~FTestGraph()
		{
			// Guards against a test that returns early: releasing the last reference outside a live
			// update context asserts
			if (Root.IsValid())
			{
				Destroy();
			}
		}

		void Build()
		{
			FUAFAnimGraphUpdateContext Context(nullptr, &Instance, GCReferences, 0.0f);

			// The desc carries no Input, so the leaf travels through the constructor. A modifier only
			// accepts a child that way, because SetChild is reserved for the notify injection site
			FUAFAnimNodePtr Leaf = MakeAnimNode<FTestLeafNode>(Context);
			Root = MakeAnimNode<FUAFSteeringNode>(Context, Desc, Leaf);
		}

		// Leaves the child slot to the null pose node, which is what an unconnected pose pin gives
		void BuildWithoutChild()
		{
			FUAFAnimGraphUpdateContext Context(nullptr, &Instance, GCReferences, 0.0f);

			Root = MakeAnimNode<FUAFSteeringNode>(Context, Desc);
		}

		// Runs one update pass and returns the AnimOps the graph queued
		TArray<FUAFAnimOp*> Update(float DeltaTime = 0.0f)
		{
			FUAFAnimGraphUpdateContext Context(nullptr, &Instance, GCReferences, DeltaTime);
			return UpdateGraph(Context, *Root);
		}

		void Destroy()
		{
			FUAFAnimGraphUpdateContext Context(nullptr, &Instance, GCReferences, 0.0f);
			Root = nullptr;
		}

		[[nodiscard]] FUAFSteeringNode& GetSteering() const
		{
			return *static_cast<FUAFSteeringNode*>(Root.GetReference());
		}

		// Returns the steering AnimOp the node installed, or nullptr when it installed anything else.
		// An overlay chain would be a list AnimOp, so a null result is the failure this suite watches
		[[nodiscard]] const FUAFSteeringAnimOp* GetInstalledAnimOp() const
		{
			const FUAFAnimOp* AnimOp = GetSteering().GetPostAnimOp();
			if (AnimOp == nullptr || AnimOp->GetStruct() != FUAFSteeringAnimOp::StaticStruct())
			{
				return nullptr;
			}

			return static_cast<const FUAFSteeringAnimOp*>(AnimOp);
		}
	};

	// Adds the float attribute the steering AnimOp can read its alpha from.
	// Steering only runs when root motion and the alpha are both on the pose.
	struct FSteeringEvaluatorFixture : WarpingTests::FRootMotionPoseFixture
	{
		static inline const FName AlphaAttributeName = TEXT("SteeringAlpha");

		bool Setup()
		{
			FloatAttributeNames.Add(AlphaAttributeName);
			return FRootMotionPoseFixture::Setup();
		}

		// Pushes a pose carrying a root motion delta. Steering needs a translation, or the speed check
		// against DisableSteeringBelowSpeed sends it home early
		void PushPoseWithRootMotion()
		{
			PushPose();
			SetRootMotion(FTransform(FQuat::Identity, FVector(10.0f, 0.0f, 0.0f)));
		}

		void SetAlphaAttribute(float Value)
		{
			SetFloatAttribute(AlphaAttributeName, Value);
		}

		[[nodiscard]] FQuat GetRootMotionRotation()
		{
			return GetRootMotion().GetRotation();
		}
	};
}

TEST_CASE("FUAFSteeringNode.NoChildStillRunsTheAnimOp", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::SteeringNodeTests;

	FTestGraph Graph;
	Graph.BuildWithoutChild();

	const TArray<FUAFAnimOp*> AnimOps = Graph.Update();

	// The steering AnimOp consumes one pose. The modifier base puts the null pose node in the empty
	// child slot, so that pose is there and the AnimOp still runs against it
	REQUIRE(AnimOps.Num() == 2);
	CHECK(AnimOps[0] == FUAFNullAnimOp::Get());
	CHECK(Graph.GetInstalledAnimOp() != nullptr);

	Graph.Destroy();
}

TEST_CASE("FUAFSteeringNode.PartialWeightInstallsNoPoseBlend", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::SteeringNodeTests;

	FTestGraph Graph;
	Graph.Desc.Alpha.SetConstantValue(0.5f);
	Graph.Build();

	const TArray<FUAFAnimOp*> AnimOps = Graph.Update();

	// Steering only rewrites the root motion attribute, so it applies the weight inside its own
	// AnimOp. A duplicate and a blend of the whole pose would show up as a third queued AnimOp
	REQUIRE(AnimOps.Num() == 2);
	CHECK_EQUAL(AnimOps[1]->GetStruct(), FUAFSteeringAnimOp::StaticStruct());
	CHECK(Graph.GetInstalledAnimOp() != nullptr);

	Graph.Destroy();
}

TEST_CASE("FUAFSteeringNode.AlphaDrivesTheAnimOpWeight", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::SteeringNodeTests;

	FTestGraph Graph;
	Graph.Desc.Alpha.SetConstantValue(0.25f);
	Graph.Build();
	Graph.Update();

	const FUAFSteeringAnimOp* AnimOp = Graph.GetInstalledAnimOp();
	REQUIRE(AnimOp != nullptr);
	CHECK_EQUAL(AnimOp->Alpha, 0.25f);

	Graph.Destroy();
}

TEST_CASE("FUAFSteeringNode.AlphaClampsToUnitRange", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::SteeringNodeTests;

	FTestGraph Graph;
	Graph.Desc.Alpha.SetConstantValue(2.5f);
	Graph.Build();
	Graph.Update();

	// The AnimOp slerps by this value, so a weight above one would overshoot the target rotation
	const FUAFSteeringAnimOp* AnimOp = Graph.GetInstalledAnimOp();
	REQUIRE(AnimOp != nullptr);
	CHECK_EQUAL(AnimOp->Alpha, 1.0f);

	Graph.Destroy();
}

TEST_CASE("FUAFSteeringNode.DefaultsRunAtFullWeight", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::SteeringNodeTests;

	FTestGraph Graph;
	Graph.Build();
	Graph.Update();

	// A steering node that leaves the overlay settings alone must behave as it did before the desc
	// gained them
	const FUAFSteeringAnimOp* AnimOp = Graph.GetInstalledAnimOp();
	REQUIRE(AnimOp != nullptr);
	CHECK(FAnimWeight::IsFullWeight(AnimOp->Alpha));

	Graph.Destroy();
}

TEST_CASE("FUAFSteeringNode.DisabledBoolZeroesTheWeight", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::SteeringNodeTests;

	FTestGraph Graph;
	Graph.Desc.AlphaInputType = EAnimAlphaInputType::Bool;
	Graph.Desc.bEnabled.SetConstantValue(false);
	Graph.Build();
	Graph.Update();

	// The AnimOp returns early at zero weight, so steering costs nothing while it is switched off
	const FUAFSteeringAnimOp* AnimOp = Graph.GetInstalledAnimOp();
	REQUIRE(AnimOp != nullptr);
	CHECK_FALSE(FAnimWeight::IsRelevant(AnimOp->Alpha));

	Graph.Destroy();
}

TEST_CASE("FUAFSteeringNode.BoolTogglesThroughAFade", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::SteeringNodeTests;

	FTestGraph Graph;
	Graph.Desc.AlphaInputType = EAnimAlphaInputType::Bool;
	Graph.Desc.bEnabled.SetConstantValue(false);
	Graph.Desc.BlendSettings.BlendInTime = 1.0f;
	Graph.Desc.BlendSettings.BlendOutTime = 1.0f;
	Graph.Build();

	Graph.Update();
	const FUAFSteeringAnimOp* AnimOp = Graph.GetInstalledAnimOp();
	REQUIRE(AnimOp != nullptr);
	CHECK_FALSE(FAnimWeight::IsRelevant(AnimOp->Alpha));

	Graph.Desc.bEnabled.SetConstantValue(true);

	// Part way through the fade the AnimOp runs at a partial weight
	Graph.Update(0.25f);
	const float FadingAlpha = AnimOp->Alpha;
	CHECK(FAnimWeight::IsRelevant(FadingAlpha));
	CHECK_FALSE(FAnimWeight::IsFullWeight(FadingAlpha));

	// The fade keeps advancing towards the target and stops there
	Graph.Update(0.25f);
	CHECK(AnimOp->Alpha > FadingAlpha);

	Graph.Update(1.0f);
	CHECK(FAnimWeight::IsFullWeight(AnimOp->Alpha));

	Graph.Destroy();
}

TEST_CASE("FUAFSteeringAnimOp.CurveAttributeDrivesTheAlpha", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::SteeringNodeTests;

	// FPoseValueBundleStack allocates from the thread's MemStack, which requires a live mark
	FMemMark MemMark(FMemStack::Get());

	FSteeringEvaluatorFixture Fixture;
	REQUIRE(Fixture.Setup());

	// A steering AnimOp that reads its alpha off the pose rather than from the node
	FUAFSteeringAnimOp AnimOp;
	AnimOp.bUseAlphaAttribute = true;
	AnimOp.AlphaAttributeName = FSteeringEvaluatorFixture::AlphaAttributeName;
	AnimOp.DeltaTime = 0.033f;

	// Face the root a quarter turn away from the target, so a steering pass has something to correct
	AnimOp.TargetOrientation = FQuat(FVector::UpVector, HALF_PI);
	AnimOp.RootBoneTransform = FTransform::Identity;

	// At zero the AnimOp returns before it touches the pose
	{
		Fixture.PushPoseWithRootMotion();
		Fixture.SetAlphaAttribute(0.0f);

		const FQuat Before = Fixture.GetRootMotionRotation();
		AnimOp.EvaluateValues(*Fixture.Evaluator);

		CHECK(Fixture.GetRootMotionRotation().Equals(Before, KINDA_SMALL_NUMBER));

		Fixture.PopPose();
	}

	// At one it steers, which shows up as a changed root motion rotation
	{
		Fixture.PushPoseWithRootMotion();
		Fixture.SetAlphaAttribute(1.0f);

		const FQuat Before = Fixture.GetRootMotionRotation();
		AnimOp.EvaluateValues(*Fixture.Evaluator);

		CHECK_FALSE(Fixture.GetRootMotionRotation().Equals(Before, KINDA_SMALL_NUMBER));

		Fixture.PopPose();
	}
}

TEST_CASE("FUAFSteeringAnimOp.MissingCurveAttributeFadesOut", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::SteeringNodeTests;

	FMemMark MemMark(FMemStack::Get());

	FSteeringEvaluatorFixture Fixture;
	REQUIRE(Fixture.Setup());

	// A name that is not on the pose. Steering stays inactive rather than running at the Alpha default,
	// which is full strength
	FUAFSteeringAnimOp AnimOp;
	AnimOp.bUseAlphaAttribute = true;
	AnimOp.AlphaAttributeName = TEXT("NoSuchAttribute");
	AnimOp.DeltaTime = 0.033f;
	AnimOp.TargetOrientation = FQuat(FVector::UpVector, HALF_PI);
	AnimOp.RootBoneTransform = FTransform::Identity;

	Fixture.PushPoseWithRootMotion();
	Fixture.SetAlphaAttribute(1.0f);

	const FQuat Before = Fixture.GetRootMotionRotation();
	AnimOp.EvaluateValues(*Fixture.Evaluator);

	CHECK(Fixture.GetRootMotionRotation().Equals(Before, KINDA_SMALL_NUMBER));

	Fixture.PopPose();
}

TEST_CASE("FUAFSteeringAnimOp.UnnamedCurveAttributeFadesOut", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::SteeringNodeTests;

	FMemMark MemMark(FMemStack::Get());

	FSteeringEvaluatorFixture Fixture;
	REQUIRE(Fixture.Setup());

	// Attribute mode with no attribute named, which is what an unset label on the node produces. Alpha
	// carries the full weight the Curve input type reports, and steering must not run off it
	FUAFSteeringAnimOp AnimOp;
	AnimOp.bUseAlphaAttribute = true;
	AnimOp.AlphaAttributeName = NAME_None;
	AnimOp.Alpha = 1.0f;
	AnimOp.DeltaTime = 0.033f;
	AnimOp.TargetOrientation = FQuat(FVector::UpVector, HALF_PI);
	AnimOp.RootBoneTransform = FTransform::Identity;

	Fixture.PushPoseWithRootMotion();
	Fixture.SetAlphaAttribute(1.0f);

	const FQuat Before = Fixture.GetRootMotionRotation();
	AnimOp.EvaluateValues(*Fixture.Evaluator);

	CHECK(Fixture.GetRootMotionRotation().Equals(Before, KINDA_SMALL_NUMBER));

	Fixture.PopPose();
}

TEST_CASE("FUAFSteeringAnimOp.AlphaDrivesTheWeightWithoutAttributeMode", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::SteeringNodeTests;

	FMemMark MemMark(FMemStack::Get());

	FSteeringEvaluatorFixture Fixture;
	REQUIRE(Fixture.Setup());

	// The Float and Bool input types leave attribute mode off, and a name left over from nowhere must
	// not change that. Alpha is in charge
	FUAFSteeringAnimOp AnimOp;
	AnimOp.Alpha = 1.0f;
	AnimOp.DeltaTime = 0.033f;
	AnimOp.TargetOrientation = FQuat(FVector::UpVector, HALF_PI);
	AnimOp.RootBoneTransform = FTransform::Identity;

	Fixture.PushPoseWithRootMotion();
	Fixture.SetAlphaAttribute(0.0f);

	const FQuat Before = Fixture.GetRootMotionRotation();
	AnimOp.EvaluateValues(*Fixture.Evaluator);

	// The attribute sits at zero and is ignored, so steering still runs
	CHECK_FALSE(Fixture.GetRootMotionRotation().Equals(Before, KINDA_SMALL_NUMBER));

	Fixture.PopPose();
}

TEST_CASE("FUAFSteeringNode.CurveInputTypeReachesTheAnimOp", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::SteeringNodeTests;

	// The node resolves the label once and hands the name to the AnimOp, which reads the value later
	TStrongObjectPtr<UAbstractSkeletonLabelCollection> Collection(NewObject<UAbstractSkeletonLabelCollection>());
	REQUIRE(Collection->AddLabel(FSteeringEvaluatorFixture::AlphaAttributeName, FFloatAnimationAttribute::StaticStruct()));

	FTestGraph Graph;
	Graph.Desc.AlphaInputType = EAnimAlphaInputType::Curve;
	Graph.Desc.AlphaAttribute.LabelReference = FUAFLabelReference(Collection.Get(), Collection->GetLabels()[0].Guid);
	Graph.Build();
	Graph.Update();

	const FUAFSteeringAnimOp* AnimOp = Graph.GetInstalledAnimOp();
	REQUIRE(AnimOp != nullptr);
	CHECK(AnimOp->bUseAlphaAttribute);
	CHECK_EQUAL(AnimOp->AlphaAttributeName, FSteeringEvaluatorFixture::AlphaAttributeName);

	Graph.Destroy();
}
