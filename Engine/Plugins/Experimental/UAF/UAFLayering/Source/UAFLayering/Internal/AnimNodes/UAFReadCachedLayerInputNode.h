// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "UAF/AnimNodeCore/UAFAnimNode.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"
#include "UAF/AnimOps/UAFPushCachedPoseAnimOp.h"

#include "UAFReadCachedLayerInputNode.generated.h"

#define UE_API UAFLAYERING_API

namespace UE::UAF::Layering
{
	// Reads the previously cached layer input.
	USTRUCT(meta = (Hidden))
	struct FUAFReadCachedLayerInputNodeDesc : public FUAFAnimNodeDesc
	{
		GENERATED_BODY()

		// Index of the layer whose input is read, 0 being the base layer.
		UPROPERTY()
		int32 LayerIndex = INDEX_NONE;

		UE_API virtual FUAFAnimNodePtr CreateInstance(FUAFAnimGraphUpdateContext& Context) const override;
	};

	/**
	 * FUAFReadCachedLayerInputNode
	 *
	 * A leaf that pushes the layer input cached by FUAFCacheLayerInputNode.
	 */
	class FUAFReadCachedLayerInputNode : public FUAFAnimNode
	{
	public:
		UE_API FUAFReadCachedLayerInputNode(FUAFAnimGraphUpdateContext& Context, const FUAFReadCachedLayerInputNodeDesc& InDesc);

#if UAF_TRACE_ENABLED
		UE_API virtual FString GetDebugName() const override;
		UE_API virtual UStruct* GetDebugStruct() const override;
#endif

	protected:
		UE_API virtual void PreUpdate(FUAFAnimGraphUpdateContext& Context) override;

	private:
		const FUAFReadCachedLayerInputNodeDesc& Desc;

		FUAFPushCachedPoseAnimOp PushCachedPoseAnimOp;

		bool bHasResolvedKey = false;
	};
}

#undef UE_API
