// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "LandscapeEditTypes.h"
#include "UObject/ObjectMacros.h"
#include "UObject/Object.h"
#include "LandscapeLayerInfoObject.generated.h"

class UPhysicalMaterial;
class UTexture2D;
struct FPropertyChangedEvent;


struct FOnLandscapeLayerInfoDataChangedParams
{
	FOnLandscapeLayerInfoDataChangedParams(const ULandscapeLayerInfoObject& InLayerInfoObject, const FPropertyChangedEvent& InPropertyChangedEvent = FPropertyChangedEvent(/*InProperty = */nullptr))
		: PropertyChangedEvent(InPropertyChangedEvent)
		, LayerInfoObject(&InLayerInfoObject)
	{
	}

	/** Provides some additional context about how data has changed (property, type of change...) */
	FPropertyChangedEvent PropertyChangedEvent;

	/** Indicates a user-initiated property change */
	bool bUserTriggered = false;

	/** Indicates the change requires a full landscape update (e.g. parameter affecting heightmap or weightmap...) */
	bool bRequiresLandscapeUpdate = true;

	/** The delegate is triggered each time a data change is requested, even when the data didn't actually change. This indicates that the
	 * was actually modified. This can occur for example when several EPropertyChangeType::Interactive changes are triggered because of the user
	 * manipulating a slider : this will be followed by a final EPropertyChangeType::ValueSet but when this occurs, the data usually is not actually
	 * modified so, to be consistent, we'll still trigger the delegate but indicate that the value didn't actually change, to let the user react appropriately
	 */
	bool bHasValueChanged = true;

	/** Pointer to the ULandscapeLayerInfoObject that broadcast the data change event */
	const ULandscapeLayerInfoObject* LayerInfoObject = nullptr;
};

// ----------------------------------------------------------------------------------

UENUM()
enum class ESplineModulationColorMask : uint8
{
	Red,
	Green,
	Blue,
	Alpha
};


// ----------------------------------------------------------------------------------

UCLASS(MinimalAPI, BlueprintType)
class ULandscapeLayerInfoObject : public UObject
{
	GENERATED_UCLASS_BODY()

	/** Delegate triggered whenever a change occurrs in the layer info object data */
	DECLARE_MULTICAST_DELEGATE_OneParam(FOnLayerInfoDataChanged, const FOnLandscapeLayerInfoDataChangedParams& /*InParams*/);

private:
	UPROPERTY(VisibleAnywhere, Category = LandscapeLayerInfoObject, AssetRegistrySearchable)
	FName LayerName;

	UPROPERTY(EditAnywhere, Category = LandscapeLayerInfoObject, Meta = (DisplayName = "Physical Material", Tooltip = "Physical material to use when this layer is the predominant one at a given location. Note: this is ignored if the Landscape Physical Material node is used in the landscape material. "))
	TObjectPtr<UPhysicalMaterial> PhysMaterial;

	UPROPERTY(EditAnywhere, Category = LandscapeLayerInfoObject, Meta = (ClampMin = "0", ClampMax = "1", Tooltip = "Defines how much 'resistance' areas painted with this layer will offer to the Erosion tool. A hardness of 0 means the layer is fully affected by erosion, while 1 means fully unaffected."))
	float Hardness = 0.0f;

	UPROPERTY(EditAnywhere, Category = LandscapeLayerInfoObject, Meta = (Tooltip = "The color to use for layer usage debug"))
	FLinearColor LayerUsageDebugColor;

	UPROPERTY(EditAnywhere, Category = LandscapeLayerInfoObject, Meta = (Tooltip = "Allows this layer's final weight to be adjusted against others."))
	ELandscapeTargetLayerBlendMethod BlendMethod = ELandscapeTargetLayerBlendMethod::None;

