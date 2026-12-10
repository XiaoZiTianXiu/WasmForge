// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DisplayClusterLightCardTemplateHelpers.h"

#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "LightCardTemplates/DisplayClusterLightCardTemplate.h"

TArray<UDisplayClusterLightCardTemplate*> UE::DisplayClusterLightCardTemplateHelpers::GetLightCardTemplates(bool bFavoritesOnly)
{
	TArray<UDisplayClusterLightCardTemplate*> OutLightCardTemplates;
	
	const IAssetRegistry& AssetRegistry = FModuleManager::GetModuleChecked<FAssetRegistryModule>(AssetRegistryConstants::ModuleName).Get();
	
	TArray<FAssetData> TemplateAssets;
	const FTopLevelAssetPath ClassPath = UDisplayClusterLightCardTemplate::StaticClass()->GetClassPathName();
	AssetRegistry.GetAssetsByClass(ClassPath, TemplateAssets, true);

	for (const FAssetData& AssetData : TemplateAssets)
	{
		// Skip assets that fail to load
		UDisplayClusterLightCardTemplate* AssetObject = Cast<UDisplayClusterLightCardTemplate>(AssetData.GetAsset());
		if (AssetObject != nullptr && (!bFavoritesOnly || AssetObject->bIsFavorite))
		{
			OutLightCardTemplates.Add(AssetObject);
		}
	}

	return OutLightCardTemplates;
}
