// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "TestHarness.h"

#include "EngineLogs.h"
#include "Logging/LogScopedVerbosityOverride.h"
#include "UAFAnimTreeNodeTestTypes.h"
#include "UAFAssetInstance.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"
#include "UAF/AnimNodeCore/UAFAnimNodeReferenceCollector.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimNodeCore/UAFAnimTree.h"
#include "UAF/AnimNodes/UAFAnimTreeNode.h"
#include "UObject/Package.h"

#include <catch2/catch_test_macros.hpp>

// Regression coverage for UE-404567.
//
// An anim tree whose root is an anim tree node that references the same tree built itself until the stack overflowed.
// Until node construction stops recursing, an anim tree node does not build an anim tree that is already in use higher
// in the graph.

namespace UE::UAF::AnimTreeNodeTests
{
	// Holds two anim tree nodes for the same anim tree
	class FTestPairNode : public FUAFAnimNode
	{
	public:
		FTestPairNode(FUAFAnimGraphUpdateContext& Context, UUAFAnimTree* AnimTree)
			: FUAFAnimNode(Context)
		{
			InitializeAs<FTestPairNode>(Context);

			FUAFAnimTreeNodeDesc TreeDesc;
			TreeDesc.AnimTree = AnimTree;
			AddChild(TreeDesc.CreateInstance(Context));
			AddChild(TreeDesc.CreateInstance(Context));
		}
	};

	// The shape of a built hierarchy
	struct FHierarchyShape
	{
		// Every node in the hierarchy, the root included
		int32 NumNodes = 0;

		// The number of nodes on the longest path from the root to a leaf, the root and the leaf included
		int32 MaxDepth = 0;
	};

	// Measured without recursion, because a runaway hierarchy can be too deep to recurse into
	static FHierarchyShape MeasureHierarchy(const FUAFAnimNode& Root)
	{
		FHierarchyShape Shape;

		TArray<TPair<const FUAFAnimNode*, int32>> Pending;
		Pending.Emplace(&Root, 1);

		while (!Pending.IsEmpty())
		{
			const TPair<const FUAFAnimNode*, int32> Entry = Pending.Pop(EAllowShrinking::No);
			++Shape.NumNodes;
			Shape.MaxDepth = FMath::Max(Shape.MaxDepth, Entry.Value);

			for (const FUAFAnimNodePtr& Child : Entry.Key->GetChildren())
			{
				if (Child.IsValid())
				{
					Pending.Emplace(Child.GetReference(), Entry.Value + 1);
				}
			}
		}

		return Shape;
	}

	static TInstancedStruct<FUAFAnimNodeDesc> MakeTreeDesc(UUAFAnimTree* AnimTree)
	{
		FUAFAnimTreeNodeDesc TreeDesc;
		TreeDesc.AnimTree = AnimTree;
		return TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFAnimTreeNodeDesc>(TreeDesc);
	}

	static void SetRoot(UUAFAnimTree* AnimTree, const TInstancedStruct<FUAFAnimNodeDesc>& RootDesc)
	{
		AnimTree->NodeDesc = FUAFAnimNodeDescEx::Make(RootDesc, {});
	}

	// Builds an anim tree node for AnimTree the way the runtime does, and measures the hierarchy it builds.
	// Anim nodes must be destroyed inside a live update context, so the hierarchy does not outlive this function.
	static FHierarchyShape BuildAndMeasure(UUAFAnimTree* AnimTree)
	{
		FUAFAssetInstance VariablesOwner;
		FUAFAnimNodeReferenceCollector GCReferences;
		FUAFAnimGraphUpdateContext Context(nullptr, &VariablesOwner, GCReferences, 0.0f);

		const FUAFAnimNodePtr Root = MakeTreeDesc(AnimTree).Get().CreateInstance(Context);
		return Root.IsValid() ? MeasureHierarchy(*Root) : FHierarchyShape();
	}
}

UE::UAF::FUAFAnimNodePtr FUAFAnimTreeTestPairDesc::CreateInstance(UE::UAF::FUAFAnimGraphUpdateContext& Context) const
{
	return UE::UAF::MakeAnimNode<UE::UAF::AnimTreeNodeTests::FTestPairNode>(Context, AnimTree);
}

TEST_CASE("FUAFAnimTreeNode.SelfReferenceIsNotBuiltAgain", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::AnimTreeNodeTests;

	// The setup from the bug report: the tree's root is an anim tree node that references the tree itself
	UUAFAnimTree* AnimTree = NewObject<UUAFAnimTree>(GetTransientPackage());
	SetRoot(AnimTree, MakeTreeDesc(AnimTree));

	// The refusal logs a warning, which this test expects
	FLogScopedVerbosityOverride AnimLogSuppressor(&LogAnimation, ELogVerbosity::Fatal);
	const FHierarchyShape Shape = BuildAndMeasure(AnimTree);

	// The outer anim tree node, the inner one that is refused, then the null pose of the inner one
	CHECK(Shape.NumNodes == 3);
	CHECK(Shape.MaxDepth == 3);
}

TEST_CASE("FUAFAnimTreeNode.IndirectSelfReferenceIsNotBuiltAgain", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::AnimTreeNodeTests;

	// Tree A uses tree B, which uses tree A again
	UUAFAnimTree* AnimTreeA = NewObject<UUAFAnimTree>(GetTransientPackage());
	UUAFAnimTree* AnimTreeB = NewObject<UUAFAnimTree>(GetTransientPackage());
	SetRoot(AnimTreeA, MakeTreeDesc(AnimTreeB));
	SetRoot(AnimTreeB, MakeTreeDesc(AnimTreeA));

	FLogScopedVerbosityOverride AnimLogSuppressor(&LogAnimation, ELogVerbosity::Fatal);
	const FHierarchyShape Shape = BuildAndMeasure(AnimTreeA);

	// A, then B, then the refused A, then its null pose
	CHECK(Shape.NumNodes == 4);
	CHECK(Shape.MaxDepth == 4);
}

TEST_CASE("FUAFAnimTreeNode.SameTreeSideBySideIsBuilt", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::AnimTreeNodeTests;

	// Tree Outer holds two uses of tree Inner side by side. Neither use is inside the other, so both must build.
	// Inner has no root, so each of its nodes outputs a null pose.
	UUAFAnimTree* InnerTree = NewObject<UUAFAnimTree>(GetTransientPackage());
	UUAFAnimTree* OuterTree = NewObject<UUAFAnimTree>(GetTransientPackage());

	FUAFAnimTreeTestPairDesc PairDesc;
	PairDesc.AnimTree = InnerTree;
	SetRoot(OuterTree, TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFAnimTreeTestPairDesc>(PairDesc));

	const FHierarchyShape Shape = BuildAndMeasure(OuterTree);

	// Outer, the pair, then an Inner node and its null pose for each side
	CHECK(Shape.NumNodes == 6);
	CHECK(Shape.MaxDepth == 4);
}
