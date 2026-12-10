// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "TestHarness.h"

#include "UAFAnimNodeTests.h"
#include "UAFAssetInstance.h"
#include "UAF/AnimNodeCore/UAFAnimNodeReferenceCollector.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimNodeCore/UAFModifierAnimNode.h"
#include "UAF/AnimNodeCore/UAFModifierAnimNodeDesc.h"
#include "UAF/AnimOps/UAFNullAnimOp.h"

#include <catch2/catch_test_macros.hpp>

namespace UE::UAF::ModifierAnimNodeTests
{
	// Produces one output, so a modifier above it has a pose to consume
	class FTestLeafNode : public FUAFAnimNode
	{
	public:
		explicit FTestLeafNode(FUAFAnimGraphUpdateContext& Context)
			: FUAFAnimNode(Context)
		{
			InitializeAs<FTestLeafNode>(Context);

			// A leaf must produce an output
			SetPostAnimOp(&PostOp);
		}

		Tests::FUAFDummyPostAnimOp PostOp;
	};

	// A modifier that applies one AnimOp to its child's pose. It installs the AnimOp once and never tests
	// for a child, which is the contract the modifier base offers
	class FTestModifierNode : public FUAFModifierAnimNode
	{
	public:
		FTestModifierNode(FUAFAnimGraphUpdateContext& Context, const FUAFModifierAnimNodeDesc& Desc, const FUAFAnimNodePtr& Child = nullptr)
			: FUAFModifierAnimNode(Context)
			, ModifyOp(1)
		{
			InitializeAs<FTestModifierNode>(Context);
			InitializeModifier(Context, Desc, Child);

			SetPostAnimOp(&ModifyOp);
		}

		// SetChild is protected, and only the notify injection site may reach it, through FUAFAnimNodeInjectionAccess.
		// These tests stand in for that caller, so the test node opts in on its own behalf.
		void SetTestChild(FUAFAnimGraphUpdateContext& Context, const FUAFAnimNodePtr& Child)
		{
			SetChild(Context, Child);
		}

		Tests::FUAFDummyPostAnimOp ModifyOp;
	};

	// A modifier whose pre-AnimOp pairs with its post-AnimOp: the first pushes what the second pops, which
	// is what FUAFPoseHistoryNode does. The pair always runs together
	class FTestPrePostModifierNode : public FUAFModifierAnimNode
	{
	public:
		FTestPrePostModifierNode(FUAFAnimGraphUpdateContext& Context, const FUAFModifierAnimNodeDesc& Desc, const FUAFAnimNodePtr& Child = nullptr)
			: FUAFModifierAnimNode(Context)
			, ModifyOp(1)
		{
			InitializeAs<FTestPrePostModifierNode>(Context);
			InitializeModifier(Context, Desc, Child);

			SetPreAnimOp(&PrepareOp);
			SetPostAnimOp(&ModifyOp);
		}

		void SetTestChild(FUAFAnimGraphUpdateContext& Context, const FUAFAnimNodePtr& Child)
		{
			SetChild(Context, Child);
		}

		Tests::FUAFDummyPreAnimOp PrepareOp;
		Tests::FUAFDummyPostAnimOp ModifyOp;
	};

	// A modifier that passes its child's pose through, which is what FUAFCallFunctionNode does
	class FTestPassThroughNode : public FUAFModifierAnimNode
	{
	public:
		FTestPassThroughNode(FUAFAnimGraphUpdateContext& Context, const FUAFModifierAnimNodeDesc& Desc, const FUAFAnimNodePtr& Child = nullptr)
			: FUAFModifierAnimNode(Context)
		{
			InitializeAs<FTestPassThroughNode>(Context);
			InitializeModifier(Context, Desc, Child);
		}

		void SetTestChild(FUAFAnimGraphUpdateContext& Context, const FUAFAnimNodePtr& Child)
		{
			SetChild(Context, Child);
		}
	};

	// Anim nodes must be created and destroyed inside a live update context, so every step opens its own
	// scope. The desc carries no Input, which is what an unconnected pose pin gives
	template<typename NodeType>
	struct TTestGraph
	{
		FUAFAssetInstance Instance;
		FUAFAnimNodeReferenceCollector GCReferences;
		FUAFModifierAnimNodeDesc Desc;
		FUAFAnimNodePtr Root;

		~TTestGraph()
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

			Root = MakeAnimNode<NodeType>(Context, Desc);
		}

		// Builds the node with its child already in hand, which is what a factory does
		void BuildWithChild()
		{
			FUAFAnimGraphUpdateContext Context(nullptr, &Instance, GCReferences, 0.0f);

			FUAFAnimNodePtr Leaf = MakeAnimNode<FTestLeafNode>(Context);
			Root = MakeAnimNode<NodeType>(Context, Desc, Leaf);
		}

		void AttachChild()
		{
			FUAFAnimGraphUpdateContext Context(nullptr, &Instance, GCReferences, 0.0f);

			GetNode().SetTestChild(Context, MakeAnimNode<FTestLeafNode>(Context));
		}

