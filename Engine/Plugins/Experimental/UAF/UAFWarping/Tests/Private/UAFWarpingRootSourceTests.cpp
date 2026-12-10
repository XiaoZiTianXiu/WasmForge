// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TestHarness.h"

#include "AnimNode/UAFAlignWarpAnimNode.h"
#include "AnimNode/UAFPlannedAlignmentWarpAnimNode.h"
#include "AnimNode/UAFStrafeWarpingNode.h"
#include "AnimNode/UAFWarpToTargetNode.h"
#include "UAFWarpingTestFixtures.h"
#include "UAF/AnimNodes/UAFOffsetRootBoneNode.h"

#include <catch2/catch_test_macros.hpp>

namespace UE::UAF::WarpingRootSourceTests
{
	using WarpingTests::DeltaTime;
	using WarpingTests::FNodeTestGraph;
	using WarpingTests::FTestTimelineLeafNode;
	using WarpingTests::GetInstalledAnimOp;
	using WarpingTests::MeshTransform;
	using WarpingTests::SetSimulatedRoot;
	using WarpingTests::SimulatedRoot;
	using WarpingTests::Tolerance;

	// Builds InMakeWarpNode alone, or under an Offset Root Bone that already simulated SimulatedRoot.
	// Returns the root bone transform the warp node's AnimOp received.
	template<typename AnimOpType>
	[[nodiscard]] FTransform UpdateAndReadRoot(TFunctionRef<FUAFAnimNodePtr(FUAFAnimGraphUpdateContext&)> InMakeWarpNode, bool bInUnderOffsetRootBone)
	{
		const FUAFOffsetRootBoneNodeDesc OffsetRootBoneDesc;
		FUAFAnimNode* WarpNode = nullptr;

		FNodeTestGraph Graph;
		Graph.SetMeshTransform(MeshTransform);
		Graph.Build([&OffsetRootBoneDesc, &WarpNode, InMakeWarpNode, bInUnderOffsetRootBone](FUAFAnimGraphUpdateContext& Context)
		{
			FUAFAnimNodePtr Node = InMakeWarpNode(Context);
			WarpNode = Node.GetReference();
			return bInUnderOffsetRootBone ? MakeAnimNode<FUAFOffsetRootBoneNode>(Context, OffsetRootBoneDesc, Node) : Node;
		});

		if (bInUnderOffsetRootBone)
		{
			REQUIRE(SetSimulatedRoot(Graph.Root.GetReference(), SimulatedRoot));
		}
		Graph.Update(DeltaTime);

		const AnimOpType* AnimOp = GetInstalledAnimOp<AnimOpType>(WarpNode);
		REQUIRE(AnimOp != nullptr);
		return AnimOp->RootBoneTransform;
	}
}

TEST_CASE("FUAFStrafeWarpingNode.ReadsItsRootFromTheMeshOrTheOffsetRootBone", "[UAF][UAFWarping][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::WarpingRootSourceTests;

	const FUAFStrafeWarpingNodeDesc Desc;
	auto MakeNode = [&Desc](FUAFAnimGraphUpdateContext& Context)
	{
		return MakeAnimNode<FUAFStrafeWarpingNode>(Context, Desc);
	};

	CHECK(UpdateAndReadRoot<FUAFStrafeWarpingPostAnimOp>(MakeNode, false).Equals(MeshTransform, Tolerance));
	CHECK(UpdateAndReadRoot<FUAFStrafeWarpingPostAnimOp>(MakeNode, true).Equals(SimulatedRoot, Tolerance));
}

TEST_CASE("FUAFWarpToTargetNode.ReadsItsRootFromTheMeshOrTheOffsetRootBone", "[UAF][UAFWarping][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::WarpingRootSourceTests;

	const FUAFWarpToTargetNodeDesc Desc;
	auto MakeNode = [&Desc](FUAFAnimGraphUpdateContext& Context)
	{
		return MakeAnimNode<FUAFWarpToTargetNode>(Context, Desc);
	};

	CHECK(UpdateAndReadRoot<FUAFWarpToTargetPostAnimOp>(MakeNode, false).Equals(MeshTransform, Tolerance));
	CHECK(UpdateAndReadRoot<FUAFWarpToTargetPostAnimOp>(MakeNode, true).Equals(SimulatedRoot, Tolerance));
}

TEST_CASE("FUAFAlignWarpAnimNode.ReadsItsRootFromTheMeshOrTheOffsetRootBone", "[UAF][UAFWarping][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::WarpingRootSourceTests;

	// Align Warp reads its root in PostUpdate, inside a window its child's timeline reports.
	FUAFAlignWarpAnimNodeDesc Desc;
	Desc.SpanStartTime = 0.0f;
	Desc.SpanEndTime = 1.0f;
	auto MakeNode = [&Desc](FUAFAnimGraphUpdateContext& Context)
	{
		FUAFAnimNodePtr Timeline = MakeAnimNode<FTestTimelineLeafNode>(Context);
		static_cast<FTestTimelineLeafNode*>(Timeline.GetReference())->CurrentTime = 0.5f;
		return MakeAnimNode<FUAFAlignWarpAnimNode>(Context, Desc, Timeline);
	};

	CHECK(UpdateAndReadRoot<FUAFAlignWarpPostAnimOp>(MakeNode, false).Equals(MeshTransform, Tolerance));
	CHECK(UpdateAndReadRoot<FUAFAlignWarpPostAnimOp>(MakeNode, true).Equals(SimulatedRoot, Tolerance));
}

TEST_CASE("FUAFPlannedAlignmentWarpAnimNode.ReadsItsRootFromTheMeshOrTheOffsetRootBone", "[UAF][UAFWarping][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::WarpingRootSourceTests;

	// Planned Alignment Warp reads its root in PostUpdate, inside a window its child's timeline reports.
	FUAFPlannedAlignmentWarpAnimNodeDesc Desc;
	Desc.SpanStartTime = 0.0f;
	Desc.SpanEndTime = 1.0f;
	auto MakeNode = [&Desc](FUAFAnimGraphUpdateContext& Context)
	{
		FUAFAnimNodePtr Timeline = MakeAnimNode<FTestTimelineLeafNode>(Context);
		static_cast<FTestTimelineLeafNode*>(Timeline.GetReference())->CurrentTime = 0.5f;
		return MakeAnimNode<FUAFPlannedAlignmentWarpAnimNode>(Context, Desc, Timeline);
	};

	CHECK(UpdateAndReadRoot<FUAFPlannedAlignmentWarpPostAnimOp>(MakeNode, false).Equals(MeshTransform, Tolerance));
	CHECK(UpdateAndReadRoot<FUAFPlannedAlignmentWarpPostAnimOp>(MakeNode, true).Equals(SimulatedRoot, Tolerance));
}
