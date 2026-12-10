// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TestHarness.h"

#include "StructUtils/InstancedStruct.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"
#include "UAF/AnimNodeCore/UAFAnimNodeReferenceCollector.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimNodes/UAFBlendLayerNode.h"
#include "UAF/AnimNodes/UAFNullPoseNode.h"
#include "UAF/AnimOpCore/UAFAnimOp.h"
#include "UAFBlendLayerNodeTestTypes.h"

#include <catch2/catch_test_macros.hpp>

UE::UAF::FUAFAnimNodePtr FUAFBlendLayerTestLeafDesc::CreateInstance(UE::UAF::FUAFAnimGraphUpdateContext& Context) const
{
	return UE::UAF::MakeAnimNode<UE::UAF::FUAFNullPoseNode>(Context);
}

namespace UE::UAF::Tests::BlendLayerNode
{
	FUAFAnimNodeDescEx MakeLeafInput()
	{
		return FUAFAnimNodeDescEx::Make(TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFBlendLayerTestLeafDesc>(), {});
	}

	struct FUpdateResult
	{
		int32 NumAnimOps = 0;

		// How many poses the AnimOps leave on the evaluation stack.
		// INDEX_NONE when an AnimOp would consume more poses than the stack holds.
		int32 NumPoses = 0;
	};

	// Builds a blend layer from Desc and updates it once.
	FUpdateResult UpdateOnce(const FUAFBlendLayerNodeDesc& Desc)
	{
		FUAFAnimNodeReferenceCollector GCReferences;
		FUAFAnimNodePtr Root;
		{
			FUAFAnimGraphUpdateContext Context(nullptr, nullptr, GCReferences, 0.0f);
			Root = Desc.CreateInstance(Context);
		}

		FUpdateResult Result;
		{
			FUAFAnimGraphUpdateContext Context(nullptr, nullptr, GCReferences, 0.033f);
			const TArray<FUAFAnimOp*> AnimOps = UpdateGraph(Context, *Root);
			Result.NumAnimOps = AnimOps.Num();

			for (const FUAFAnimOp* AnimOp : AnimOps)
			{
				if (AnimOp->GetNumInputs() > Result.NumPoses)
				{
					Result.NumPoses = INDEX_NONE;
					break;
				}

				Result.NumPoses += AnimOp->GetNumOutputs() - AnimOp->GetNumInputs();
			}
		}

		{
			FUAFAnimGraphUpdateContext Context(nullptr, nullptr, GCReferences, 0.0f);
			Root = nullptr;
		}

		return Result;
	}
}

TEST_CASE("FUAFBlendLayerNode.MissingInputs", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::Tests::BlendLayerNode;

	// Each input gives one AnimOp and the blend adds a third.
	FUAFBlendLayerNodeDesc Desc;

	SECTION("No inputs gives the reference pose")
	{
		const FUpdateResult Result = UpdateOnce(Desc);
		CHECK(Result.NumPoses == 1);
		CHECK(Result.NumAnimOps == 1);
	}

	SECTION("Base input only passes the base through")
	{
		Desc.BaseNode = MakeLeafInput();

		const FUpdateResult Result = UpdateOnce(Desc);
		CHECK(Result.NumPoses == 1);
		CHECK(Result.NumAnimOps == 1);
	}

	SECTION("Layer input only blends over the reference pose")
	{
		Desc.LayerNode = MakeLeafInput();

		const FUpdateResult Result = UpdateOnce(Desc);
		CHECK(Result.NumPoses == 1);
		CHECK(Result.NumAnimOps == 3);
	}

	SECTION("Both inputs blend")
	{
		Desc.BaseNode = MakeLeafInput();
		Desc.LayerNode = MakeLeafInput();

		const FUpdateResult Result = UpdateOnce(Desc);
		CHECK(Result.NumPoses == 1);
		CHECK(Result.NumAnimOps == 3);
	}
}
