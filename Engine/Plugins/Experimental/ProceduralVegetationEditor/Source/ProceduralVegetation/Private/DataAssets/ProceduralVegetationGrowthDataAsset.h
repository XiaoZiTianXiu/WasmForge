// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Engine/DataAsset.h"
#include "GeometryCollection/ManagedArrayCollection.h"
#include "ProceduralVegetationGrowthDataAsset.generated.h"

USTRUCT()
struct FPVGrowthVariationInfo
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, Category = "Variations", meta=(Tooltip="Name of the variation. Matches the output pin label."))
	FName Name;
};

UCLASS(BlueprintType)
class PROCEDURALVEGETATION_API UProceduralVegetationGrowthDataAsset : public UDataAsset
{
	GENERATED_BODY()
	
public:
	UPROPERTY()
	TMap<FString, FManagedArrayCollection> Variants;

	UPROPERTY(VisibleAnywhere, Category = "Growth Data")
	TArray<FPVGrowthVariationInfo> GrowthVariations;

private:
	UPROPERTY(EditAnywhere, Category="Internal", meta = (DevelopmentOnly))
	FDirectoryPath JsonDirectoryPath;

	UFUNCTION(CallInEditor, Category="Internal", meta = (DevelopmentOnly))
	void UpdateDataAsset();
};
