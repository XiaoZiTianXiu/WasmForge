// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "BindableValue/UAFBindableTypes.h"
#include "CoreMinimal.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"
#include "UAF/AnimOps/UAFBlendRotationSpace.h"
#include "UAF/AnimOps/UAFBlendTwoPerValueAnimOp.h"
#include "UAF/BlendMask/UAFBlendMask.h"

#include "UAFBlendLayerNode.generated.h"

#define UE_API UAFANIMNODE_API

namespace UE::UAF
{
	USTRUCT(DisplayName = "Blend Layer")
	struct FUAFBlendLayerNodeDesc : public FUAFAnimNodeDesc
	{
		GENERATED_BODY()

		// The global weight of the layer input.
		UPROPERTY(EditAnywhere, Category = Properties, meta = (ShowOnNode))
		FBindableFloat LayerNodeWeight = 1.0f;

		UPROPERTY(EditAnywhere, Category = Properties)
		FUAFAnimNodeDescEx BaseNode;

		UPROPERTY(EditAnywhere, Category = Properties)
		FUAFAnimNodeDescEx LayerNode;
		
		UPROPERTY(EditAnywhere, Category = Properties, meta = (ShowOnNode))
		FBindableObject BlendMask = FBindableObject(::UUAFBlendMask::StaticClass());
		
		UPROPERTY(EditAnywhere, Category = Properties)
		EAlphaBlendOption BlendOption = UE::Anim::DefaultBlendOption;

		// Space to blend rotations in. Auto uses the layer's space, Local, Mesh and Root blend relative to the parent bone, component or root bone.
		// The result is converted back to the base's space.
		UPROPERTY(EditAnywhere, Category = Properties)
		FBindableEnum BlendRotationSpace = FBindableEnum(EUAFBlendRotationSpace::Auto);

		// FUAFAnimNodeDesc impl
		UE_API virtual FUAFAnimNodePtr CreateInstance(FUAFAnimGraphUpdateContext& Context) const override;
	};
	
	// BlendLayer Instance
	struct FUAFBlendLayerNode : public FUAFAnimNode
	{
		UE_API explicit FUAFBlendLayerNode(FUAFAnimGraphUpdateContext& Context, const FUAFBlendLayerNodeDesc& InData);

		// FUAFAnimNode impl
		UE_API virtual void PreUpdate(FUAFAnimGraphUpdateContext& Context) override;
		UE_API virtual void* GetInterface(FUAFAnimNodeInterfaceId Id, FUAFAnimNodeVisitorStack& VisitorStack) override;
		UE_API virtual float GetChildBlendWeight(int32 ChildIndex) const override;

	#if UAF_TRACE_ENABLED
		UE_API virtual FString GetDebugName() const override;
		UE_API virtual UStruct* GetDebugStruct() const override;
    #endif

	private:
		static constexpr int32 BaseChildIndex = 0;
		static constexpr int32 LayerChildIndex = 1;

		const FUAFBlendLayerNodeDesc& Data;
		
		FUAFBlendTwoPerValueAnimOp AnimOp;
	};
}

#undef UE_API