// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "QuixelAssetTypes.generated.h"

USTRUCT()
struct FSemanticTags
{
	GENERATED_BODY()

	UPROPERTY()
	FString Asset_Type;
};

USTRUCT()
struct FAssetMetaDataJson
{
	GENERATED_BODY()

	UPROPERTY()
	FString Id;

	UPROPERTY()
	TArray<FString> Categories;

	UPROPERTY()
	FSemanticTags SemanticTags;

	UPROPERTY()
	float Displacement_Bias_Tier1 = -1.0f;

	UPROPERTY()
	float Displacement_Scale_Tier1 = -1.0f;
};

class FQuixelAssetTypes
{
public:
	static TTuple<FString, FString> ExtractMeta(const FString& JsonFile, const FString& GltfFile = "");
};
