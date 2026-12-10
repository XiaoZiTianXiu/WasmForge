// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AssetDefinition_InterchangeImportTestPlan.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AssetDefinition_InterchangeImportTestPlan)

TConstArrayView<FAssetCategoryPath> UAssetDefinition_InterchangeImportTestPlan::GetAssetCategories() const
{
	static const auto Categories = 
		{
			FAssetCategoryPath(EAssetCategoryPaths::Misc ,NSLOCTEXT("AssetDefinition", "InterchangeImportTestPlan_SubMenu", "Other"), ECategoryMenuType::Section)
		};
	return Categories;
}

EAssetCommandResult UAssetDefinition_InterchangeImportTestPlan::OpenAssets(const FAssetOpenArgs& OpenArgs) const
{
	for (UInterchangeImportTestPlan* TestPlan : OpenArgs.LoadObjects<UInterchangeImportTestPlan>())
	{
		FSimpleAssetEditor::CreateEditor(EToolkitMode::Standalone, OpenArgs.ToolkitHost, TestPlan);
	}

	return EAssetCommandResult::Handled;
}
