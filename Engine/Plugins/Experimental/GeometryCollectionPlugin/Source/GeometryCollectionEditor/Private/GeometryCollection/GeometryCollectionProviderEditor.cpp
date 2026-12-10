// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GeometryCollection/GeometryCollectionProviderEditor.h"

#include "GeometryCollection/GeometryCollectionCache.h"
#include "GeometryCollection/GeometryCollectionObject.h"

#include "AssetToolsModule.h"
#include "UObject/Package.h"
#include "Misc/PackageName.h"

UGeometryCollectionCache* FTargetCacheProviderEditor::GetCacheForCollection(const UGeometryCollection* InCollection)
{
	// Put it in the same folder as the collection
	UPackage* CollectionPackage = InCollection->GetOutermost();
	check(CollectionPackage);

	FAssetToolsModule& AssetToolsModule = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools");
	FString PackageName;
	FString AssetName;
	AssetToolsModule.Get().CreateUniqueAssetName(CollectionPackage->GetName(), TEXT("_Cache"), PackageName, AssetName);

	UObject* NewCacheObj = AssetToolsModule.Get().CreateAsset(AssetName, FPackageName::GetLongPackagePath(PackageName), UGeometryCollectionCache::StaticClass(), nullptr);
	return CastChecked<UGeometryCollectionCache>(NewCacheObj);
}

