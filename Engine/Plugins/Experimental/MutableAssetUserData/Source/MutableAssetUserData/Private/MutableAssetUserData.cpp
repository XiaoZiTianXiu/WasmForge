// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MutableAssetUserData.h"
#include "MuCO/CustomizableObjectUserDataAssetCollector.h"
#include "Engine/AssetUserData.h"

void FMutableAssetUserData::CollectAssets(TAdderReserverRef<FSoftObjectPath> Adder) const
{
	if (const ICustomizableObjectUserDataAssetCollector* AssetCollector = 
			Cast<ICustomizableObjectUserDataAssetCollector>(AssetUserData))
	{
		AssetCollector->CollectAssets(Adder);
	}
}


void FMutableAssetUserData::CollectObjects(TArray<TStrongObjectPtr<UObject>>& Objects) const
{
	Objects.Add(TStrongObjectPtr<UObject>(AssetUserData));	
}
