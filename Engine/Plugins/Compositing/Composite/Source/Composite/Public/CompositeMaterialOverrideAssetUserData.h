// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Engine/AssetUserData.h"
#include "CompositeMaterialOverrideAssetUserData.generated.h"

class UMaterialInterface;
class UMaterialInstanceDynamic;
class UPrimitiveComponent;
class UCompositeLayerPlate;

/** Stores the component's original material assignments so they can be restored after its last plate reference is removed. Saved with the component independently of the transient edit listener. */
UCLASS()
class UCompositeMaterialOverrideAssetUserData : public UAssetUserData
{
	GENERATED_BODY()

public:
	/** Captures original assignments before returning a Composite-owned MID for this slot. Existing user MIDs are copied so their parameters remain unchanged. */
	static COMPOSITE_API UMaterialInstanceDynamic* GetOrCreateMaterialInstance(UPrimitiveComponent& Primitive, int32 ElementIndex);

	/** Applies a material to all slots. The first application captures the original mesh overrides or primitive material assignments; subsequent applications preserve that snapshot. */
	static COMPOSITE_API void ApplyMaterial(UPrimitiveComponent& Primitive, UMaterialInterface* Material);

	/** Restores the snapshot if no other plate references the component and its material layout still matches. Once no other plate references it, discards the recovery data even if restoration is skipped. */
	static COMPOSITE_API void RestoreMaterials(UPrimitiveComponent& Primitive, const UCompositeLayerPlate* DepartingPlate);

private:
	/** Captures assignments once, before either material replacement or plate texture binding changes the component. */
	static UCompositeMaterialOverrideAssetUserData* CaptureOriginalMaterials(UPrimitiveComponent& Primitive);

	/** Checks material count and, for mesh components, slot names and the backing asset when available before restoring the snapshot. */
	bool MatchesPrimitive(const UPrimitiveComponent& Primitive) const;

	/** Static or skinned mesh asset captured before the first application. Used to skip restoration if the asset changes; null for components without a recognized backing mesh asset. */
	UPROPERTY()
	TObjectPtr<UObject> MeshAsset;

	/** Mesh material slot names captured before the first application. Restoration is skipped if the names or their order change. Empty for non-mesh primitives. */
	UPROPERTY()
	TArray<FName> SlotNames;

	/** Original assignments captured before the first application. Stores explicit overrides for mesh components, where null preserves material inheritance, or GetMaterial() values for other primitives. The array length also guards against changes in material count. */
	UPROPERTY()
	TArray<TObjectPtr<UMaterialInterface>> OriginalMaterials;

	/** MIDs created for plate texture binding, indexed by material slot. Only these instances may be updated in place by Composite. */
	UPROPERTY()
	TArray<TObjectPtr<UMaterialInstanceDynamic>> CompositeMaterials;
};
