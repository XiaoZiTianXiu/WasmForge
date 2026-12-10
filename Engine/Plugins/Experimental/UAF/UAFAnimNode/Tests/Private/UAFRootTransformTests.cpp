// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TestHarness.h"

#include "Misc/MemStack.h"
#include "UAFWarpingTestFixtures.h"
#include "UAF/AnimNodes/UAFOffsetRootBoneNode.h"
#include "UAF/AnimNodes/UAFRootTransform.h"
#include "UAF/AnimNodes/UAFSteeringNode.h"
#include "UAF/AnimOps/UAFOffsetRootBoneAnimOp.h"
#include "UAF/AnimOps/UAFSteeringAnimOp.h"

#include <catch2/catch_test_macros.hpp>

namespace UE::UAF::RootTransformTests
{
	using WarpingTests::DeltaTime;
	using WarpingTests::FNodeTestGraph;
	using WarpingTests::FRootMotionPoseFixture;
	using WarpingTests::FTestLeafNode;
	using WarpingTests::GetInstalledAnimOp;
	using WarpingTests::MeshTransform;
	using WarpingTests::SetSimulatedRoot;
	using WarpingTests::SimulatedRoot;
	using WarpingTests::Tolerance;

	static const FTransform InnerSimulatedRoot(FQuat(FVector::UpVector, 1.1), FVector(90.0, 230.0, 0.0));
	static const FTransform RootMotionDelta(FVector(10.0, 0.0, 0.0));

	// Records whether an Offset Root Bone scope is visible during its update, and when it updated.
	class FScopeObserverNode : public FUAFAnimNode
	{
	public:
		FScopeObserverNode(FUAFAnimGraphUpdateContext& Context, int32& InUpdateCounter)
			: FUAFAnimNode(Context)
			, UpdateCounter(InUpdateCounter)
		{
			InitializeAs<FScopeObserverNode>(Context);
			SetPostAnimOp(&PostOp);
		}

		bool bSawRootOffset = false;
		int32 UpdateOrder = INDEX_NONE;
		Tests::FUAFDummyPostAnimOp PostOp;

	protected:
		virtual void PreUpdate(FUAFAnimGraphUpdateContext& Context) override
		{
			bSawRootOffset = Context.FindScoped<FRootOffsetScope>() != nullptr;
			UpdateOrder = UpdateCounter++;
		}

	private:
		int32& UpdateCounter;
	};

	// Updates two children side by side and blends nothing.
	class FTestPairNode : public FUAFAnimNode
	{
	public:
		FTestPairNode(FUAFAnimGraphUpdateContext& Context, const FUAFAnimNodePtr& InFirst, const FUAFAnimNodePtr& InSecond)
			: FUAFAnimNode(Context)
			, PostOp(2)
		{
			InitializeAs<FTestPairNode>(Context);
			AddChild(InFirst);
			AddChild(InSecond);
			SetPostAnimOp(&PostOp);
		}

		Tests::FUAFDummyPostAnimOp PostOp;
	};

	[[nodiscard]] static FTransform GetSteeringRoot(FUAFAnimNode* InSteering)
	{
		const FUAFSteeringAnimOp* AnimOp = GetInstalledAnimOp<FUAFSteeringAnimOp>(InSteering);
		REQUIRE(AnimOp != nullptr);
		return AnimOp->RootBoneTransform;
	}

	// Builds an Offset Root Bone over a Steering node over a leaf, and returns the Steering node.
	[[nodiscard]] static FUAFAnimNode* BuildOffsetRootBoneOverSteering(FNodeTestGraph& Graph, const FUAFOffsetRootBoneNodeDesc& InOffsetRootBoneDesc, const FUAFSteeringNodeDesc& InSteeringDesc)
	{
		FUAFAnimNode* Steering = nullptr;
		Graph.Build([&InOffsetRootBoneDesc, &InSteeringDesc, &Steering](FUAFAnimGraphUpdateContext& Context)
		{
			FUAFAnimNodePtr SteeringNode = MakeAnimNode<FUAFSteeringNode>(Context, InSteeringDesc, MakeAnimNode<FTestLeafNode>(Context));
			Steering = SteeringNode.GetReference();
			return MakeAnimNode<FUAFOffsetRootBoneNode>(Context, InOffsetRootBoneDesc, SteeringNode);
		});
		return Steering;
	}
}

