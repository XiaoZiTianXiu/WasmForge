// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "UAFRigLogicNode.h"

#include "Misc/AutomationTest.h"

#include "UAFAssetInstance.h"
#include "UAF/AnimNodeCore/UAFAnimNodeReferenceCollector.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimOpCore/UAFAnimOpListBase.h"
#include "UAF/AnimOps/UAFBlendTwoAnimOp.h"
#include "UAF/AnimOps/UAFDuplicatePoseAnimOp.h"

// These tests cover the overlay wiring of the RigLogic node, which needs no DNA: they assert which
// AnimOps the graph queues at a given overlay weight. RigLogic evaluation itself is covered by
// RigLogicAnimOp_Test.cpp.
//
// These run under editor automation only. The guard above needs WITH_EDITOR and
// WITH_DEV_AUTOMATION_TESTS, and the UAFAllTests low level test target sets both to 0, so a green run
// of that target says nothing about this file. Build an editor target and run:
//   Automation RunTests RigLogic.RigLogicUAF.Overlay
namespace UE::UAF::RigLogicNodeTests
{
	// Produces one output, which is the input pose the overlay blends against
	struct FTestPoseAnimOp : public FUAFAnimOp
	{
		FTestPoseAnimOp()
			: FUAFAnimOp(0, 1)
		{
			InitializeAs<FTestPoseAnimOp>();
		}
	};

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

		FTestPoseAnimOp PostOp;
	};

	// Owns a RigLogic node wrapping a leaf. Anim nodes must be created and destroyed inside a live
	// update context, so every step opens its own scope.
	struct FNodeFixture
	{
		FUAFAssetInstance Instance;
		FUAFAnimNodeReferenceCollector GCReferences;
		FUAFRigLogicNodeDesc Desc;
		FUAFAnimNodePtr Root;

		FNodeFixture()
		{
			// Keep the fade deterministic rather than rely on the engine wide default
			Desc.BlendSettings.BlendOption = EAlphaBlendOption::Linear;
		}

		~FNodeFixture()
		{
			if (Root.IsValid())
			{
				FUAFAnimGraphUpdateContext Context(nullptr, &Instance, GCReferences, 0.0f);
				Root = nullptr;
			}
		}

		void Build()
		{
			FUAFAnimGraphUpdateContext Context(nullptr, &Instance, GCReferences, 0.0f);

			// The desc carries no Input, so the leaf travels through the constructor. A modifier only
			// accepts a child that way, because SetChild is reserved for the notify injection site
			FUAFAnimNodePtr Leaf = MakeAnimNode<FTestLeafNode>(Context);
			Root = MakeAnimNode<FUAFRigLogicNode>(Context, Desc, Leaf);
		}

		TArray<FUAFAnimOp*> Update()
		{
			FUAFAnimGraphUpdateContext Context(nullptr, &Instance, GCReferences, 0.033f);
			return UpdateGraph(Context, *Root);
		}
	};

	// Returns the AnimOps held by a list AnimOp, or an empty array when the AnimOp is not a list
	static TArray<const FUAFAnimOp*> GetChainAnimOps(const FUAFAnimOp* AnimOp)
	{
		TArray<const FUAFAnimOp*> Result;

		if (AnimOp != nullptr && AnimOp->GetStruct() == FUAFAnimOpListBase::StaticStruct())
		{
			static_cast<const FUAFAnimOpListBase*>(AnimOp)->GetAnimOps(Result);
		}

		return Result;
	}
}

namespace
{
	constexpr EAutomationTestFlags GNodeTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigLogicNode_Overlay_FullWeightRunsTheAnimOpAlone, "RigLogic.RigLogicUAF.Overlay.FullWeightRunsTheAnimOpAlone", GNodeTestFlags)
bool FRigLogicNode_Overlay_FullWeightRunsTheAnimOpAlone::RunTest(const FString&)
{
	using namespace UE::UAF;
	using namespace UE::UAF::RigLogicNodeTests;

	// The overlay defaults are enabled at alpha one, so a node nobody configured behaves as it did
	// before RigLogic gained the overlay: the AnimOp on its own, with no pose copy and no blend
	FNodeFixture Fixture;
	Fixture.Build();

	const TArray<FUAFAnimOp*> AnimOps = Fixture.Update();

	TestEqual(TEXT("Queued AnimOp count"), AnimOps.Num(), 2);
	if (AnimOps.Num() == 2)
	{
		TestTrue(TEXT("RigLogic runs directly at full weight"), AnimOps[1]->GetStruct() == FUAFRigLogicAnimOp::StaticStruct());
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigLogicNode_Overlay_PartialWeightBlendsAgainstTheInput, "RigLogic.RigLogicUAF.Overlay.PartialWeightBlendsAgainstTheInput", GNodeTestFlags)
bool FRigLogicNode_Overlay_PartialWeightBlendsAgainstTheInput::RunTest(const FString&)
{
	using namespace UE::UAF;
	using namespace UE::UAF::RigLogicNodeTests;

	FNodeFixture Fixture;
	Fixture.Desc.Alpha.SetConstantValue(0.5f);
	Fixture.Build();

	const TArray<FUAFAnimOp*> AnimOps = Fixture.Update();

	TestEqual(TEXT("Queued AnimOp count"), AnimOps.Num(), 2);
	if (AnimOps.Num() != 2)
	{
		return true;
	}

	// The overlay brackets RigLogic with a copy of the input pose and a blend back towards it
	const TArray<const FUAFAnimOp*> Chain = GetChainAnimOps(AnimOps[1]);
	TestEqual(TEXT("Overlay chain length"), Chain.Num(), 3);
	if (Chain.Num() == 3)
	{
		TestTrue(TEXT("Chain step 0 duplicates the input pose"), Chain[0]->GetStruct() == FUAFDuplicatePoseAnimOp::StaticStruct());
		TestTrue(TEXT("Chain step 1 is RigLogic"), Chain[1]->GetStruct() == FUAFRigLogicAnimOp::StaticStruct());
		TestTrue(TEXT("Chain step 2 blends the two poses"), Chain[2]->GetStruct() == FUAFBlendTwoAnimOp::StaticStruct());
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigLogicNode_Overlay_ZeroWeightSkipsTheAnimOp, "RigLogic.RigLogicUAF.Overlay.ZeroWeightSkipsTheAnimOp", GNodeTestFlags)
bool FRigLogicNode_Overlay_ZeroWeightSkipsTheAnimOp::RunTest(const FString&)
{
	using namespace UE::UAF;
	using namespace UE::UAF::RigLogicNodeTests;

	FNodeFixture Fixture;
	Fixture.Desc.AlphaInputType = EAnimAlphaInputType::Bool;
	Fixture.Desc.bEnabled.SetConstantValue(false);
	Fixture.Build();

	const TArray<FUAFAnimOp*> AnimOps = Fixture.Update();

	// Only the leaf produces an AnimOp. RigLogic costs nothing while it is switched off
	TestEqual(TEXT("Queued AnimOp count"), AnimOps.Num(), 1);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
