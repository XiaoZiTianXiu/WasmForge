// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimNodes/UAFCacheLayerInputNode.h"
#include "Logging/StructuredLog.h"
#include "AnimNodes/UAFLayerStackScope.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"

namespace UE::UAF::Layering
{
	FUAFAnimNodePtr FUAFCacheLayerInputNodeDesc::CreateInstance(FUAFAnimGraphUpdateContext& Context) const
	{
		return MakeAnimNode<FUAFCacheLayerInputNode>(Context, *this);
	}

	FUAFCacheLayerInputNode::FUAFCacheLayerInputNode(FUAFAnimGraphUpdateContext& Context, const FUAFCacheLayerInputNodeDesc& InDesc)
		: FUAFModifierAnimNode(Context)
		, Desc(InDesc)
	{
		InitializeAs<FUAFCacheLayerInputNode>(Context);
		InitializeModifier(Context, InDesc);

		CacheOps[0] = &CachePoseAnimOp;
		CacheOps[1] = &PushCachedPoseAnimOp;
		CacheAnimOpsView = FUAFAnimOpArrayView::Make(CacheOps);
		SetPreAnimOp(&CacheAnimOpsView);
	}

	void FUAFCacheLayerInputNode::PreUpdate(FUAFAnimGraphUpdateContext& Context)
	{
		FUAFModifierAnimNode::PreUpdate(Context);

		// The layer stack scope only exists while the stack updates, so the key cannot be resolved at construction.
		// We never move to another layer stack, so it is resolved once.
		if (!bHasResolvedKey)
		{
			bHasResolvedKey = true;

			const FUAFLayerStackScope* LayerStackScope = Context.FindScoped<FUAFLayerStackScope>();
			
			UE_CLOGFMT(LayerStackScope == nullptr, LogAnimation, Warning, "Trying to cache the input of layer {LayerIndex} outside a layer stack, the reference pose is used instead. Host Object: [{HostName}]",
				Desc.LayerIndex,  GetPathNameSafe(Context.GetHostObject()));
			
			const FUAFCachedPoseKey CachedPoseKey = LayerStackScope != nullptr
				? LayerStackScope->MakeLayerInputCachedPoseKey(Desc.LayerIndex)
				: FUAFCachedPoseKey();

			// With an invalid key the pose is popped and the reference pose pushed, the stack stays balanced either way
			CachePoseAnimOp.SetCachedPoseKey(CachedPoseKey);
			PushCachedPoseAnimOp.SetCachedPoseKey(CachedPoseKey);
		}
	}

#if DO_CHECK
	uint32 FUAFCacheLayerInputNode::ValidateAnimOps(uint32 NumAnimOpInputs)
	{
		// The base implementation rejects any PreAnimOp that uses the evaluation stack, ours has to leave its depth unchanged instead
		int32 NetStackChange = 0;
		for (const FUAFAnimOp* AnimOp : FlattenAnimOps(GetPreAnimOp()))
		{
			NetStackChange += AnimOp->GetNumOutputs() - AnimOp->GetNumInputs();
		}
		ensureMsgf(NetStackChange == 0, TEXT("Cache Layer Input must leave the evaluation stack depth unchanged. Found a net change of %d."), NetStackChange);

		// Our PreAnimOp pops the layer input, so it has to be on the stack below the output of our child
		ensureMsgf(NumAnimOpInputs >= 1 + static_cast<uint32>(CachePoseAnimOp.GetNumInputs()), TEXT("Cache Layer Input found no layer input to cache. Is the layer stack missing an input pose?"));

		// Passes the output of its child through
		ensureMsgf(GetPostAnimOp() == nullptr, TEXT("Cache Layer Input must not declare a PostAnimOp."));
		ensureMsgf(GetChild().IsValid(), TEXT("Cache Layer Input must wrap a child."));

		return NumAnimOpInputs;
	}
#endif

#if UAF_TRACE_ENABLED
	FString FUAFCacheLayerInputNode::GetDebugName() const
	{
		return TEXT("Cache Layer Input");
	}

	UStruct* FUAFCacheLayerInputNode::GetDebugStruct() const
	{
		return FUAFCacheLayerInputNodeDesc::StaticStruct();
	}
#endif
}
