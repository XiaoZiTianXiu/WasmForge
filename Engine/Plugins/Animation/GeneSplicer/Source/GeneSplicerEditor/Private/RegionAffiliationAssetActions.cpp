// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "RegionAffiliationAssetActions.h"
#include "RegionAffiliationAsset.h"

UClass* FRegionAffiliationAssetTypeActions::GetSupportedClass() const
{
	return URegionAffiliationAsset::StaticClass();
}

FText FRegionAffiliationAssetTypeActions::GetName() const
{
	return INVTEXT("Region Affiliation");
}

FColor FRegionAffiliationAssetTypeActions::GetTypeColor() const
{
	return FColor::Cyan;
}

uint32 FRegionAffiliationAssetTypeActions::GetCategories()
{
	return EAssetTypeCategories::Misc;
}
