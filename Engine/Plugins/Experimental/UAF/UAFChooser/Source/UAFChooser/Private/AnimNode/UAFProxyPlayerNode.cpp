// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimNode/UAFProxyPlayerNode.h"

#include "ProxyTable.h"
#include "AnimNode/AnimNodeResult.h"

#include "RigUnit_EvaluateChooser.h"
#include "Module/AnimNextModuleInstance.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimNodeCore/UAFAssetTraceInfo.h"
#include "UAF/AnimNodes/UAFSequencePlayerNode.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFProxyPlayerNode)

namespace UE::UAF::Chooser
{
	
FUAFProxyPlayerNode::FUAFProxyPlayerNode(FUAFAnimGraphUpdateContext& Context, const FUAFProxyPlayerNodeDesc& InDesc)
	: FUAFChooserPlayerNodeBase(Context, InDesc)
	, Desc(InDesc)
{
	InitializeAs<FUAFProxyPlayerNode>(Context);
}

void FUAFProxyPlayerNode::PreUpdate(FUAFAnimGraphUpdateContext& Context)
{
	// Trace the asset on the node, and an AssetInfo line to show up in the AssetInfo tracks
	UAF_TRACE_ANIM_VALUE(Context.GetDebugContext(), GetDebugInstanceId(), "Asset", FConstStructView::Make(FUAFAssetTraceInfo(Desc.ProxyAsset)));
	UAF_TRACE_ASSETINFO(Context, GetDebugInstanceId(), Desc.ProxyAsset, Context.GetTotalWeight(), "Asset");

	if (Desc.ProxyAsset)
	{
		FUAFChooserPlayerNodeBase::PreUpdate(Context);
	}
	else
	{
		// Nothing to choose from, but the blend stack must still produce a pose
		FUAFBlendStackNode::PreUpdate(Context);
	}
}

bool FUAFProxyPlayerNode::ChooseNewObject(FUAFAnimGraphUpdateContext& AnimContext, FChooserEvaluationContext& ChooserContext, UObject*& OutResult)
{
	if (UProxyTable* Table = Cast<UProxyTable>(Desc.ProxyTable.GetValue(AnimContext.GetVariablesOwner())))
	{
		OutResult = Table->FindProxyObject(Desc.ProxyAsset->Guid, ChooserContext);
		return true;
	}
	return false;
}
	
#if UAF_TRACE_ENABLED
FString FUAFProxyPlayerNode::GetDebugName() const
{
	if (Desc.ProxyAsset)
	{
		return Desc.ProxyAsset->GetName();
	}
	else
	{
		return "Proxy Player";
	}
}

UStruct* FUAFProxyPlayerNode::GetDebugStruct() const
{
	return FUAFProxyPlayerNodeDesc::StaticStruct();
}
#endif
	
FUAFAnimNodePtr FUAFProxyPlayerNode::EvaluateProxy(FUAFAnimGraphUpdateContext& Context, const FUAFProxyPlayerNodeDesc& Desc)
{
	if (Desc.ProxyAsset)
	{
		FChooserEvaluationContext ChooserContext;
		ChooserContext.AddStructViewParam(FStructView::Make(*Context.GetVariablesOwner()));

		FUAFChooserPlayerNodeSettings Settings;
		ChooserContext.AddStructViewParam(FStructView::Make(Settings));

		// Add outer object, only for Debugging
		ChooserContext.AddObjectParam(const_cast<UObject*>(Context.GetHostObject()));

		if (UProxyTable* Table = Cast<UProxyTable>(Desc.ProxyTable.GetValue(Context.GetVariablesOwner())))
		{
			UObject* Result = Table->FindProxyObject(Desc.ProxyAsset->Guid, ChooserContext);
			return CreateChildInstance(Context, Result, Settings, Desc.MirrorDataTable);
		}
	}

	return nullptr;
}

FUAFAnimNodePtr FUAFProxyPlayerNode::CreateInstance(FUAFAnimGraphUpdateContext& Context, const FUAFProxyPlayerNodeDesc& Desc)
{
	if (Desc.EvaluationFrequency == EChooserEvaluationFrequency::OnInitialUpdate || Desc.EvaluationFrequency == EChooserEvaluationFrequency::OnBecomeRelevant )
	{
		// evaluate immediately
		if (Desc.ProxyAsset)
		{
			if (FUAFAnimNodePtr Instance = EvaluateProxy(Context, Desc))
			{
				return Instance;
			}
		}
	}

	return MakeAnimNode<FUAFProxyPlayerNode>(Context, Desc);
}

FUAFAnimNodePtr FUAFProxyPlayerNodeDesc::CreateInstance(FUAFAnimGraphUpdateContext& Context) const
{
	return FUAFProxyPlayerNode::CreateInstance(Context, *this);

}

void* FUAFProxyPlayerNodeDesc::GetInterface(FUAFAnimNodeDescInterfaceId Id, FUAFAnimNodeDescVisitorStack& VisitorStack)
{
	if (Id == IUAFAnimNodeDescHasAsset::InterfaceId)
	{
		return static_cast<IUAFAnimNodeDescHasAsset*>(this);
	}
	return nullptr;
}

}