	UPROPERTY(EditAnywhere, Category = LandscapeLayerInfoObject, Meta = (EditCondition = "BlendMethod == ELandscapeTargetLayerBlendMethod::PremultipliedAlphaBlending", Tooltip = "Only available for Advanced Weight Blending. Allows target layers from the same group only to have their weight adjusted against one another."))
	FName BlendGroup;

#if WITH_EDITORONLY_DATA
	UPROPERTY(EditAnywhere, Category = LandscapeLayerInfoObject, Meta = (ClampMin = "0", ClampMax = "1", Tooltip = "The minimum weight that needs to be painted for that layer to be picked up as the dominant physical layer."))
	float MinimumCollisionRelevanceWeight = 0.0f;

	UPROPERTY()
	uint32 bNoWeightBlend_DEPRECATED:1;

	UPROPERTY(EditAnywhere, Category = SplineFalloffModulation, Meta = (DisplayName="Texture", Tooltip = "Texture to modulate the Splines Falloff Layer Alpha"))
	TObjectPtr<UTexture2D> SplineFalloffModulationTexture;

	UPROPERTY(EditAnywhere, Category = SplineFalloffModulation, Meta = (DisplayName = "Color Mask", Tooltip = "Defines which channel of the Spline Falloff Modulation Texture to use."))
	ESplineModulationColorMask SplineFalloffModulationColorMask = ESplineModulationColorMask::Red;

	UPROPERTY(EditAnywhere, Category = SplineFalloffModulation, Meta = (DisplayName = "Tiling", ClampMin = "0.01", Tooltip = "Defines the tiling to use when sampling the Spline Falloff Modulation Texture."))
	float SplineFalloffModulationTiling = 1.0f;

	UPROPERTY(EditAnywhere, Category = SplineFalloffModulation, Meta = (DisplayName = "Bias", ClampMin = "0", Tooltip = "Defines the offset to use when sampling the Spline Falloff Modulation Texture."))
	float SplineFalloffModulationBias = 0.5f;

	UPROPERTY(EditAnywhere, Category = SplineFalloffModulation, Meta = (DisplayName = "Scale", ClampMin = "0", Tooltip = "Allows to scale the value sampled from the Spline Falloff Modulation Texture."))
	float SplineFalloffModulationScale = 1.0f;

	mutable FOnLayerInfoDataChanged OnLayerInfoObjectChangedDelegate;

public:
	// TODO [jared.ritchie] Property is used to hide the unused target layers in the UX when ShowUnusedLayers is false. This data should be per-landscape, so it's not valid to store it in the layer object 
	// Two landscapes can loaded and reference the same layer info object with one of them saying "there is data associated with this layer" and the other, the contrary
	UE_DEPRECATED(5.7, "This property will be removed in a future release.")
	UPROPERTY(NonTransactional, Transient)
	bool IsReferencedFromLoadedData = false;
#endif // WITH_EDITORONLY_DATA

public:

	/** @return the name of the target layer this asset belongs to */
	UFUNCTION(meta = (PythonCallable))
	FName GetLayerName() const { return LayerName; }

	/**
	 * Sets the name of the target layer this asset belongs to.
	 * @param InLayerName : the new target layer name
	 * @param bInModify : true when Modify() needs to be called
	 */
	LANDSCAPE_API void SetLayerName(const FName& InLayerName, bool bInModify);

	/** @return how this layer's weight is blended against the other target layers */
	UFUNCTION(meta = (PythonCallable))
	ELandscapeTargetLayerBlendMethod GetBlendMethod() const { return BlendMethod; }

	/**
	 * Sets how this layer's weight is blended against the other target layers.
	 * @param InBlendMethod : the new blend method
	 * @param bInModify : true when Modify() needs to be called
	 */
	UFUNCTION(meta = (PythonCallable))
	LANDSCAPE_API void SetBlendMethod(ELandscapeTargetLayerBlendMethod InBlendMethod, bool bInModify = true);

	/** @return the group whose layers are weight-blended against one another, NAME_None unless the blend method is advanced weight blending */
	UFUNCTION(meta = (PythonCallable))
	LANDSCAPE_API FName GetBlendGroup() const;

	/**
	 * Sets the blend group. Only used by advanced weight blending.
	 * @param InBlendGroup : the new blend group, NAME_None for no group
	 * @param bInModify : true when Modify() needs to be called
	 */
	LANDSCAPE_API void SetBlendGroup(const FName& InBlendGroup, bool bInModify = true);

