// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UAF/AnimNodeCore/UAFAnimNode.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"
#include "UAF/AnimOps/UAFPushPoseFromVariableAnimOp.h"
#include "UAF/ValueRuntime/ValueBundle.h"
#include "Variables/AnimNextVariableReference.h"

#include "UAFReadPoseFromVariableNode.generated.h"

#define UE_API UAFANIMNODE_API

namespace UE::UAF
{
	// Anim node that reads a pose from a non-input graph variable and pushes it onto the eval stack.
	// For external poses that may require retargeting use UseExternalPoseNode instead.
	USTRUCT(DisplayName = "Read Pose From Variable")
	struct FUAFReadPoseFromVariableNodeDesc : public FUAFAnimNodeDesc
	{
		GENERATED_BODY()

		// The variable to read the pose from.
		UPROPERTY(EditAnywhere, Category = Properties, meta = (AllowedType = FUAFValueBundle, ExcludeScope = "Input", ShowOnNode))
		FAnimNextVariableReference PoseVariable;

		UE_API virtual FUAFAnimNodePtr CreateInstance(FUAFAnimGraphUpdateContext& Context) const override;
	};
	
	class FUAFReadPoseFromVariableNode : public FUAFAnimNode
	{
	public:
		UE_API FUAFReadPoseFromVariableNode(FUAFAnimGraphUpdateContext& Context, const FUAFReadPoseFromVariableNodeDesc& InDesc);

#if UAF_TRACE_ENABLED
		UE_API virtual FString GetDebugName() const override;
		UE_API virtual UStruct* GetDebugStruct() const override;
#endif

	protected:
		UE_API virtual void PreUpdate(FUAFAnimGraphUpdateContext& Context) override;

	private:
		FUAFPushPoseFromVariableAnimOp ReadPoseAnimOp;
		const FUAFReadPoseFromVariableNodeDesc& NodeDesc;
		
		// Holds a share of the variable's bundle implementation, which the anim op points into.
		// A writer overriding the variable later in the frame would otherwise drop the last reference and destroy what the op is about to read.
		FUAFValueBundle CachedVariableValue;
	};
}

#undef UE_API
