// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimNodes/UAFReadCachedLayerInputNode.h"

#include "AnimNodes/UAFLayerStackScope.h"
#include "Logging/StructuredLog.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"

namespace UE::UAF::Layering
{
	FUAFAnimNodePtr FUAFReadCachedLayerInputNodeDesc::CreateInstance(FUAFAnimGraphUpdateContext& Context) const
	{
		return MakeAnimNode<FUAFReadCachedLayerInputNode>(Context, *this);
	}

	FUAFReadCachedLayerInputNode::FUAFReadCachedLayerInputNode(FUAFAnimGraphUpdateContext& Context, const FUAFReadCachedLayerInputNodeDesc& InDesc)
		: FUAFAnimNode(Context)
		, Desc(InDesc)
	{
		InitializeAs<FUAFReadCachedLayerInputNode>(Context);

		SetPostAnimOp(&PushCachedPoseAnimOp);
	}

	void FUAFReadCachedLayerInputNode::PreUpdate(FUAFAnimGraphUpdateContext& Context)
	{
		FUAFAnimNode::PreUpdate(Context);

		// The layer stack scope only exists while the stack updates, so the key cannot be resolved at construction.
		// We never move to another layer stack, so it is resolved once.
		if (!bHasResolvedKey)
		{
			bHasResolvedKey = true;

			const FUAFLayerStackScope* LayerStackScope = Context.FindScoped<FUAFLayerStackScope>();
			
			UE_CLOGFMT(LayerStackScope == nullptr, LogAnimation, Warning, "The input of layer {LayerIndex} is read outside a layer stack, the reference pose is used instead. Host Object: [{HostName}]",
				Desc.LayerIndex, GetPathNameSafe(Context.GetHostObject()));

			PushCachedPoseAnimOp.SetCachedPoseKey(LayerStackScope != nullptr
				? LayerStackScope->MakeLayerInputCachedPoseKey(Desc.LayerIndex)
				: FUAFCachedPoseKey());
		}
	}

#if UAF_TRACE_ENABLED
	FString FUAFReadCachedLayerInputNode::GetDebugName() const
	{
		return TEXT("Read Cached Layer Input");
	}

	UStruct* FUAFReadCachedLayerInputNode::GetDebugStruct() const
	{
		return FUAFReadCachedLayerInputNodeDesc::StaticStruct();
	}
#endif
}