	/**
	 * Sets the blend group. Raises a script error unless the blend method is advanced weight blending (PremultipliedAlphaBlending), the
	 * only one that uses the group : GetBlendGroup would not return the new value otherwise.
	 * @param InBlendGroup : the new blend group, None for no group
	 * @param bInModify : true when Modify() needs to be called
	 */
	UFUNCTION(meta = (PythonCallable, ScriptName = "SetBlendGroup"))
	UE_INTERNAL LANDSCAPE_API void SetBlendGroup_Script(FName InBlendGroup, bool bInModify = true);

	/** @return the physical material used where this layer is dominant, null when there is none */
	UFUNCTION(meta = (PythonCallable))
	UPhysicalMaterial* GetPhysicalMaterial() const { return PhysMaterial; }

	/**
	 * Sets the physical material used where this layer is dominant. Ignored when the landscape material uses a Landscape Physical Material node.
	 * @param InPhysicalMaterial : the new physical material, null to clear it
	 * @param bInModify : true when Modify() needs to be called
	 */
	UFUNCTION(meta = (PythonCallable))
	LANDSCAPE_API void SetPhysicalMaterial(UPhysicalMaterial* InPhysicalMaterial, bool bInModify = true);

	/** @return the resistance to the Erosion tool, 0 (fully affected) to 1 (unaffected) */
	UFUNCTION(meta = (PythonCallable))
	float GetHardness() const { return Hardness; }

	/**
	 * Sets the resistance to the Erosion tool.
	 * @param InHardness : the new hardness, 0 (fully affected) to 1 (unaffected). Not validated
	 * @param bInModify : true when Modify() needs to be called
	 * @param InChangeType : the type of change (interactive, value set, ...) reported to listeners
	 */
	LANDSCAPE_API void SetHardness(float InHardness, bool bInModify, EPropertyChangeType::Type InChangeType);

	/**
	 * Sets the resistance to the Erosion tool.
	 * @param InHardness : the new hardness, 0 (fully affected) to 1 (unaffected)
	 * @param bInModify : true when Modify() needs to be called
	 */
	UFUNCTION(meta = (PythonCallable, ScriptName="SetHardness"))
	UE_INTERNAL LANDSCAPE_API void SetHardness_Script(float InHardness, bool bInModify = true);

	/** @return the color the layer usage debug view draws this layer in */
	UFUNCTION(meta = (PythonCallable))
	FLinearColor GetLayerUsageDebugColor() const { return LayerUsageDebugColor; }

	/**
	 * Sets the color the layer usage debug view draws this layer in.
	 * @param InLayerUsageDebugColor : the new debug color. Not validated
	 * @param bInModify : true when Modify() needs to be called
	 * @param InChangeType : the type of change (interactive, value set, ...) reported to listeners
	 */
	LANDSCAPE_API void SetLayerUsageDebugColor(const FLinearColor& InLayerUsageDebugColor, bool bInModify, EPropertyChangeType::Type InChangeType);

	/**
	 * Sets the color the layer usage debug view draws this layer in.
	 * @param InColor : the new debug color
	 * @param bInModify : true when Modify() needs to be called
	 */
	UFUNCTION(meta = (PythonCallable, ScriptName="SetLayerUsageDebugColor"))
	UE_INTERNAL LANDSCAPE_API void SetLayerUsageDebugColor_Script(const FLinearColor& InColor, bool bInModify = true);

	/** @return a debug color derived from the asset path, so the same asset always gets the same color */
	LANDSCAPE_API FLinearColor GenerateLayerUsageDebugColor() const;

#if WITH_EDITORONLY_DATA
	/** @return the minimum weight this layer needs to be picked as the dominant physical layer, 0 to 1 */
	UFUNCTION(meta = (PythonCallable))
	float GetMinimumCollisionRelevanceWeight() const { return MinimumCollisionRelevanceWeight; }

