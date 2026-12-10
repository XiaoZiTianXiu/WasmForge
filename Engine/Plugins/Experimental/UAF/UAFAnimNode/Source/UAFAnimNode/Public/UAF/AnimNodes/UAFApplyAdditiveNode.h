// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "BindableValue/UAFBindableTypes.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"
#include "UAF/AnimOps/UAFApplyAdditiveAnimOp.h"
#include "UAF/BlendMask/UAFBlendMask.h"

#include "UAFApplyAdditiveNode.generated.h"

#define UE_API UAFANIMNODE_API

namespace UE::UAF
{
	// Node to apply an additive animation onto a base animation
	// Optionally can use a blend mask for partial application of the additive
	USTRUCT(DisplayName = "Apply Additive")
	struct FUAFApplyAdditiveNodeDesc : public FUAFAnimNodeDesc
	{
		GENERATED_BODY()
		
		// Node providing the base animation
		UPROPERTY(EditAnywhere, Category = Properties)
		FUAFAnimNodeDescEx BaseNode;

		// Node providing the additive animation
		UPROPERTY(EditAnywhere, Category = Properties)
		FUAFAnimNodeDescEx AdditiveNode;
		
		// How much of the additive to apply to the base
		UPROPERTY(EditAnywhere, Category = Properties, meta = (ShowOnNode))
		FBindableFloat AdditiveWeight = 1.0f;

		// Optional blend mask to mask the additive with
		UPROPERTY(EditAnywhere, Category = Properties, meta = (ShowOnNode))
		TObjectPtr<UUAFSkeletonBlendMask> BlendMask = nullptr;
		
		UE_API virtual FUAFAnimNodePtr CreateInstance(FUAFAnimGraphUpdateContext& Context) const override;
	};
	
	
	class FUAFApplyAdditiveNode : public FUAFAnimNode
	{
	public:
		UE_API explicit FUAFApplyAdditiveNode(FUAFAnimGraphUpdateContext& Context, const FUAFApplyAdditiveNodeDesc& InData);
		
		// FUAFAnimNode impl
		UE_API virtual void PreUpdate(FUAFAnimGraphUpdateContext& Context) override;
		UE_API virtual void* GetInterface(FUAFAnimNodeInterfaceId Id, FUAFAnimNodeVisitorStack& VisitorStack) override;
		UE_API static void AddReferencedObjects(FUAFAnimNode* This, FReferenceCollector& Collector);
		UE_API virtual float GetChildBlendWeight(int32 ChildIndex) const override;

#if UAF_TRACE_ENABLED
		UE_API virtual FString GetDebugName() const override;
		UE_API virtual UStruct* GetDebugStruct() const override;
#endif
	
	private:
		static constexpr int32 BaseChildIndex = 0;
		static constexpr int32 AdditiveChildIndex = 1;
		
		// Ptr to the nodes data - used to retrieve properties and evaluate bound values 
		const FUAFApplyAdditiveNodeDesc& Data;
		// AnimOp for this node - performs the actual animation operations
		FUAFApplyAdditiveAnimOp AdditiveAnimOp;
	};
}

#undef UE_API 
