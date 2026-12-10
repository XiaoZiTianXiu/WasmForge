// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "HierarchyTableAssetDefinition.h"
#include "HierarchyTable.h"
#include "HierarchyTableEditorToolkit.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(HierarchyTableAssetDefinition)

#define LOCTEXT_NAMESPACE "HierarchyTable"

FText UAssetDefinition_HierarchyTable::GetAssetDisplayName() const
{
	return LOCTEXT("HierarchyTable", "Hierarchy Table");
}

FLinearColor UAssetDefinition_HierarchyTable::GetAssetColor() const
{
	return FLinearColor(FColor::Purple);
}

TSoftClassPtr<UObject> UAssetDefinition_HierarchyTable::GetAssetClass() const
{
	return UHierarchyTable::StaticClass();
}

EAssetCommandResult UAssetDefinition_HierarchyTable::OpenAssets(const FAssetOpenArgs& OpenArgs) const
{
	if (OpenArgs.OpenMethod == EAssetOpenMethod::Edit)
	{
		TArray<UObject*> Assets = OpenArgs.LoadObjects<UObject>();
		MakeShared<FHierarchyTableEditorToolkit>()->InitEditor(Assets);
	}

	return EAssetCommandResult::Handled;
}

TConstArrayView<FAssetCategoryPath> UAssetDefinition_HierarchyTable::GetAssetCategories() const
{
	static const TArray<FAssetCategoryPath> Categories = 
		{
			FAssetCategoryPath(EAssetCategoryPaths::Misc, LOCTEXT("AssetDefinition_HierarchyTableSubMenu", "Other"), ECategoryMenuType::Section)
		};
	return Categories;
}

#undef LOCTEXT_NAMESPACE
