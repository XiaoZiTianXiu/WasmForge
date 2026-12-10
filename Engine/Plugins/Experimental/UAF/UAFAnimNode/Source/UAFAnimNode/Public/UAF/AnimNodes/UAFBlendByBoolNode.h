// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"
#include "BindableValue/UAFBindableTypes.h"
#include "Templates/NonNullPointer.h"
#include "UAF/AnimNodes/UAFBlendStackNode.h"

#include "UAFBlendByBoolNode.generated.h"

#define UE_API UAFANIMNODE_API

namespace UE::UAF
{
	// BlendByBool Anim Node selects between two child nodes based on a bool
	USTRUCT(DisplayName = "Blend By Bool")
	struct FUAFBlendByBoolNodeDesc : public FUAFAnimNodeDesc
	{
		GENERATED_BODY()

		/**
		 * Bool value used to select between TrueNode and FalseNode.
		 * Bind to a UAF bool variable at runtime by setting the Binding field.
		 */
		UPROPERTY(EditAnywhere, Meta=(ShowOnNode), Category = Properties)
		FBindableBool BoolValue;

		// Evaluation Frequency: should we select the appropriate child once at creation time, or every frame.
		UPROPERTY(EditAnywhere, Category = Properties)
		EBlendStackEvaluationFrequency EvaluationFrequency = EBlendStackEvaluationFrequency::OnUpdate;

		// Child Node to instantiate if input bool is true
		UPROPERTY(EditAnywhere, Category = Properties)
		FUAFAnimNodeDescEx TrueNode;

		// Child Node to instantiate if input bool is false
		UPROPERTY(EditAnywhere, Category = Properties)
		FUAFAnimNodeDescEx FalseNode;

		// Transition and blend description for transitioning between child nodes
		UPROPERTY(EditAnywhere, NoClear, Category = Properties)
		TInstancedStruct<FUAFTransitionDesc> Transition = MakeDefaultTransitionDesc();

		// FUAFAnimNodeDesc impl
		UE_API virtual FUAFAnimNodePtr CreateInstance(FUAFAnimGraphUpdateContext& Context) const override;
	};

	// BlendByBool Instance
	struct FUAFBlendByBoolNode : public FUAFBlendStackNode
	{
		// Its own id, or it would inherit FUAFBlendStackNode's and a snapshot could not tell the two apart
		UAF_DECLARE_ANIMNODE(FUAFBlendByBoolNode)

		explicit FUAFBlendByBoolNode(EForceInit) : FUAFBlendStackNode(ForceInit) {}
		UE_API explicit FUAFBlendByBoolNode(FUAFAnimGraphUpdateContext& Context, const FUAFBlendByBoolNodeDesc& InDesc);

		// FUAFAnimNode impl
		UE_API virtual void NetSerialize(FUAFNetArchive& NetAr) override;
		UE_API virtual void NetCollectDescriptors(FUAFNetArchive& NetAr) const override;
		UE_API virtual void PostNetSerialize(FUAFAnimGraphUpdateContext& Context) override;
		UE_API virtual void PreUpdate(FUAFAnimGraphUpdateContext& Context) override;
		
	#if UAF_TRACE_ENABLED
		UE_API virtual FString GetDebugName() const override;
		UE_API virtual UStruct* GetDebugStruct() const override;
    #endif

	private:
		// A pointer rather than a reference so the EForceInit constructor can leave it uninitialized; a snapshot
		// restores it through the desc table (FUAFNetArchive::SerializeDescriptor)
		TNonNullPtr<const FUAFBlendByBoolNodeDesc> Desc { EDefaultConstructNonNullPtr::UnsafeDoNotUse };
		bool bCurrentValue = false;
	};
}

#undef UE_API
