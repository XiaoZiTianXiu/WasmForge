// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "StructUtils/InstancedStruct.h"
#include "UAF/AnimNodeCore/UAFAnimNode.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"
#include "UAF/AnimNodeCore/UAFAnimNodeReferenceCollector.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimNodes/UAFApplyAdditiveNode.h"
#include "UAF/AnimNodes/UAFSequencePlayerNode.h"

namespace UE::UAF::AnimNode::Tests::ApplyAdditive
{
	// FUAFApplyAdditiveNode keeps its child indices private; its constructor adds the base child first, then the additive
	static constexpr int32 BaseChildIndex = 0;
	static constexpr int32 AdditiveChildIndex = 1;

	// Sequence players with no sequence are valid empty-pose children, enough for the node to wire both inputs
	static FUAFApplyAdditiveNodeDesc MakeApplyAdditiveDesc(float InAdditiveWeight)
	{
		FUAFApplyAdditiveNodeDesc Desc;
		Desc.BaseNode.Build(TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFSequencePlayerNodeDesc>(), {});
		Desc.AdditiveNode.Build(TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFSequencePlayerNodeDesc>(), {});
		Desc.AdditiveWeight = InAdditiveWeight;
		return Desc;
	}

	// QMetry Test Case:  UE-TC-23903
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChildBlendWeight, "Animation.UAF.AnimNode.ApplyAdditive.ChildBlendWeight", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
	bool FChildBlendWeight::RunTest(const FString& Parameters)
	{
		for (const float AdditiveWeight : { 0.5f, 0.0f, 1.0f })
		{
			const FUAFApplyAdditiveNodeDesc Desc = MakeApplyAdditiveDesc(AdditiveWeight);
			FUAFAnimNodeReferenceCollector References;
			FUAFAnimNodePtr Node;
			bool bHasBothChildren = false;
			{
				FUAFAnimGraphUpdateContext Context(nullptr, nullptr, References, 0.1f);
				Node = Desc.CreateInstance(Context);
				bHasBothChildren = Node.IsValid() && Node->GetChildAt(BaseChildIndex).IsValid() && Node->GetChildAt(AdditiveChildIndex).IsValid();
				if (bHasBothChildren)
				{
					// The additive weight reaches the anim op in PreUpdate, so it is only reportable after an update
					UpdateGraph(Context, *Node);

					TestEqual(FString::Printf(TEXT("Base child weight is 1 at additive weight %.1f"), AdditiveWeight),
						Node->GetChildBlendWeight(BaseChildIndex), 1.0f);
					TestEqual(FString::Printf(TEXT("Additive child weight equals the configured %.1f"), AdditiveWeight),
						Node->GetChildBlendWeight(AdditiveChildIndex), AdditiveWeight);
				}
			}

			// A node that has updated may only be released from a later update context, as RigUnit_RunAnimNode_v2 does
			{
				FUAFAnimGraphUpdateContext ReleaseContext(nullptr, nullptr, References, 0.0f);
				Node = nullptr;
			}

			if (!TestTrue(TEXT("Apply Additive constructs a node with base and additive children"), bHasBothChildren))
			{
				return false;
			}
		}
		return true;
	}
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
