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
#include "UAF/AnimNodes/UAFBlendSpaceParameterOverrideNode.h"

#include <catch2/catch_test_macros.hpp>

namespace UE::UAF::BlendSpaceParameterOverrideNodeTests
{
	// Stands in for a blend space player: records the scope it sees when it updates
	class FScopeReaderLeafNode : public FUAFAnimNode
	{
	public:
		explicit FScopeReaderLeafNode(FUAFAnimGraphUpdateContext& Context)
			: FUAFAnimNode(Context)
		{
			InitializeAs<FScopeReaderLeafNode>(Context);

			// A leaf must produce an output
			SetPostAnimOp(&PostOp);
		}

		virtual void PreUpdate(FUAFAnimGraphUpdateContext& Context) override
		{
			if (const FUAFBlendSpaceParametersScope* Scope = Context.FindScoped<FUAFBlendSpaceParametersScope>())
			{
				UpdateScope = Scope->BlendParameters;
			}
			else
			{
				UpdateScope.Reset();
			}
		}

		TOptional<FVector> UpdateScope;

	private:
		Tests::FUAFDummyPostAnimOp PostOp;
	};

	// Sits above the override: the scope must not reach it, neither before nor after its child updated
	class FScopeProbeNode : public FUAFModifierAnimNode
	{
	public:
		FScopeProbeNode(FUAFAnimGraphUpdateContext& Context, const FUAFModifierAnimNodeDesc& Desc, const FUAFAnimNodePtr& Child)
			: FUAFModifierAnimNode(Context)
		{
			InitializeAs<FScopeProbeNode>(Context);
			InitializeModifier(Context, Desc, Child);
		}

		virtual void PreUpdate(FUAFAnimGraphUpdateContext& Context) override
		{
			bSawScopeInPreUpdate = Context.FindScoped<FUAFBlendSpaceParametersScope>() != nullptr;
		}

		virtual void PostUpdate(FUAFAnimGraphUpdateContext& Context) override
		{
			bSawScopeInPostUpdate = Context.FindScoped<FUAFBlendSpaceParametersScope>() != nullptr;
		}

		bool bSawScopeInPreUpdate = false;
		bool bSawScopeInPostUpdate = false;
	};

	// Anim nodes must be created and destroyed inside a live update context, so every step opens its own scope.
	// A failed REQUIRE unwinds past the end of the test, so the graph tears itself down.
	struct FTestGraph
	{
		FUAFAssetInstance Instance;
		FUAFAnimNodeReferenceCollector GCReferences;
		FUAFAnimNodePtr Root;

		~FTestGraph()
		{
			if (Root.IsValid())
			{
				FUAFAnimGraphUpdateContext Context(nullptr, &Instance, GCReferences, 0.0f);
				Root = nullptr;
			}
		}
	};
}

TEST_CASE("FUAFBlendSpaceParameterOverrideNode.PushesItsPositionForTheNodesBelowIt", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::BlendSpaceParameterOverrideNodeTests;

	// The nodes read their descs after construction, so these outlive the graph
	FUAFModifierAnimNodeDesc ProbeDesc;
	FUAFBlendSpaceParameterOverrideNodeDesc OverrideDesc;
	OverrideDesc.XAxisSamplePoint = 0.25f;
	OverrideDesc.YAxisSamplePoint = -0.5f;

	FTestGraph Graph;
	FScopeReaderLeafNode* Leaf = nullptr;
	{
		FUAFAnimGraphUpdateContext Context(nullptr, &Graph.Instance, Graph.GCReferences, 0.0f);

		FUAFAnimNodePtr LeafNode = MakeAnimNode<FScopeReaderLeafNode>(Context);
		Leaf = static_cast<FScopeReaderLeafNode*>(LeafNode.GetReference());

		FUAFAnimNodePtr OverrideNode = MakeAnimNode<FUAFBlendSpaceParameterOverrideNode>(Context, OverrideDesc, LeafNode);
		Graph.Root = MakeAnimNode<FScopeProbeNode>(Context, ProbeDesc, OverrideNode);
	}

	{
		FUAFAnimGraphUpdateContext Context(nullptr, &Graph.Instance, Graph.GCReferences, 0.0f);
		const TArray<FUAFAnimOp*> AnimOps = UpdateGraph(Context, *Graph.Root);
		CHECK(!AnimOps.IsEmpty());
	}

	REQUIRE(Leaf->UpdateScope.IsSet());
	CHECK(Leaf->UpdateScope->X == 0.25);
	CHECK(Leaf->UpdateScope->Y == -0.5);
	CHECK(Leaf->UpdateScope->Z == 0.0);

	const FScopeProbeNode& Probe = *static_cast<const FScopeProbeNode*>(Graph.Root.GetReference());
	CHECK_FALSE(Probe.bSawScopeInPreUpdate);
	CHECK_FALSE(Probe.bSawScopeInPostUpdate);
}
