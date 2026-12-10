// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "TestHarness.h"

#include "AnimNodes/UAFLayerStackAnimNode.h"
#include "EngineLogs.h"
#include "Logging/LogScopedVerbosityOverride.h"
#include "UAFAssetInstance.h"
#include "UAFLayerStack.h"
#include "UAF/AnimNodeCore/UAFAnimNode.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"
#include "UAF/AnimNodeCore/UAFAnimNodeReferenceCollector.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimNodeCore/UAFAnimTree.h"
#include "UAF/AnimNodes/UAFAnimTreeNode.h"
#include "UObject/Package.h"

#include <catch2/catch_test_macros.hpp>

// Regression coverage for UE-404567: a layer stack that uses itself, directly or through other assets, built itself
// until the stack overflowed. Until node construction stops recursing, a layer stack node does not build a layer stack
// that is already in use higher in the graph.

namespace UE::UAF::Tests::LayerStackRecursion
{
	using namespace UE::UAF::Layering;

	// Counts the nodes in a hierarchy without recursion, because a runaway hierarchy can be too deep to recurse into
	static int32 CountNodes(const FUAFAnimNode& Root)
	{
		int32 NumNodes = 0;

		TArray<const FUAFAnimNode*> Pending;
		Pending.Add(&Root);

		while (!Pending.IsEmpty())
		{
			const FUAFAnimNode* Node = Pending.Pop(EAllowShrinking::No);
			++NumNodes;

			for (const FUAFAnimNodePtr& Child : Node->GetChildren())
			{
				if (Child.IsValid())
				{
					Pending.Add(Child.GetReference());
				}
			}
		}

		return NumNodes;
	}

	static TInstancedStruct<FUAFAnimNodeDesc> MakeLayerStackDesc(UUAFLayerStack* LayerStack)
	{
		FUAFLayerStackNodeDesc LayerStackDesc;
		LayerStackDesc.LayerStack = LayerStack;
		return TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFLayerStackNodeDesc>(LayerStackDesc);
	}

	// Builds a layer stack node for LayerStack the way the runtime does, and counts the nodes it builds.
	// Anim nodes must be destroyed inside a live update context, so the hierarchy does not outlive this function.
	static int32 BuildAndCount(UUAFLayerStack* LayerStack)
	{
		FUAFAssetInstance VariablesOwner;
		FUAFAnimNodeReferenceCollector GCReferences;
		FUAFAnimGraphUpdateContext Context(nullptr, &VariablesOwner, GCReferences, 0.0f);

		const FUAFAnimNodePtr Root = MakeLayerStackDesc(LayerStack).Get().CreateInstance(Context);
		return Root.IsValid() ? CountNodes(*Root) : 0;
	}
}

TEST_CASE("FUAFLayerStackNode.SelfReferenceIsNotBuiltAgain", "[UAF][UAFLayering][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::Tests::LayerStackRecursion;

	// The layer stack's base layer is a layer stack node that references the layer stack itself
	UUAFLayerStack* LayerStack = NewObject<UUAFLayerStack>(GetTransientPackage());
	LayerStack->AnimNodeLayerConfig.BaseNodeDesc = FUAFAnimNodeDescEx::Make(MakeLayerStackDesc(LayerStack), {});

	// The refusal logs a warning, which this test expects
	FLogScopedVerbosityOverride AnimLogSuppressor(&LogAnimation, ELogVerbosity::Fatal);

	// The outer layer stack node, then the refused inner one. A refused layer stack builds no layers and outputs a null
	// pose itself.
	CHECK(BuildAndCount(LayerStack) == 2);
}

TEST_CASE("FUAFLayerStackNode.SelfReferenceThroughAnAnimTreeIsNotBuiltAgain", "[UAF][UAFLayering][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::Tests::LayerStackRecursion;

	// The layer stack's base layer is an anim tree, whose root uses the layer stack again
	UUAFLayerStack* LayerStack = NewObject<UUAFLayerStack>(GetTransientPackage());
	UUAFAnimTree* AnimTree = NewObject<UUAFAnimTree>(GetTransientPackage());

	FUAFAnimTreeNodeDesc TreeDesc;
	TreeDesc.AnimTree = AnimTree;
	LayerStack->AnimNodeLayerConfig.BaseNodeDesc = FUAFAnimNodeDescEx::Make(TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFAnimTreeNodeDesc>(TreeDesc), {});
	AnimTree->NodeDesc = FUAFAnimNodeDescEx::Make(MakeLayerStackDesc(LayerStack), {});

	FLogScopedVerbosityOverride AnimLogSuppressor(&LogAnimation, ELogVerbosity::Fatal);

	// The layer stack, the anim tree, then the refused layer stack
	CHECK(BuildAndCount(LayerStack) == 3);
}
