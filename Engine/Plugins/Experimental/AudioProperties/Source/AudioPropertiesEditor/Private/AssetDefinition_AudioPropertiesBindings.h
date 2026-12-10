// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AssetTypeActions/AssetDefinitionDefault_AudioDiffable.h"
#include "AudioPropertiesBindings.h"
#include "AudioPropertiesEditorModule.h"

#include "AssetDefinition_AudioPropertiesBindings.generated.h"

UCLASS()
class UAssetDefinition_AudioPropertiesBindings : public UAssetDefinitionDefault_AudioDiffable
{
	GENERATED_BODY()

public:
	//~ Begin UAssetDefinition
	virtual FText GetAssetDisplayName() const override { return NSLOCTEXT("AssetTypeActions", "AssetTypeActions_AudioPropertiesBindings", "Audio Properties Bindings"); }
	virtual FLinearColor GetAssetColor() const override { return FLinearColor(AudioPropertiesEditorModule::AssetColor); }
	virtual TSoftClassPtr<UObject> GetAssetClass() const override { return UAudioPropertiesBindings::StaticClass(); }
	virtual TConstArrayView<FAssetCategoryPath> GetAssetCategories() const override;
	//~ End UAssetDefinition
};
