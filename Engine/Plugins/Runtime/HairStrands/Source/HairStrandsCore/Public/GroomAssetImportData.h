// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "EditorFramework/AssetImportData.h"
#include "GroomAssetImportData.generated.h"

UCLASS(MinimalAPI)
class UGroomAssetImportData : public UAssetImportData
{
	GENERATED_UCLASS_BODY()

public:

	UPROPERTY()
	TObjectPtr<class UGroomImportOptions> ImportOptions;

	UPROPERTY()
	TObjectPtr<class UGroomCreateStrandsTexturesOptions> HairStrandsTexturesOptions;
};
