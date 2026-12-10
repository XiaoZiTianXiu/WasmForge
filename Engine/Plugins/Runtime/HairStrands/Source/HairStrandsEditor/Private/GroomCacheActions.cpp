// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GroomCacheActions.h"
#include "EditorFramework/AssetImportData.h"
#include "GroomCustomAssetEditorToolkit.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(GroomCacheActions)

FLinearColor UAssetDefinition_GroomCacheAsset::GetAssetColor() const
{
	return FColor::White;
}

void UAssetDefinition_GroomCacheAsset::GetResolvedSourceFilePaths(const TArray<UObject*>& TypeAssets, TArray<FString>& OutSourceFilePaths) const
{
	for (UObject* Asset : TypeAssets)
	{
		const UGroomCache* GroomCache = Cast<UGroomCache>(Asset);
		if (GroomCache && GroomCache->AssetImportData)
		{
			GroomCache->AssetImportData->ExtractFilenames(OutSourceFilePaths);
		}
	}
}