		void DetachChild()
		{
			FUAFAnimGraphUpdateContext Context(nullptr, &Instance, GCReferences, 0.0f);

			GetNode().SetTestChild(Context, nullptr);
		}

		// Runs one update pass and returns the AnimOps the graph queued
		TArray<FUAFAnimOp*> Update()
		{
			FUAFAnimGraphUpdateContext Context(nullptr, &Instance, GCReferences, 0.0f);
			return UpdateGraph(Context, *Root);
		}

		void Destroy()
		{
			FUAFAnimGraphUpdateContext Context(nullptr, &Instance, GCReferences, 0.0f);
			Root = nullptr;
		}

		[[nodiscard]] NodeType& GetNode() const
		{
			return *static_cast<NodeType*>(Root.GetReference());
		}
	};
}

TEST_CASE("FUAFModifierAnimNode.NoChildInstallsTheNullPoseNode", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ModifierAnimNodeTests;

	TTestGraph<FTestModifierNode> Graph;
	Graph.Build();

	// The desc carries no Input, so the base installs the null pose node in the child slot
	REQUIRE(Graph.GetNode().GetChild().IsValid());
	CHECK(Graph.GetNode().GetChild()->GetPostAnimOp() == FUAFNullAnimOp::Get());

	const TArray<FUAFAnimOp*> AnimOps = Graph.Update();

	// The null pose node pushes the empty pose, then the modifier's own AnimOp consumes it
	REQUIRE(AnimOps.Num() == 2);
	CHECK(AnimOps[0] == FUAFNullAnimOp::Get());
	CHECK(AnimOps[1] == &Graph.GetNode().ModifyOp);

	Graph.Destroy();
}

TEST_CASE("FUAFModifierAnimNode.ConstructorChildInstallsTheAnimOp", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ModifierAnimNodeTests;

	TTestGraph<FTestModifierNode> Graph;
	Graph.BuildWithChild();

	const TArray<FUAFAnimOp*> AnimOps = Graph.Update();

	// The desc carries no Input, so the child came through the constructor. FUAFChooserPlayerNodeBase and
	// FMotionMatchingNode wrap a chosen asset that way
	REQUIRE(AnimOps.Num() == 2);
	CHECK(AnimOps[1] == &Graph.GetNode().ModifyOp);

	Graph.Destroy();
}

TEST_CASE("FUAFModifierAnimNode.ConstructorChildReplacesTheNullPoseNode", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ModifierAnimNodeTests;

	TTestGraph<FTestModifierNode> Graph;
	Graph.BuildWithChild();

	// A real child leaves no null pose node behind
	REQUIRE(Graph.GetNode().GetChild().IsValid());
	CHECK(Graph.GetNode().GetChild()->GetPostAnimOp() != FUAFNullAnimOp::Get());

	Graph.Destroy();
}

TEST_CASE("FUAFModifierAnimNode.ChildAddedAfterConstructionInstallsTheAnimOp", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ModifierAnimNodeTests;

	TTestGraph<FTestModifierNode> Graph;
	Graph.Build();
	Graph.AttachChild();

	const TArray<FUAFAnimOp*> AnimOps = Graph.Update();

	// A modifier can take a child after it was built, as FUAFNotifyInjectionSiteAnimNode::HandleModifierDespawns does
	// when it removes the modifier below.
	// The child replaces the null pose node the constructor installed.
	REQUIRE(AnimOps.Num() == 2);
	CHECK(AnimOps[0] == Graph.GetNode().GetChild()->GetPostAnimOp());
	CHECK(AnimOps[1] == &Graph.GetNode().ModifyOp);

	Graph.Destroy();
}

TEST_CASE("FUAFModifierAnimNode.ChildKeepsItsAnimOpOnASecondUpdate", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ModifierAnimNodeTests;

	TTestGraph<FTestModifierNode> Graph;
	Graph.Build();
	Graph.AttachChild();
	Graph.Update();

	// Reading it a second time catches an install that only holds for one pass
	const TArray<FUAFAnimOp*> AnimOps = Graph.Update();

	REQUIRE(AnimOps.Num() == 2);
	CHECK(AnimOps[1] == &Graph.GetNode().ModifyOp);

	Graph.Destroy();
}

TEST_CASE("FUAFModifierAnimNode.ChildRemovedFallsBackToTheNullPoseNode", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ModifierAnimNodeTests;

	TTestGraph<FTestModifierNode> Graph;
	Graph.Build();
	Graph.AttachChild();
	Graph.Update();

	Graph.DetachChild();

	const TArray<FUAFAnimOp*> AnimOps = Graph.Update();

	// The injection site detaches a child to re-parent it. The null pose node takes the empty slot, so the
	// modifier's AnimOp still has a pose to read
	REQUIRE(Graph.GetNode().GetChild().IsValid());
	REQUIRE(AnimOps.Num() == 2);
	CHECK(AnimOps[0] == FUAFNullAnimOp::Get());
	CHECK(AnimOps[1] == &Graph.GetNode().ModifyOp);

	Graph.Destroy();
}

