// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AssetDefinition_SmartObjectDefinition.h"
#include "IAssetTools.h"
#include "SmartObjectAssetEditor.h"
#include "SmartObjectDefinition.h"
#include "SmartObjectEditorStyle.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AssetDefinition_SmartObjectDefinition)

#define LOCTEXT_NAMESPACE "AssetTypeActions"

FText UAssetDefinition_SmartObjectDefinition::GetAssetDisplayName() const
{
	return LOCTEXT("AssetTypeActions_SmartObjectDefinition", "SmartObject Definition");
}

FLinearColor UAssetDefinition_SmartObjectDefinition::GetAssetColor() const
{
	return FSmartObjectEditorStyle::TypeColor;
}

TSoftClassPtr<> UAssetDefinition_SmartObjectDefinition::GetAssetClass() const
{
	return USmartObjectDefinition::StaticClass();
}

TConstArrayView<FAssetCategoryPath> UAssetDefinition_SmartObjectDefinition::GetAssetCategories() const
{
	static const FAssetCategoryPath Categories[] = { FAssetCategoryPath(EAssetCategoryPaths::AI, LOCTEXT("AssetDefinition_SmartObjectDefinitionSubMenu", "NPC"), ECategoryMenuType::Section) };
	return Categories;
}

EAssetCommandResult UAssetDefinition_SmartObjectDefinition::OpenAssets(const FAssetOpenArgs& OpenArgs) const
{
	UAssetEditorSubsystem* AssetEditorSubsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();

	for (USmartObjectDefinition* Definition : OpenArgs.LoadObjects<USmartObjectDefinition>())
	{
		USmartObjectAssetEditor* AssetEditor = NewObject<USmartObjectAssetEditor>(AssetEditorSubsystem, NAME_None, RF_Transient);
		AssetEditor->SetObjectToEdit(Definition);
		AssetEditor->Initialize();
	}
	return EAssetCommandResult::Handled;
}

#undef LOCTEXT_NAMESPACE
