// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "UAF/AnimNodeCore/UAFModifierAnimNode.h"
#include "UAF/AnimNodeCore/UAFModifierAnimNodeDesc.h"
#include "UAF/AnimOps/UAFCopyPoseToVariableAnimOp.h"
#include "Variables/AnimNextVariableReference.h"

#include "UAFWritePoseToVariableNode.generated.h"

#define UE_API UAFANIMNODE_API

namespace UE::UAF
{
	// Anim node that copies the top pose on the eval stack into a FUAFValueBundle graph variable, leaving the pose on the stack.
	// The copy is owned by the target variable, so it outlives the eval pass.
	USTRUCT(DisplayName = "Write Pose To Variable")
	struct FUAFWritePoseToVariableNodeDesc : public FUAFModifierAnimNodeDesc
	{
		GENERATED_BODY()

		// The graph variable the pose is written into
		UPROPERTY(EditAnywhere, Category = Properties, meta = (AllowedType = FUAFValueBundle, ExcludeScope = "Input", ShowOnNode))
		FAnimNextVariableReference OutputPose;

		UE_API virtual FUAFAnimNodePtr CreateInstance(FUAFAnimGraphUpdateContext& Context) const override;
	};

	class FUAFWritePoseToVariableNode : public FUAFModifierAnimNode
	{
	public:
		UE_API FUAFWritePoseToVariableNode(FUAFAnimGraphUpdateContext& Context, const FUAFWritePoseToVariableNodeDesc& InDesc);

		UE_API virtual void PreUpdate(FUAFAnimGraphUpdateContext& Context) override;

#if UAF_TRACE_ENABLED
		UE_API virtual FString GetDebugName() const override;
		UE_API virtual UStruct* GetDebugStruct() const override;
#endif

	private:
		const FUAFWritePoseToVariableNodeDesc& NodeDesc;
		FUAFCopyPoseToVariableAnimOp WritePoseToVariableOp;
	};
}

#undef UE_API
