// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
 
#include "CoreMinimal.h"
#include "AssetTypeActions_Base.h"

#define UE_API RIGMAPPEREDITOR_API

/**
 * The asset actions for the URigMapperDefinition data asset class and link to its asset editor toolkit
 */
class FRigMapperDefinitionAssetTypeActions : public FAssetTypeActions_Base
{
public:
	UE_API virtual UClass* GetSupportedClass() const override;
	UE_API virtual FText GetName() const override;
	UE_API virtual FColor GetTypeColor() const override;
	UE_API virtual uint32 GetCategories() override;
	UE_API virtual void OpenAssetEditor(const TArray<UObject*>& InObjects, TSharedPtr<IToolkitHost> EditWithinLevelEditor) override;
};

#undef UE_API
