// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimNodes/UAFApplyAdditiveNode.h"

#include "Logging/StructuredLog.h"
#include "UAF/AnimOps/UAFNullAnimOp.h"


namespace UE::UAF
{
	FUAFAnimNodePtr FUAFApplyAdditiveNodeDesc::CreateInstance(FUAFAnimGraphUpdateContext& Context) const
	{
		return MakeAnimNode<FUAFApplyAdditiveNode>(Context, *this);
	}

	FUAFApplyAdditiveNode::FUAFApplyAdditiveNode(FUAFAnimGraphUpdateContext& Context, const FUAFApplyAdditiveNodeDesc& InData)
		: FUAFAnimNode(Context)
		, Data(InData)
	{
		InitializeAs<FUAFApplyAdditiveNode>(Context);
		
		AddChild(nullptr);
		AddChild(nullptr);
		
		// Create base and additive child nodes 
		if (Data.BaseNode.IsValid())
		{
			if (const FUAFAnimNodePtr BaseChild = Data.BaseNode.Get()->CreateInstance(Context))
			{
				SetChildAt(BaseChildIndex, BaseChild);

				if (Data.AdditiveNode.IsValid())
				{
					if (const FUAFAnimNodePtr AdditiveChild = Data.AdditiveNode.Get()->CreateInstance(Context))
					{
						SetChildAt(AdditiveChildIndex, AdditiveChild);
					
						// If both child nodes have been created successfully we create the additive anim op
						const float ActiveAdditiveWeight = Data.AdditiveWeight.GetValue(Context.GetVariablesOwner());
			
						AdditiveAnimOp.SetAdditiveWeight(ActiveAdditiveWeight);
						AdditiveAnimOp.SetBlendMask(Data.BlendMask);
						SetPostAnimOp(&AdditiveAnimOp);
					}
				}
			}
		}
			
		if (GetChildAt(BaseChildIndex) == nullptr)
		{
			// Without base we provide a null op instead
			SetPostAnimOp(FUAFNullAnimOp::Get());
			UE_LOGFMT(LogAnimation, Error, "FUAFApplyAdditiveNode - No valid base input provided. Host Object: [{0}]", GetNameSafe(Context.GetHostObject()));
		}
	
	}
	
	void FUAFApplyAdditiveNode::PreUpdate(FUAFAnimGraphUpdateContext& Context)
	{
		FUAFAnimNode::PreUpdate(Context);

		if (const FUAFAnimNodePtr Base = GetChildAt(BaseChildIndex))
		{
			if (const FUAFAnimNodePtr Additive = GetChildAt(AdditiveChildIndex))
			{
				const float ActiveAdditiveWeight = Data.AdditiveWeight.GetValue(Context.GetVariablesOwner());
				
				// Update relevant values for our AnimOp
				AdditiveAnimOp.SetAdditiveWeight(ActiveAdditiveWeight);
				AdditiveAnimOp.SetBlendMask(Data.BlendMask);
			}
		}
	}

	float FUAFApplyAdditiveNode::GetChildBlendWeight(int32 ChildIndex) const
	{
		return (ChildIndex == AdditiveChildIndex) ? AdditiveAnimOp.GetAdditiveWeight() : 1.0f;
	}

	void* FUAFApplyAdditiveNode::GetInterface(FUAFAnimNodeInterfaceId Id, FUAFAnimNodeVisitorStack& VisitorStack)
	{
		// For now forward any interface calls to the base first and if invalid then to the additive 
		// Appended in reverse order since the next entry visited should be on top of the stack
		VisitorStack.Add(GetChildAt(AdditiveChildIndex));
		VisitorStack.Add(GetChildAt(BaseChildIndex));

		return nullptr;
	}

	void FUAFApplyAdditiveNode::AddReferencedObjects(FUAFAnimNode* This, FReferenceCollector& Collector)
	{
		FUAFApplyAdditiveNode* ThisAdditiveNode = static_cast<FUAFApplyAdditiveNode*>(This);
		if (ThisAdditiveNode)
		{
			FUAFApplyAdditiveNodeDesc& ThisData = const_cast<FUAFApplyAdditiveNodeDesc&>(ThisAdditiveNode->Data);
			Collector.AddReferencedObject(ThisData.BlendMask);
			Collector.AddPropertyReferencesWithStructARO(FUAFApplyAdditiveAnimOp::StaticStruct(), &ThisAdditiveNode->AdditiveAnimOp);
		}
	}
	
#if UAF_TRACE_ENABLED
	FString FUAFApplyAdditiveNode::GetDebugName() const
	{
		static FString ApplyAdditiveNodeName("Apply Additive");
		return ApplyAdditiveNodeName;
	}

	UStruct* FUAFApplyAdditiveNode::GetDebugStruct() const
	{
		return FUAFApplyAdditiveNodeDesc::StaticStruct();
	}
#endif
	
}