	/**
	 * Sets the minimum weight this layer needs to be picked as the dominant physical layer.
	 * @param InMinimumCollisionRelevanceWeight : the new minimum weight, 0 to 1. Not validated
	 * @param bInModify : true when Modify() needs to be called
	 * @param InChangeType : the type of change (interactive, value set, ...) reported to listeners
	 */
	LANDSCAPE_API void SetMinimumCollisionRelevanceWeight(float InMinimumCollisionRelevanceWeight, bool bInModify, EPropertyChangeType::Type InChangeType);

	/**
	 * Sets the minimum weight this layer needs to be picked as the dominant physical layer.
	 * @param InWeight : the new minimum weight, 0 to 1
	 * @param bInModify : true when Modify() needs to be called
	 */
	UFUNCTION(meta = (PythonCallable, ScriptName="SetMinimumCollisionRelevanceWeight"))
	UE_INTERNAL LANDSCAPE_API void SetMinimumCollisionRelevanceWeight_Script(float InWeight, bool bInModify = true);

	/** @return the texture that modulates the splines falloff of this layer, null when there is none */
	UFUNCTION(meta = (PythonCallable))
	UTexture2D* GetSplineFalloffModulationTexture() const { return SplineFalloffModulationTexture; }

	/**
	 * Sets the texture that modulates the splines falloff of this layer.
	 * @param InTexture : the new texture, null to clear it
	 * @param bInModify : true when Modify() needs to be called
	 */
	UFUNCTION(meta = (PythonCallable))
	LANDSCAPE_API void SetSplineFalloffModulationTexture(UTexture2D* InTexture, bool bInModify = true);

	/** @return the channel of the spline falloff modulation texture that is sampled */
	UFUNCTION(meta = (PythonCallable))
	ESplineModulationColorMask GetSplineFalloffModulationColorMask() const { return SplineFalloffModulationColorMask; }

	/**
	 * Sets the channel of the spline falloff modulation texture that is sampled.
	 * @param InColorMask : the new channel
	 * @param bInModify : true when Modify() needs to be called
	 */
	UFUNCTION(meta = (PythonCallable))
	LANDSCAPE_API void SetSplineFalloffModulationColorMask(ESplineModulationColorMask InColorMask, bool bInModify = true);

	/** @return the tiling used when sampling the spline falloff modulation texture */
	UFUNCTION(meta = (PythonCallable))
	float GetSplineFalloffModulationTiling() const { return SplineFalloffModulationTiling; }

	/**
	 * Sets the tiling used when sampling the spline falloff modulation texture.
	 * @param InSplineFalloffModulationTiling : the new tiling, at least 0.01. Not validated
	 * @param bInModify : true when Modify() needs to be called
	 * @param InChangeType : the type of change (interactive, value set, ...) reported to listeners
	 */
	LANDSCAPE_API void SetSplineFalloffModulationTiling(float InSplineFalloffModulationTiling, bool bInModify, EPropertyChangeType::Type InChangeType);

	/**
	 * Sets the tiling used when sampling the spline falloff modulation texture.
	 * @param InTiling : the new tiling, at least 0.01
	 * @param bInModify : true when Modify() needs to be called
	 */
	UFUNCTION(meta = (PythonCallable, ScriptName="SetSplineFalloffModulationTiling"))
	UE_INTERNAL LANDSCAPE_API void SetSplineFalloffModulationTiling_Script(float InTiling, bool bInModify = true);

	/** @return the offset applied to the value sampled from the spline falloff modulation texture */
	UFUNCTION(meta = (PythonCallable))
	float GetSplineFalloffModulationBias() const { return SplineFalloffModulationBias; }

	/**
	 * Sets the offset applied to the value sampled from the spline falloff modulation texture.
	 * @param InSplineFalloffModulationBias : the new bias, at least 0. Not validated
	 * @param bInModify : true when Modify() needs to be called
	 * @param InChangeType : the type of change (interactive, value set, ...) reported to listeners
	 */
	LANDSCAPE_API void SetSplineFalloffModulationBias(float InSplineFalloffModulationBias, bool bInModify, EPropertyChangeType::Type InChangeType);

