// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "Misc/Guid.h"
#include "MaterialExpressionIO.h"
#include "MaterialValueType.h"
#include "Materials/MaterialExpression.h"
#include "MaterialExpressionLandscapeLayerBlend.generated.h"

class UTexture;
struct FPropertyChangedEvent;
struct FMaterialParameterInfo;

UENUM()
enum ELandscapeLayerBlendType : int
{
	LB_WeightBlend,
	LB_AlphaBlend,
	LB_HeightBlend,
};

// Allows to control the legacy blend behavior. This enum is a "3-way bool" in order to activate the legacy behavior by default only on existing content
// The alternative to this would have been a bool + a global version bump
UENUM()
enum class ELandscapeLayerBlendLegacyBehavior : uint8
{
	Unset,
	UseLegacy,
	UseNew
};

USTRUCT()
struct FLayerBlendInput
{
	GENERATED_USTRUCT_BODY()

	UPROPERTY(EditAnywhere, Category=LayerBlendInput)
	FName LayerName;

	UPROPERTY(EditAnywhere, Category=LayerBlendInput)
	TEnumAsByte<ELandscapeLayerBlendType> BlendType;

	UPROPERTY(meta = (RequiredInput = "false", ToolTip = "Defaults to 'ConstLayerInput' if not specified"))
	FExpressionInput LayerInput;

	UPROPERTY(meta = (RequiredInput = "false", ToolTip = "Defaults to 'ConstHeightInput' if not specified"))
	FExpressionInput HeightInput;

	UPROPERTY(EditAnywhere, Category=LayerBlendInput)
	float PreviewWeight;

	/** only used if LayerInput is not hooked up */
	UPROPERTY(EditAnywhere, Category = LayerBlendInput)
	FVector ConstLayerInput;

	/** only used if HeightInput is not hooked up */
	UPROPERTY(EditAnywhere, Category=LayerBlendInput)
	float ConstHeightInput;

	FLayerBlendInput()
		: BlendType(0)
		, PreviewWeight(0.0f)
		, ConstLayerInput(0.0f, 0.0f, 0.0f)
		, ConstHeightInput(0.0f)
	{
	}
};

UCLASS(collapsecategories, hidecategories=Object, MinimalAPI)
class UMaterialExpressionLandscapeLayerBlend : public UMaterialExpression
{
	GENERATED_UCLASS_BODY()
	
	/**
	Default value to blend from when the landscape layers' weights are < 1, if connected.
	If not connected, the default will be 0 or, when blending material attributes, either each attribute's default value (with CVar
	landscape.UseLegacyLayerBlendMaterialExpressionBehavior 0) or 0 (when CVar landscape.UseLegacyLayerBlendMaterialExpressionBehavior >=1)
	*/
	UPROPERTY(meta = (RequiredInput = "false"))
	FExpressionInput DefaultInput;

	UPROPERTY(EditAnywhere, Category=MaterialExpressionLandscapeLayerBlend)
	TArray<FLayerBlendInput> Layers;

	/**
	Enable in order to revert to the legacy behavior for the Landscape Layer Blend node : 
	- In the legacy behavior, the WeightBlended layers would not get normalized (only added), assuming that they were normalized at the source data level, which is not always true (e.g. non-weight-blended layers). 
	- In the new behavior, normalization only occurs when the weight sum is above 1, allowing layer weights to be slowly increased when growing from 0 to 1 (instead of the final value going straight to 1). 
	- In the legacy behavior, if the shading model is blended, it picks the last shading model for a layer whose weight is >= 0.5, while in new behavior, the shading model whose layer weight is >= 0.5 and superior to all other layers' weights is picked.
	- In the legacy behavior, Material Attributes are blended against a zero base instead of against each attribute's default value, so that when all layer weights are 0, the output is 0, like in the non-Material Attributes path. Comparatively, in the new behavior, we blend against the material attribute's default value (e.g. for specular : 0.5). 
	*/
	// Note : a details customization handles the display of this property so that it appears as a checkbox to the user (or doesn't appear at all if landscape.UseLegacyLayerBlendMaterialExpressionBehavior != 1)
	UPROPERTY(EditAnywhere, AdvancedDisplay, Category=MaterialExpressionLandscapeLayerBlend)
	ELandscapeLayerBlendLegacyBehavior LegacyBlendBehavior = ELandscapeLayerBlendLegacyBehavior::Unset;

	//~ Begin UObject Interface
	LANDSCAPE_API virtual void Serialize(FStructuredArchive::FRecord Record) override;
	LANDSCAPE_API virtual void PostLoad() override;
	LANDSCAPE_API virtual void PreSave(FObjectPreSaveContext ObjectSaveContext) override;
#if WITH_EDITOR
	LANDSCAPE_API virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
	//~ End UObject Interface

	//~ Begin UMaterialExpression Interface
	LANDSCAPE_API virtual EMaterialValueType GetInputValueType(int32 InputIndex) override;
	virtual EMaterialValueType GetOutputValueType(int32 InputIndex) override { return MCT_Unknown; }
	LANDSCAPE_API virtual bool IsResultMaterialAttributes(int32 OutputIndex) override;
	LANDSCAPE_API virtual int32 Compile(class FMaterialCompiler* Compiler, int32 OutputIndex) override;
	LANDSCAPE_API virtual void Build(MIR::FEmitter& Emitter) override;
	LANDSCAPE_API virtual void GetCaption(TArray<FString>& OutCaptions) const override;
	UE_DEPRECATED_OVERRIDE(5.5, "Use FExpressionInputIterator instead or GetInput() directly.")
	LANDSCAPE_API virtual TArrayView<FExpressionInput*> GetInputsView() override;
	LANDSCAPE_API virtual FExpressionInput* GetInput(int32 InputIndex) override;
	LANDSCAPE_API virtual FName GetInputName(int32 InputIndex) const override;


	/**
	 * Gets the landscape layer names
	 */
	LANDSCAPE_API virtual void GetLandscapeLayerNames(TArray<FName>& OutLayers) const override;
#endif
	LANDSCAPE_API virtual UObject* GetReferencedTexture() const override;
	LANDSCAPE_API virtual ReferencedTextureArray GetReferencedTextures() const override;
	virtual bool CanReferenceTexture() const override { return true; }
	//~ End UMaterialExpression Interface

	/** Returns true if the legacy behavior can be individually overridden on each material expression (i.e. landscape.UseLegacyLayerBlendMaterialExpressionBehavior == 1) */
	static LANDSCAPE_API bool IsLegacyBlendBehaviorUserOverridable();

	LANDSCAPE_API bool UseLegacyBlendBehavior() const;
	
};