TEST_CASE("UAFRootTransform.GetMeshTransformWorldReturnsIdentityForNull", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::RootTransformTests;

	CHECK(GetMeshTransformWorld(nullptr).Equals(FTransform::Identity, Tolerance));
}

TEST_CASE("FUAFSteeringNode.WithoutAMeshTransformComponentUsesIdentity", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::RootTransformTests;

	const FUAFSteeringNodeDesc SteeringDesc;

	// The instance is not a module instance, so the node resolves no mesh transform component.
	FNodeTestGraph Graph(/*bInWithModuleInstance=*/false);
	Graph.Build([&SteeringDesc](FUAFAnimGraphUpdateContext& Context)
	{
		return MakeAnimNode<FUAFSteeringNode>(Context, SteeringDesc, MakeAnimNode<FTestLeafNode>(Context));
	});
	Graph.Update(DeltaTime);

	CHECK(GetSteeringRoot(Graph.Root.GetReference()).Equals(FTransform::Identity, Tolerance));
}

TEST_CASE("FUAFSteeringNode.WithoutOffsetRootBoneUsesTheMeshTransform", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::RootTransformTests;

	const FUAFSteeringNodeDesc SteeringDesc;

	FNodeTestGraph Graph;
	Graph.SetMeshTransform(MeshTransform);
	Graph.Build([&SteeringDesc](FUAFAnimGraphUpdateContext& Context)
	{
		return MakeAnimNode<FUAFSteeringNode>(Context, SteeringDesc, MakeAnimNode<FTestLeafNode>(Context));
	});
	Graph.Update(DeltaTime);

	CHECK(GetSteeringRoot(Graph.Root.GetReference()).Equals(MeshTransform, Tolerance));
}

TEST_CASE("FUAFOffsetRootBoneNode.ReadsTheMeshTransformComponent", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::RootTransformTests;

	const FUAFOffsetRootBoneNodeDesc OffsetRootBoneDesc;

	FNodeTestGraph Graph;
	Graph.SetMeshTransform(MeshTransform);
	Graph.Build([&OffsetRootBoneDesc](FUAFAnimGraphUpdateContext& Context)
	{
		return MakeAnimNode<FUAFOffsetRootBoneNode>(Context, OffsetRootBoneDesc, MakeAnimNode<FTestLeafNode>(Context));
	});

	Graph.Update(DeltaTime);
	const FUAFOffsetRootBoneAnimOp* AnimOp = GetInstalledAnimOp<FUAFOffsetRootBoneAnimOp>(Graph.Root);
	REQUIRE(AnimOp != nullptr);
	CHECK(AnimOp->MeshComponentTransformWorld.Equals(MeshTransform, Tolerance));

	// The mesh moves between frames.
	const FTransform MovedMesh = MeshTransform * FTransform(FVector(25.0, 0.0, 0.0));
	Graph.SetMeshTransform(MovedMesh);
	Graph.Update(DeltaTime);
	CHECK(AnimOp->MeshComponentTransformWorld.Equals(MovedMesh, Tolerance));
}

TEST_CASE("FUAFSteeringNode.UnderAnInactiveOffsetRootBoneUsesTheMeshTransform", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::RootTransformTests;

	const FUAFOffsetRootBoneNodeDesc OffsetRootBoneDesc;
	const FUAFSteeringNodeDesc SteeringDesc;

	FNodeTestGraph Graph;
	Graph.SetMeshTransform(MeshTransform);
	FUAFAnimNode* Steering = BuildOffsetRootBoneOverSteering(Graph, OffsetRootBoneDesc, SteeringDesc);

	// The Offset Root Bone has not evaluated yet, so it reports the mesh.
	Graph.Update(DeltaTime);

	CHECK(GetSteeringRoot(Steering).Equals(MeshTransform, Tolerance));
}