	/**
	 * Sets the offset applied to the value sampled from the spline falloff modulation texture.
	 * @param InBias : the new bias, at least 0
	 * @param bInModify : true when Modify() needs to be called
	 */
	UFUNCTION(meta = (PythonCallable, ScriptName="SetSplineFalloffModulationBias"))
	UE_INTERNAL LANDSCAPE_API void SetSplineFalloffModulationBias_Script(float InBias, bool bInModify = true);

	/** @return the scale applied to the value sampled from the spline falloff modulation texture */
	UFUNCTION(meta = (PythonCallable))
	float GetSplineFalloffModulationScale() const { return SplineFalloffModulationScale; }

	/**
	 * Sets the scale applied to the value sampled from the spline falloff modulation texture.
	 * @param InSplineFalloffModulationScale : the new scale, at least 0. Not validated
	 * @param bInModify : true when Modify() needs to be called
	 * @param InChangeType : the type of change (interactive, value set, ...) reported to listeners
	 */
	LANDSCAPE_API void SetSplineFalloffModulationScale(float InSplineFalloffModulationScale, bool bInModify, EPropertyChangeType::Type InChangeType);

	/**
	 * Sets the scale applied to the value sampled from the spline falloff modulation texture.
	 * @param InScale : the new scale, at least 0
	 * @param bInModify : true when Modify() needs to be called
	 */
	UFUNCTION(meta = (PythonCallable, ScriptName="SetSplineFalloffModulationScale"))
	UE_INTERNAL LANDSCAPE_API void SetSplineFalloffModulationScale_Script(float InScale, bool bInModify = true);
#endif // WITH_EDITORONLY_DATA

	//~ Property names for change notifications, so code outside the class can compare FPropertyChangedEvent member names without naming private members.
	static FName GetLayerNameMemberName() { return GET_MEMBER_NAME_CHECKED(ThisClass, LayerName); }
	static FName GetBlendMethodMemberName() { return GET_MEMBER_NAME_CHECKED(ThisClass, BlendMethod); }
	static FName GetBlendGroupMemberName() { return GET_MEMBER_NAME_CHECKED(ThisClass, BlendGroup); }
	static FName GetPhysicalMaterialMemberName() { return GET_MEMBER_NAME_CHECKED(ThisClass, PhysMaterial); }
	static FName GetHardnessMemberName() { return GET_MEMBER_NAME_CHECKED(ThisClass, Hardness); }
	static FName GetLayerUsageDebugColorMemberName() { return GET_MEMBER_NAME_CHECKED(ThisClass, LayerUsageDebugColor); }
#if WITH_EDITORONLY_DATA
	static FName GetMinimumCollisionRelevanceWeightMemberName() { return GET_MEMBER_NAME_CHECKED(ThisClass, MinimumCollisionRelevanceWeight); }
	static FName GetSplineFalloffModulationTextureMemberName() { return GET_MEMBER_NAME_CHECKED(ThisClass, SplineFalloffModulationTexture); }
	static FName GetSplineFalloffModulationColorMaskMemberName() { return GET_MEMBER_NAME_CHECKED(ThisClass, SplineFalloffModulationColorMask); }
	static FName GetSplineFalloffModulationTilingMemberName() { return GET_MEMBER_NAME_CHECKED(ThisClass, SplineFalloffModulationTiling); }
	static FName GetSplineFalloffModulationBiasMemberName() { return GET_MEMBER_NAME_CHECKED(ThisClass, SplineFalloffModulationBias); }
	static FName GetSplineFalloffModulationScaleMemberName() { return GET_MEMBER_NAME_CHECKED(ThisClass, SplineFalloffModulationScale); }
#endif // WITH_EDITORONLY_DATA

	virtual void Serialize(FArchive& Ar) override;

#if WITH_EDITOR
	//~ Begin UObject Interface
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
	virtual void PostLoad() override;
	//~ End UObject Interface

	FOnLayerInfoDataChanged::RegistrationType& OnLayerInfoChanged() const { return OnLayerInfoObjectChangedDelegate; }
	void BroadcastOnLayerInfoObjectDataChanged(FName InPropertyName, bool bInUserTriggered, bool bInRequiresLandscapeUpdate, bool bInHasValueChanged, EPropertyChangeType::Type InChangeType);

#endif
};
