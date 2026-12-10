// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "TestHarness.h"

#include "AnimNode/UAFChooserPlayerNode.h"
#include "AnimNode/UAFProxyPlayerNode.h"
#include "UAF/AnimNodeCore/UAFAnimNodeReferenceCollector.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimOps/UAFNullAnimOp.h"

#include <catch2/catch_test_macros.hpp>

namespace UE::UAF::Chooser::PlayerNodeTests
{
	// Builds a node from the desc and updates it once. Returns the AnimOps the update produced.
	// The desc must outlive the node, the node references it.
	static TArray<FUAFAnimOp*> CreateAndUpdate(const FUAFAnimNodeDesc& Desc)
	{
		UObject* HostObject = nullptr;
		FUAFAssetInstance* VariablesOwner = nullptr;
		FUAFAnimNodeReferenceCollector GCReferences;

		FUAFAnimNodePtr Node;
		TArray<FUAFAnimOp*> AnimOps;

		{
			FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.033f);
			Node = Desc.CreateInstance(Context);
		}

		REQUIRE(Node.IsValid());

		{
			FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.033f);
			AnimOps = UpdateGraph(Context, *Node);
		}

		// Graph destruction
		{
			FUAFAnimGraphUpdateContext Context(HostObject, VariablesOwner, GCReferences, 0.0f);
			Node = nullptr;
		}

		return AnimOps;
	}
}

// A chooser player without a chooser selects nothing. Its blend stack must still output a pose, otherwise the
// node has no child and no AnimOp, and the update validation raises an ensure.
TEST_CASE("FUAFChooserPlayerNode.WithoutChooserOutputsNullPose", "[UAF][UAFChooser][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::Chooser;
	using namespace UE::UAF::Chooser::PlayerNodeTests;

	// Without an asset, the desc builds the player node instead of a selected node. OnUpdate also keeps it
	// from selecting at creation if a later change gives the desc a default asset.
	FUAFChooserPlayerNodeDesc Desc;
	Desc.EvaluationFrequency = EChooserEvaluationFrequency::OnUpdate;

	const TArray<FUAFAnimOp*> AnimOps = CreateAndUpdate(Desc);

	REQUIRE(AnimOps.Num() == 1);
	CHECK(AnimOps[0] == FUAFNullAnimOp::Get());
}

// A proxy player without a proxy asset selects nothing. Its blend stack must still output a pose.
TEST_CASE("FUAFProxyPlayerNode.WithoutProxyAssetOutputsNullPose", "[UAF][UAFChooser][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::Chooser;
	using namespace UE::UAF::Chooser::PlayerNodeTests;

	// Without an asset, the desc builds the player node instead of a selected node. OnUpdate also keeps it
	// from selecting at creation if a later change gives the desc a default asset.
	FUAFProxyPlayerNodeDesc Desc;
	Desc.EvaluationFrequency = EChooserEvaluationFrequency::OnUpdate;

	const TArray<FUAFAnimOp*> AnimOps = CreateAndUpdate(Desc);

	REQUIRE(AnimOps.Num() == 1);
	CHECK(AnimOps[0] == FUAFNullAnimOp::Get());
}