TEST_CASE("FUAFModifierAnimNode.ChildRestoredAfterRemovalInstallsTheAnimOp", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ModifierAnimNodeTests;

	TTestGraph<FTestModifierNode> Graph;
	Graph.Build();
	Graph.AttachChild();
	Graph.Update();

	Graph.DetachChild();
	Graph.Update();

	Graph.AttachChild();

	const TArray<FUAFAnimOp*> AnimOps = Graph.Update();

	// The node has to survive a full detach and attach cycle, not just the first attach
	REQUIRE(AnimOps.Num() == 2);
	CHECK(AnimOps[1] == &Graph.GetNode().ModifyOp);

	Graph.Destroy();
}

TEST_CASE("FUAFModifierAnimNode.PassThroughModifierKeepsPassingThrough", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ModifierAnimNodeTests;

	TTestGraph<FTestPassThroughNode> Graph;
	Graph.Build();
	Graph.AttachChild();

	const TArray<FUAFAnimOp*> AnimOps = Graph.Update();

	// This modifier installs no AnimOp, so its child's pose is its output. Only the leaf contributes
	REQUIRE(AnimOps.Num() == 1);
	CHECK(Graph.GetNode().GetPostAnimOp() == nullptr);

	Graph.Destroy();
}

TEST_CASE("FUAFModifierAnimNode.NoChildStillRunsBothAnimOps", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ModifierAnimNodeTests;

	TTestGraph<FTestPrePostModifierNode> Graph;
	Graph.Build();

	const TArray<FUAFAnimOp*> AnimOps = Graph.Update();

	// The pre-AnimOp runs first, then the null pose node gives the post-AnimOp a pose to read, so both
	// AnimOps of the pair still run. FUAFPoseHistoryNode reaches this path
	REQUIRE(AnimOps.Num() == 3);
	CHECK(AnimOps[0] == &Graph.GetNode().PrepareOp);
	CHECK(AnimOps[1] == FUAFNullAnimOp::Get());
	CHECK(AnimOps[2] == &Graph.GetNode().ModifyOp);

	Graph.Destroy();
}

TEST_CASE("FUAFModifierAnimNode.ChildInstallsBothAnimOps", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ModifierAnimNodeTests;

	TTestGraph<FTestPrePostModifierNode> Graph;
	Graph.Build();
	Graph.AttachChild();

	const TArray<FUAFAnimOp*> AnimOps = Graph.Update();

	// The modifier's pre-AnimOp runs, then the leaf produces its pose, then the modifier's post-AnimOp
	// consumes it
	REQUIRE(AnimOps.Num() == 3);
	CHECK(AnimOps[0] == &Graph.GetNode().PrepareOp);
	CHECK(AnimOps[2] == &Graph.GetNode().ModifyOp);

	Graph.Destroy();
}

TEST_CASE("FUAFModifierAnimNode.ChildRemovedKeepsBothAnimOps", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ModifierAnimNodeTests;

	TTestGraph<FTestPrePostModifierNode> Graph;
	Graph.Build();
	Graph.AttachChild();
	Graph.Update();

	Graph.DetachChild();

	const TArray<FUAFAnimOp*> AnimOps = Graph.Update();

	// The null pose node replaces the detached child, so both AnimOps keep running against a pose
	REQUIRE(AnimOps.Num() == 3);
	CHECK(AnimOps[0] == &Graph.GetNode().PrepareOp);
	CHECK(AnimOps[1] == FUAFNullAnimOp::Get());
	CHECK(AnimOps[2] == &Graph.GetNode().ModifyOp);

	Graph.Destroy();
}

TEST_CASE("FUAFModifierAnimNode.ChildlessNodeKeepsItsOwnAnimOps", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ModifierAnimNodeTests;

	TTestGraph<FTestPrePostModifierNode> Graph;
	Graph.Build();

	// The base never swaps a modifier's AnimOps, so the node reads back what it set
	CHECK(Graph.GetNode().GetPreAnimOp() == &Graph.GetNode().PrepareOp);
	CHECK(Graph.GetNode().GetPostAnimOp() == &Graph.GetNode().ModifyOp);

	Graph.Destroy();
}

TEST_CASE("FUAFModifierAnimNode.PassThroughModifierWithNoChildProducesTheNullAnimOp", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::ModifierAnimNodeTests;

	TTestGraph<FTestPassThroughNode> Graph;
	Graph.Build();

	const TArray<FUAFAnimOp*> AnimOps = Graph.Update();

	// A pass-through with nothing to pass through still owes the graph one output. The null pose node
	// produces it
	REQUIRE(AnimOps.Num() == 1);
	CHECK(AnimOps[0] == FUAFNullAnimOp::Get());

	Graph.Destroy();
}
