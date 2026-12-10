// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AssetTypeActions_UTBEditorUtilityBlueprint.h"
#include "GlobalEditorUtilityBase.h"
#include "IContentBrowserSingleton.h"
#include "UserToolBoxSubsystem.h"
#include "UTBEditorBlueprint.h"
#define LOCTEXT_NAMESPACE "AssetTypeActions"

/////////////////////////////////////////////////////
// FAssetTypeActions_EditorUtilityBlueprint

FText FAssetTypeActions_UTBEditorBlueprint::GetName() const
{
	return FText::FromString("User ToolBox Command Blueprint");
}

FColor FAssetTypeActions_UTBEditorBlueprint::GetTypeColor() const
{
	return FColor(0, 169, 0);
}

UClass* FAssetTypeActions_UTBEditorBlueprint::GetSupportedClass() const
{
	return UUTBEditorBlueprint::StaticClass();
}

bool FAssetTypeActions_UTBEditorBlueprint::HasActions(const TArray<UObject*>& InObjects) const
{
	return false;
}
uint32 FAssetTypeActions_UTBEditorBlueprint::GetCategories()
{
	return UUserToolboxSubsystem::AssetCategory;
}




#undef LOCTEXT_NAMESPACE
