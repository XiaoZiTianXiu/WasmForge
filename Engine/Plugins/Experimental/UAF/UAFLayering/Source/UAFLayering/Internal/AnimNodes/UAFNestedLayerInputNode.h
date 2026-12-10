// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UAF/AnimNodeCore/UAFAnimNode.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"
#include "UAF/AnimOps/UAFDuplicatePoseAnimOp.h"

#include "UAFNestedLayerInputNode.generated.h"

#define UE_API UAFLAYERING_API

namespace UE::UAF::Layering
{
	USTRUCT(meta = (Hidden))
	struct FUAFNestedLayerInputNodeDesc : public FUAFAnimNodeDesc
	{
		GENERATED_BODY()

		UE_API virtual FUAFAnimNodePtr CreateInstance(FUAFAnimGraphUpdateContext& Context) const override;
	};

	/**
	 * FUAFNestedLayerInputNode
	 *
	 * A leaf anim node that outputs the pose already on the evaluation stack to be reused as the base input of a layer stack.
	 * It duplicates that incoming pose so it can be still used by the outer tree after this layer stack has processed it.
	 */
	class FUAFNestedLayerInputNode : public FUAFAnimNode
	{
	public:
		UE_API explicit FUAFNestedLayerInputNode(FUAFAnimGraphUpdateContext& Context);

#if UAF_TRACE_ENABLED
		UE_API virtual FString GetDebugName() const override;
		UE_API virtual UStruct* GetDebugStruct() const override;
#endif

	private:
		FUAFDuplicatePoseAnimOp DuplicateOp;
	};
}

#undef UE_API
