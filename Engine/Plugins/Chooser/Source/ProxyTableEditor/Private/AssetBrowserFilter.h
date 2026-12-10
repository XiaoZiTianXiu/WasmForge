// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AssetRegistry/AssetData.h"
#include "CoreMinimal.h"

#include "AssetBrowserFilter.generated.h"

class USkeleton;

// Base struct for filtering assets shown in the Proxy Table's embedded Asset Browser tab.
// Derived structs are picked via an InstancedStruct property on UProxyTable.
USTRUCT(BlueprintType)
struct FAssetBrowserFilterBase
{
	GENERATED_BODY()

	virtual ~FAssetBrowserFilterBase() = default;

	// Returns true if the asset should be FILTERED OUT (hidden).
	// Convention matches FOnShouldFilterAsset / USkeleton::ShouldFilterAsset.
	virtual bool ShouldFilterAsset(const FAssetData& InAssetData) const
	{
		return false;
	}

	// Populates FAssetPickerConfig::Filter.ClassPaths — restricts the browser to
	// certain asset types. Empty = no class restriction (show everything).
	virtual void GetAllowedClassPaths(TArray<FTopLevelAssetPath>& OutClassPaths) const
	{
	}
};

// Filters the Asset Browser to animation assets compatible with a specific Skeleton.
USTRUCT(DisplayName = "Skeleton Filter", Meta = (Category = "Animation"))
struct FAnimSkeletonAssetBrowserFilter : public FAssetBrowserFilterBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Filter")
	TObjectPtr<USkeleton> Skeleton;

	virtual bool ShouldFilterAsset(const FAssetData& InAssetData) const override;
	virtual void GetAllowedClassPaths(TArray<FTopLevelAssetPath>& OutClassPaths) const override;
};
