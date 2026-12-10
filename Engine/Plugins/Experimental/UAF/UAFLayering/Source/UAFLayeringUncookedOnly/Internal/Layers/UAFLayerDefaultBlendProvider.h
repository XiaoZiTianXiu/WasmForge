// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once


#include "CoreMinimal.h"
#include "UAFLayerBlendProviderBase.h"
#include "UAFLayeringCommonTypes.h"
#include "BindableValue/UAFBindableTypes.h"
#include "Curves/CurveFloat.h"
#include "StructUtils/InstancedStruct.h"
#include "UAF/AnimOps/UAFBlendRotationSpace.h"
#include "UAF/BlendMask/UAFSkeletonBlendMask.h"
#include "UAF/BlendProfile/UAFBlendProfile.h"

#include "UAFLayerDefaultBlendProvider.generated.h"

class UAnimNextController;
class URigVMPin;
class UUAFBlendMask;
class UUAFBlendProfile;


USTRUCT(DisplayName="Default Blend")
struct FUAFDefaultBlendProvider : public FUAFLayerBlendProviderBase
{
	GENERATED_BODY()

public:
	// Begin FUAFLayerBlendProvider
	virtual URigVMPin* CreateBlendGraphTrait(UE::UAF::Layering::FLayerTraitCreationContext& LayerCreationContext) override;
	virtual bool CreateLayerBlendAnimNodeDesc(const UE::UAF::Layering::FLayerAnimNodeCreationContext& LayerCreationContext, TInstancedStruct<UE::UAF::Layering::FUAFDefaultLayerNodeDesc>& OutAnimNodeData) override;
	
	virtual TSharedRef<SWidget> CreateLayerBlendWidget(const TSharedRef<IPropertyRowGenerator>& LayerRowGenerator) override;
	
	virtual const FSlateBrush* GetOverrideLayerBackground() const override;
	virtual bool GetIndicatorConfigOverride(UE::UAF::Layering::FLayerIndicatorConfig& OutIndicator) const override;
	virtual bool IsCacheOnly() const override { return BlendMode == EUAFLayerBlendMode::CacheOnly; }
	// End FUAFLayerBlendProvider


public:
	// The blend mode this layer uses to blend its result with the pose result of the previous layer 
	UPROPERTY(EditAnywhere, Category = "Layer")
	EUAFLayerBlendMode BlendMode = EUAFLayerBlendMode::Blend;
	
	// TODO: In the future we should be able to read this out of the blend mask 
	// If a blend mask is applied, this is the named set for abstract hierarchies that mask relates to
	UPROPERTY(EditAnywhere, Category = "Layer")
	FName SetName = NAME_None;
	
	// If the layer is currently enabled at all 
	UPROPERTY(EditAnywhere, Category = "Layer|BlendSettings", meta =(DisplayName = "Layer Enabled"))
	FBindableBool bLayerEnabled = true;
	
	// If no custom curve is used, which easing method should be used when this layer is blending in or out  
	UPROPERTY(EditAnywhere, Category = "Layer|BlendSettings")
	FBindableEnum BlendOption = FBindableEnum(EAlphaBlendOption::Linear);
	
	// The weight to use when blending this layer in. 0 == this layer won't get blended in at all, 1 == 100% of the layer gets blended in 
	UPROPERTY(EditAnywhere, Category = "Layer", meta=(ClampMin = "0.0", ClampMax = "1.0", UIMin = "0.0", UIMax = "1.0", Delta=0.1))
	FBindableFloat LayerWeight = 1.0f;
	
	// How long it should take to blend this layer in if it has been disabled previously 
	UPROPERTY(EditAnywhere, Category = "Layer|BlendSettings", meta=(Delta=0.1))
	FBindableFloat LayerBlendInTime = 0.5f;
	
	// How long it should take to blend this layer out 
	UPROPERTY(EditAnywhere, Category = "Layer|BlendSettings", meta=(Delta=0.1))
	FBindableFloat LayerBlendOutTime = 0.5f;
	
	// An optional blend mask to apply when blending this layers pose result with the previous layer result
	UPROPERTY(EditAnywhere, Category = "Layer", meta=(DisplayThumbnail="false"))
	FBindableObject BlendMask = FBindableObject(UUAFSkeletonBlendMask::StaticClass());

	// Space to blend rotations in. Auto uses the layer's space, Local, Mesh and Root blend relative to the parent bone, component or root bone.
	// The result is converted back to the previous layer's space.
	UPROPERTY(EditAnywhere, Category = "Layer", meta = (EditCondition = "BlendMode == EUAFLayerBlendMode::Blend", EditConditionHides))
	FBindableEnum BlendRotationSpace = FBindableEnum(EUAFBlendRotationSpace::Auto);

	// The custom blend curve to use when blending this layer in or out
	UPROPERTY(EditAnywhere, Category = "Layer|BlendSettings", meta=(DisplayThumbnail="false"))
	FBindableObject BlendCurve = FBindableObject(UCurveFloat::StaticClass());

	// The blend profile to use to add more fine grain control over how certain bones should blend in or out
	// This can be used additionally to the blend mask that is used to apply this layer
	UPROPERTY(EditAnywhere, Category = "Layer|BlendSettings", meta=(DisplayThumbnail="false"))
	FBindableObject BlendProfile = FBindableObject(UUAFBlendProfile::StaticClass());
};



