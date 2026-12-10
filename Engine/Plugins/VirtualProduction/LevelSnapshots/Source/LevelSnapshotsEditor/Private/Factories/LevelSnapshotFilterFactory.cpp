// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LevelSnapshotFilterFactory.h"
#include "LevelSnapshotFilters.h"

#include "AssetToolsModule.h"
#include "Kismet2/KismetEditorUtilities.h"

#define LOCTEXT_NAMESPACE "LevelSnapshotFilterFactory"

ULevelSnapshotBlueprintFilterFactory::ULevelSnapshotBlueprintFilterFactory()
{
	SupportedClass = UBlueprint::StaticClass();
	ParentClass = ULevelSnapshotBlueprintFilter::StaticClass();

	bCreateNew = true;
	bEditAfterNew = true;
}

FText ULevelSnapshotBlueprintFilterFactory::GetDisplayName() const
{
	return LOCTEXT("DisplayName", "Level Snapshot Filter");
}

UObject* ULevelSnapshotBlueprintFilterFactory::FactoryCreateNew(UClass* Class, UObject* InParent, FName Name, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn)
{
	UBlueprint* FilterBlueprint = nullptr;
	if (ensure(SupportedClass == Class))
	{
		ensure(0 != (RF_Public & Flags));
		FilterBlueprint = FKismetEditorUtilities::CreateBlueprint(ParentClass, InParent, Name, BPTYPE_Normal, UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass(), NAME_None);
	}
	return FilterBlueprint;	
}

uint32 ULevelSnapshotBlueprintFilterFactory::GetMenuCategories() const
{
	IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();
	return AssetTools.FindAdvancedAssetCategory("VirtualProduction");
}

TArray<FAssetCategoryPath> ULevelSnapshotBlueprintFilterFactory::GetAssetMenuPathsForCategory(FName InCategory) const
{
	if (SupportedClass == UBlueprint::StaticClass() && ParentClass)
	{
		return GetAssetMenuPaths(ParentClass, InCategory);
	}
	
	return Super::GetAssetMenuPathsForCategory(InCategory);
}

#undef LOCTEXT_NAMESPACE