TEST_CASE("FUAFSteeringNode.UnderAnOffsetRootBoneUsesItsSimulatedRoot", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::RootTransformTests;

	const FUAFOffsetRootBoneNodeDesc OffsetRootBoneDesc;
	const FUAFSteeringNodeDesc SteeringDesc;

	FNodeTestGraph Graph;
	Graph.SetMeshTransform(MeshTransform);
	FUAFAnimNode* Steering = BuildOffsetRootBoneOverSteering(Graph, OffsetRootBoneDesc, SteeringDesc);

	REQUIRE(SetSimulatedRoot(Graph.Root.GetReference(), SimulatedRoot));
	Graph.Update(DeltaTime);

	CHECK(GetSteeringRoot(Steering).Equals(SimulatedRoot, Tolerance));
}

TEST_CASE("FUAFSteeringNode.UnderAnOffsetRootBoneSeesTheRootTheOpSimulatedLastFrame", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::RootTransformTests;

	FMemMark MemMark(FMemStack::Get());

	FRootMotionPoseFixture Fixture;
	REQUIRE(Fixture.Setup());

	const FUAFOffsetRootBoneNodeDesc OffsetRootBoneDesc;
	const FUAFSteeringNodeDesc SteeringDesc;

	// A scaled mesh shows that the simulated root keeps the mesh scale.
	const FTransform ScaledMesh(MeshTransform.GetRotation(), MeshTransform.GetTranslation(), FVector(2.0));

	FNodeTestGraph Graph;
	Graph.SetMeshTransform(ScaledMesh);
	FUAFAnimNode* Steering = BuildOffsetRootBoneOverSteering(Graph, OffsetRootBoneDesc, SteeringDesc);

	Graph.Update(DeltaTime);
	FUAFOffsetRootBoneAnimOp* OffsetRootBoneOp = GetInstalledAnimOp<FUAFOffsetRootBoneAnimOp>(Graph.Root);
	REQUIRE(OffsetRootBoneOp != nullptr);

	static_cast<void>(Fixture.Evaluate(*OffsetRootBoneOp, RootMotionDelta));
	const FTransform EvaluatedRoot = OffsetRootBoneOp->GetSimulatedRootTransformWorld();
	REQUIRE_FALSE(EvaluatedRoot.Equals(ScaledMesh, Tolerance));

	Graph.Update(DeltaTime);

	const FTransform SteeringRoot = GetSteeringRoot(Steering);
	CHECK(SteeringRoot.Equals(EvaluatedRoot, Tolerance));
	CHECK(SteeringRoot.GetScale3D().Equals(ScaledMesh.GetScale3D(), Tolerance));
}

TEST_CASE("FUAFOffsetRootBoneNode.AlphaZeroReportsTheMeshToTheSubtree", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::RootTransformTests;

	FMemMark MemMark(FMemStack::Get());

	FRootMotionPoseFixture Fixture;
	REQUIRE(Fixture.Setup());

	FUAFOffsetRootBoneNodeDesc OffsetRootBoneDesc;
	OffsetRootBoneDesc.Alpha.SetConstantValue(0.0f);
	const FUAFSteeringNodeDesc SteeringDesc;

	FNodeTestGraph Graph;
	Graph.SetMeshTransform(MeshTransform);
	FUAFAnimNode* Steering = BuildOffsetRootBoneOverSteering(Graph, OffsetRootBoneDesc, SteeringDesc);

	// The update before an Alpha 0 evaluation still reports the last offset.
	REQUIRE(SetSimulatedRoot(Graph.Root.GetReference(), SimulatedRoot));
	Graph.Update(DeltaTime);
	CHECK(GetSteeringRoot(Steering).Equals(SimulatedRoot, Tolerance));

	FUAFOffsetRootBoneAnimOp* OffsetRootBoneOp = GetInstalledAnimOp<FUAFOffsetRootBoneAnimOp>(Graph.Root);
	REQUIRE(OffsetRootBoneOp != nullptr);
	static_cast<void>(Fixture.Evaluate(*OffsetRootBoneOp, RootMotionDelta));

	Graph.Update(DeltaTime);
	CHECK(GetSteeringRoot(Steering).Equals(MeshTransform, Tolerance));
}

