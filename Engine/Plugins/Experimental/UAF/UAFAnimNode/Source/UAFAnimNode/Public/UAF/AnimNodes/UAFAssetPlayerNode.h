// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"
#include "BindableValue/UAFBindableTypes.h"
#include "UAF/AnimNodes/UAFBlendStackNode.h"

#include "UAFAssetPlayerNode.generated.h"

#define UE_API UAFANIMNODE_API

namespace UE::UAF
{

	// AssetPlayer Anim Node constructs an anim node from an asset which can be bound to a variable or function 
	// Asset type must have a registered factory (eg A Sequence Asset will create a Sequence Player Node)
	// Will either evaluate the binding on create, and create the corresponding node, or create a blend stack node which will blend between assets as the binding changes value
	USTRUCT(DisplayName = "Asset Player")
	struct FUAFAssetPlayerNodeDesc : public FUAFAnimNodeDesc
	{
		GENERATED_BODY()

		/**
		 * Object to construct a node from
		 */
		UPROPERTY(EditAnywhere, Category = Properties, meta = (ShowOnNode))
		FBindableObject Asset;

		// Initial position in seconds, driven via node timeline interface.
		UPROPERTY(EditAnywhere, Category = Properties, meta = (Units = "s"))
		FBindableFloat StartTime = 0.0f;

		// Evaluation Frequency: should we select resolve the object binding once at creation time, or every frame.
		UPROPERTY(EditAnywhere, Category = Properties)
		EBlendStackEvaluationFrequency EvaluationFrequency = EBlendStackEvaluationFrequency::OnUpdate;

		// Transition and blend description for transitioning between child nodes
		UPROPERTY(EditAnywhere, NoClear, Category = Properties)
		TInstancedStruct<FUAFTransitionDesc> Transition = MakeDefaultTransitionDesc();

		// FUAFAnimNodeDesc impl
		UE_API virtual FUAFAnimNodePtr CreateInstance(FUAFAnimGraphUpdateContext& Context) const override;
	};

	// AssetPlayer Instance
	struct FUAFAssetPlayerNode : public FUAFBlendStackNode
	{
		UE_API explicit FUAFAssetPlayerNode(FUAFAnimGraphUpdateContext& Context, const FUAFAssetPlayerNodeDesc& InData);
		void UpdateChildNode(FUAFAnimGraphUpdateContext& Context);

		// FUAFAnimNode impl
		UE_API virtual void PreUpdate(FUAFAnimGraphUpdateContext& Context) override;
		
	#if UAF_TRACE_ENABLED
		UE_API virtual FString GetDebugName() const override;
		UE_API virtual UStruct* GetDebugStruct() const override;
    #endif

	private:
		const FUAFAssetPlayerNodeDesc& Desc;
		TWeakObjectPtr<UObject> CurrentAsset;
	};
}

#undef UE_API
