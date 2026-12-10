// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimNodes/UAFAnimNodeDescAssetNode.h"

#include "UAF/AnimNodes/UAFAnimNodeDescAsset.h"
#include "UObject/UObjectGlobals.h"

namespace UE::UAF
{
	FUAFAnimNodeDescAssetNode::FUAFAnimNodeDescAssetNode(FUAFAnimGraphUpdateContext& Context, const UUAFAnimNodeDescAsset* InAsset)
		: FUAFModifierAnimNode(Context)
		, Asset(InAsset)
		, NodeDesc(InAsset ? InAsset->GetNodeDesc() : nullptr)
	{
		InitializeAs<FUAFAnimNodeDescAssetNode>(Context);

		if (NodeDesc.IsValid() && NodeDesc->IsValid())
		{
			InitializeModifier(Context, *NodeDesc);
		}
		else
		{
			InitializeModifier(Context, FUAFAnimNodePtr());
		}
	}

	void FUAFAnimNodeDescAssetNode::AddReferencedObjects(FUAFAnimNode* This, FReferenceCollector& Collector)
	{
		FUAFAnimNodeDescAssetNode* That = static_cast<FUAFAnimNodeDescAssetNode*>(This);

		Collector.AddReferencedObject(That->Asset);

		// Reported here as well, so the objects the tree references outlive the asset if it is destroyed first
		if (That->NodeDesc.IsValid())
		{
			const_cast<TInstancedStruct<FUAFAnimNodeDesc>&>(*That->NodeDesc).AddReferencedObjects(Collector);
		}
	}

#if UAF_TRACE_ENABLED
	FString FUAFAnimNodeDescAssetNode::GetDebugName() const
	{
		return TEXT("Anim Node Desc Asset");
	}
#endif
}