TEST_CASE("FUAFSteeringNode.TheNearestOffsetRootBoneWins", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::RootTransformTests;

	const FUAFOffsetRootBoneNodeDesc OffsetRootBoneDesc;
	const FUAFSteeringNodeDesc SteeringDesc;
	FUAFAnimNode* Steering = nullptr;
	FUAFAnimNode* InnerOffsetRootBone = nullptr;

	FNodeTestGraph Graph;
	Graph.SetMeshTransform(MeshTransform);
	Graph.Build([&OffsetRootBoneDesc, &SteeringDesc, &Steering, &InnerOffsetRootBone](FUAFAnimGraphUpdateContext& Context)
	{
		FUAFAnimNodePtr SteeringNode = MakeAnimNode<FUAFSteeringNode>(Context, SteeringDesc, MakeAnimNode<FTestLeafNode>(Context));
		Steering = SteeringNode.GetReference();
		FUAFAnimNodePtr InnerNode = MakeAnimNode<FUAFOffsetRootBoneNode>(Context, OffsetRootBoneDesc, SteeringNode);
		InnerOffsetRootBone = InnerNode.GetReference();
		return MakeAnimNode<FUAFOffsetRootBoneNode>(Context, OffsetRootBoneDesc, InnerNode);
	});

	REQUIRE(SetSimulatedRoot(Graph.Root.GetReference(), SimulatedRoot));
	REQUIRE(SetSimulatedRoot(InnerOffsetRootBone, InnerSimulatedRoot));
	Graph.Update(DeltaTime);

	CHECK(GetSteeringRoot(Steering).Equals(InnerSimulatedRoot, Tolerance));
}

TEST_CASE("FUAFOffsetRootBoneNode.TheScopeEndsWithItsSubtree", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::RootTransformTests;

	const FUAFOffsetRootBoneNodeDesc OffsetRootBoneDesc;
	int32 UpdateCounter = 0;
	FScopeObserverNode* Inside = nullptr;
	FScopeObserverNode* Outside = nullptr;

	FNodeTestGraph Graph;
	Graph.SetMeshTransform(MeshTransform);
	Graph.Build([&OffsetRootBoneDesc, &UpdateCounter, &Inside, &Outside](FUAFAnimGraphUpdateContext& Context)
	{
		FUAFAnimNodePtr InsideNode = MakeAnimNode<FScopeObserverNode>(Context, UpdateCounter);
		Inside = static_cast<FScopeObserverNode*>(InsideNode.GetReference());
		FUAFAnimNodePtr OutsideNode = MakeAnimNode<FScopeObserverNode>(Context, UpdateCounter);
		Outside = static_cast<FScopeObserverNode*>(OutsideNode.GetReference());

		FUAFAnimNodePtr OffsetRootBone = MakeAnimNode<FUAFOffsetRootBoneNode>(Context, OffsetRootBoneDesc, InsideNode);
		return MakeAnimNode<FTestPairNode>(Context, OffsetRootBone, OutsideNode);
	});
	Graph.Update(DeltaTime);

	// The sibling updates after the Offset Root Bone's subtree, so it would see a scope left on the stack.
	REQUIRE(Outside->UpdateOrder > Inside->UpdateOrder);
	CHECK(Inside->bSawRootOffset);
	CHECK_FALSE(Outside->bSawRootOffset);
}
