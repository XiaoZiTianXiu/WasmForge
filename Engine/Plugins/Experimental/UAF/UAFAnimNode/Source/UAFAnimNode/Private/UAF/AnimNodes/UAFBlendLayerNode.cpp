// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimNodes/UAFBlendLayerNode.h"

#include "UAF/AnimNodes/UAFNullPoseNode.h"

namespace UE::UAF
{
	FUAFAnimNodePtr FUAFBlendLayerNodeDesc::CreateInstance(FUAFAnimGraphUpdateContext& Context) const
	{
		return MakeAnimNode<FUAFBlendLayerNode>(Context, *this);
	}

	FUAFBlendLayerNode::FUAFBlendLayerNode(FUAFAnimGraphUpdateContext& Context, const FUAFBlendLayerNodeDesc& InData)
		: FUAFAnimNode(Context)
		, Data(InData)
	{
		InitializeAs<FUAFBlendLayerNode>(Context);

		// A missing base gives the reference pose for the layer to blend over.
		AddChild(Data.BaseNode.IsValid()
			? Data.BaseNode.Get()->CreateInstance(Context)
			: MakeAnimNode<FUAFNullPoseNode>(Context));

		// Without a layer there is nothing to blend, so the base passes through.
		if (Data.LayerNode.IsValid())
		{
			AddChild(Data.LayerNode.Get()->CreateInstance(Context));
			SetPostAnimOp(&AnimOp);
		}

		// Currently Blend option is not bindable. (There's no reason it has to be this way.)
		AnimOp.SetBlendOption(Data.BlendOption);
	}
	
	void FUAFBlendLayerNode::PreUpdate(FUAFAnimGraphUpdateContext& Context)
	{
		const float LayerNodeWeight = Data.LayerNodeWeight.GetValue(Context.GetVariablesOwner());
	
		UUAFBlendMask* BlendMask = Data.BlendMask.GetValue<UUAFBlendMask>(Context.GetVariablesOwner());
		AnimOp.SetBlendMask(BlendMask);

		AnimOp.SetLinearWeightB(LayerNodeWeight);
		AnimOp.SetRotationSpace(Data.BlendRotationSpace.GetValue<EUAFBlendRotationSpace>(Context.GetVariablesOwner()));
	}

	float FUAFBlendLayerNode::GetChildBlendWeight(int32 ChildIndex) const
	{
		// Use layer weight as the per bone mask weight doesn't reduce to a single value. 
		// @TODO: Consider using Modifier Stack Weight design if more precision needed, current impl matches ABP lack of precision here.
		return (ChildIndex == LayerChildIndex) ? AnimOp.GetLinearWeightB() : 1.0f;
	}
	
	void* FUAFBlendLayerNode::GetInterface(FUAFAnimNodeInterfaceId Id, FUAFAnimNodeVisitorStack& VisitorStack)
	{
		VisitorStack.Add(GetChildAt(BaseChildIndex));

		return nullptr;
	}

#if UAF_TRACE_ENABLED
	
	FString FUAFBlendLayerNode::GetDebugName() const
	{
		static FString BlendLayerName("Blend Layer");
    	return BlendLayerName;
	}
	
    UStruct* FUAFBlendLayerNode::GetDebugStruct() const
    {
    	return FUAFBlendLayerNodeDesc::StaticStruct();
    }
    
#endif // UAF_TRACE_ENABLED
}