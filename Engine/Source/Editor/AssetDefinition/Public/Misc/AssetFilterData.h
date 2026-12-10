// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Object.h"
#include "AssetRegistry/ARFilter.h"
#include "AssetCategoryPath.h"

#include "AssetFilterData.generated.h"

USTRUCT()
struct FAssetFilterData
{
	GENERATED_BODY()

public:
	FString Name;
	
	FText DisplayText;

	TArray<FAssetCategoryPath> FilterCategories;
	
	FARFilter Filter;
};
