// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "GenePoolAssetActions.h"
#include "GenePoolAsset.h"

UClass* FGenePoolAssetTypeActions::GetSupportedClass() const
{
	return UGenePoolAsset::StaticClass();
}

FText FGenePoolAssetTypeActions::GetName() const
{
	return INVTEXT("Gene Pool");
}

FColor FGenePoolAssetTypeActions::GetTypeColor() const
{
	return FColor::Cyan;
}

uint32 FGenePoolAssetTypeActions::GetCategories()
{
	return EAssetTypeCategories::Misc;
}
