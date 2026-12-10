// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DynamicWindImportData.h"

#include "DynamicWindBlueprintLibrary.generated.h"

class USkeletalMesh;
class UStaticMesh;
class UTexture2D;

UCLASS()
class UDynamicWindBlueprintLibrary : public UObject
{
	GENERATED_BODY()

	UFUNCTION(BlueprintCallable, Category="DynamicWind")
	static bool ConvertPivotPainterTreeToSkeletalMesh(
		const UStaticMesh* TreeStaticMesh,
		UTexture2D* TreePivotPosTexture,
		int32 TreePivotUVIndex,
		USkeletalMesh* TargetSkeletalMesh,
		USkeleton* TargetSkeleton
	);

	/** Creates or replaces the DynamicWind asset user data on a skeletal mesh from a DynamicWind JSON file (prompts user for file). */
	UFUNCTION(BlueprintCallable, Category="DynamicWind")
	static bool ImportDynamicWindSkeletalDataFromFile(USkeletalMesh* TargetSkeletalMesh);

	/** Creates or replaces the DynamicWind asset user data on a skeletal mesh from a DynamicWind JSON file at specified path. */
	UFUNCTION(BlueprintCallable, Category="DynamicWind")
	static bool ImportDynamicWindSkeletalDataFromJsonFile(USkeletalMesh* TargetSkeletalMesh, const FString& JsonFilePath);

	/** Creates or replaces the DynamicWind asset user data on a skeletal mesh from a string in the DynamicWind JSON format. */
	UFUNCTION(BlueprintCallable, Category="DynamicWind")
	static bool ImportDynamicWindSkeletalDataFromJsonString(USkeletalMesh* TargetSkeletalMesh, const FString& JsonString);

	/** Creates or replaces the DynamicWind asset user data on a skeletal mesh from import data. */
	UFUNCTION(BlueprintCallable, Category="DynamicWind")
	static bool ImportDynamicWindSkeletalData(USkeletalMesh* TargetSkeletalMesh, const FDynamicWindSkeletalImportData& ImportData);

	/** Parses a string in the DynamicWind JSON format into import data. */
	UFUNCTION(BlueprintCallable, Category="DynamicWind")
	static bool ConvertJsonStringToDynamicWindSkeletalImportData(const FString& JsonString, FDynamicWindSkeletalImportData& OutImportData);
};
