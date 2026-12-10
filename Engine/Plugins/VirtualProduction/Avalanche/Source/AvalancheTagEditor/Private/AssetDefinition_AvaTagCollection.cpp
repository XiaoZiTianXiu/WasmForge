// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AssetDefinition_AvaTagCollection.h"
#include "AvaTagCollection.h"

FText UAssetDefinition_AvaTagCollection::GetAssetDisplayName() const
{
	return NSLOCTEXT("AssetTypeActions", "AssetTypeActions_AvaTagCollection", "Motion Design Tag Collection");
}

FLinearColor UAssetDefinition_AvaTagCollection::GetAssetColor() const
{
	return FLinearColor(FColor(165, 243, 243));
}

TSoftClassPtr<UObject> UAssetDefinition_AvaTagCollection::GetAssetClass() const
{
	return UAvaTagCollection::StaticClass();
}
