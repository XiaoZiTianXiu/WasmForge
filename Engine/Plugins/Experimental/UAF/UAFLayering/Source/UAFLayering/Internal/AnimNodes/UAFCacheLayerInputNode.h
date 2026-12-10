// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "UAF/AnimNodeCore/UAFModifierAnimNode.h"
#include "UAF/AnimNodeCore/UAFModifierAnimNodeDesc.h"
#include "UAF/AnimOpCore/UAFAnimOpArrayView.h"
#include "UAF/AnimOps/UAFPopAndCachePoseAnimOp.h"
#include "UAF/AnimOps/UAFPushCachedPoseAnimOp.h"

#include "UAFCacheLayerInputNode.generated.h"

#define UE_API UAFLAYERING_API

namespace UE::UAF::Layering
{
	// Added by layer content providers whose content reads the layer input.
	USTRUCT(meta = (Hidden))
	struct FUAFCacheLayerInputNodeDesc : public FUAFModifierAnimNodeDesc
	{
		GENERATED_BODY()

		// Index of the layer whose input is cached, 0 being the base layer. Part of the cached pose key.
		UPROPERTY()
		int32 LayerIndex = INDEX_NONE;

		UE_API virtual FUAFAnimNodePtr CreateInstance(FUAFAnimGraphUpdateContext& Context) const override;
	};

	/**
	 * FUAFCacheLayerInputNode
	 *
	 * Caches the input to a layer before its content evaluates. 
	 * This is either the pose handed to the layer stack on the base layer or the previous layer output on every other layer.
	 * A reference to the cached pose stays on the stack, for the layer's blend or for whatever evaluates the layer stack.
	 * If no key can be made for the layer (outside a layer stack or an out-of-range layer index), the input is replaced by the reference pose.
	 */
	class FUAFCacheLayerInputNode : public FUAFModifierAnimNode
	{
	public:
		UE_API FUAFCacheLayerInputNode(FUAFAnimGraphUpdateContext& Context, const FUAFCacheLayerInputNodeDesc& InDesc);

#if UAF_TRACE_ENABLED
		UE_API virtual FString GetDebugName() const override;
		UE_API virtual UStruct* GetDebugStruct() const override;
#endif

	protected:
		UE_API virtual void PreUpdate(FUAFAnimGraphUpdateContext& Context) override;

#if DO_CHECK
		UE_API virtual uint32 ValidateAnimOps(uint32 NumAnimOpInputs) override;
#endif

	private:
		const FUAFCacheLayerInputNodeDesc& Desc;

		FUAFPopAndCachePoseAnimOp CachePoseAnimOp;
		FUAFPushCachedPoseAnimOp PushCachedPoseAnimOp;
		
		FUAFAnimOp* CacheOps[2] = {};
		FUAFAnimOpArrayView CacheAnimOpsView;

		bool bHasResolvedKey = false;
	};
}

#undef UE_API
