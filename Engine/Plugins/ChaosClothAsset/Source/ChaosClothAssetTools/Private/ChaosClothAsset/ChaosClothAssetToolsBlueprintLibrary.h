// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Kismet/BlueprintFunctionLibrary.h"

#include "ChaosClothAssetToolsBlueprintLibrary.generated.h"

class UChaosClothAssetBase;
class UClothingAssetBase;
class USkeletalMesh;

/**
 * Editor-utility scripting library for Chaos-Cloth-driven clothing on Skeletal Meshes.
 *
 * Restricted to editor-scripting use by living in an editor-only module (ChaosClothAssetTools);
 * not present in cooked runtime targets.
 */
UCLASS(MinimalAPI)
class UChaosClothAssetToolsBlueprintLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * Create a new clothing data from a Chaos Cloth asset, outered to SkeletalMesh but NOT yet inserted into MeshClothingAssets.
	 * Pass the returned object to USkeletalMeshEditorSubsystem::AddClothingData to complete the add, then BindClothingDataToSection to bind it to a section.
	 *
	 * @param SkeletalMesh       Target Skeletal Mesh (used as the ClothingData's outer).
	 * @param ChaosClothAsset    Source cloth or outfit asset.
	 * @param ClothingDataName   Desired name for the ClothingData object. If NAME_None, the source asset's default name is used. If specified and already taken in SkeletalMesh's inner namespace, the call fails.
	 * @param OutErrorMessage    Populated on failure with the reason.
	 * @return the new wrapper on success; nullptr and OutErrorMessage set otherwise.
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Chaos Cloth", meta = (Keywords = "Chaos Cloth Skeletal Mesh Create Clothing Data"))
	static UClothingAssetBase* CreateChaosClothingData(
		USkeletalMesh* SkeletalMesh,
		UChaosClothAssetBase* ChaosClothAsset,
		FName ClothingDataName,
		FString& OutErrorMessage);
};
