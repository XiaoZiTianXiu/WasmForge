// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuCO/CustomizableObjectExternalAssetCollector.h"
#include "UObject/ObjectPtr.h"

#include "MutableAssetUserData.generated.h"

#define UE_API MUTABLEASSETUSERDATA_API

class UAssetUserData;

USTRUCT(BlueprintType, meta = (DisplayName = "Asset User Data", PinColor = "#949494"))
struct FMutableAssetUserData : public FCustomizableObjectExternalAssetCollector
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = AssetUserData)
	TObjectPtr<UAssetUserData> AssetUserData;


	/** FCustomizableObjectExternalAssetCollector Interface */
	UE_API virtual void CollectAssets(TAdderReserverRef<FSoftObjectPath> Adder) const override;
	UE_API virtual void CollectObjects(TArray<TStrongObjectPtr<UObject>>& Objects) const override;
};

#undef UE_API
