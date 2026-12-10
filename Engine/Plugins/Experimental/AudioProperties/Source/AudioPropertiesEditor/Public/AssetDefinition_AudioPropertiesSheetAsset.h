// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AssetTypeActions/AssetDefinitionDefault_AudioDiffable.h"
#include "AudioPropertiesEditorModule.h"
#include "AudioPropertiesSheet.h"

#include "AssetDefinition_AudioPropertiesSheetAsset.generated.h"

struct FToolMenuSection;

UCLASS(MinimalAPI)
class UAssetDefinition_AudioPropertiesSheetAsset : public UAssetDefinitionDefault_AudioDiffable
{
	GENERATED_BODY()

public:
	//~ Begin UAssetDefinition
	virtual FText GetAssetDisplayName() const override { return NSLOCTEXT("AssetTypeActions", "AssetTypeActions_AudioPropertiesSheetAsset", "Audio Properties Sheet"); }
	virtual FLinearColor GetAssetColor() const override { return FLinearColor(AudioPropertiesEditorModule::AssetColor); }
	virtual TSoftClassPtr<UObject> GetAssetClass() const override { return UAudioPropertiesSheetAsset::StaticClass(); }
	virtual TConstArrayView<FAssetCategoryPath> GetAssetCategories() const override;
	virtual EAssetCommandResult OpenAssets(const FAssetOpenArgs& OpenArgs) const override;
	//~ End UAssetDefinition

	FToolMenuSection* FindContextMenuSection(FName SectionName) const;
	
private:
	virtual TArray<FToolMenuSection*> RebuildContextMenuSections() const;
	
};
