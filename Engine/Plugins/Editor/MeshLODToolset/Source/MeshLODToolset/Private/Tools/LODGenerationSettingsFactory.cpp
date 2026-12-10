// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tools/LODGenerationSettingsFactory.h"
#include "Tools/LODGenerationSettingsAsset.h"
#include "AssetTypeCategories.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(LODGenerationSettingsFactory)

#define LOCTEXT_NAMESPACE "UStaticMeshLODGenerationSettingsFactory"

UStaticMeshLODGenerationSettingsFactory::UStaticMeshLODGenerationSettingsFactory(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SupportedClass = UStaticMeshLODGenerationSettings::StaticClass();
	bCreateNew = true;
	bText = true;
	bEditAfterNew = true;
	bEditorImport = false;
}

UObject* UStaticMeshLODGenerationSettingsFactory::FactoryCreateNew(UClass* Class, UObject* InParent, FName Name, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn)
{
	UStaticMeshLODGenerationSettings* NewSettings = NewObject<UStaticMeshLODGenerationSettings>(InParent, Class, Name, Flags);
	check(NewSettings);
	return NewSettings;
}


uint32 UStaticMeshLODGenerationSettingsFactory::GetMenuCategories() const
{
	return EAssetTypeCategories::None;
}

FText UStaticMeshLODGenerationSettingsFactory::GetDisplayName() const
{
	return LOCTEXT("MenuEntry", "AutoLOD Settings");
}

FString UStaticMeshLODGenerationSettingsFactory::GetDefaultNewAssetName() const
{
	return TEXT("AutoLODSettings");
}

#undef LOCTEXT_NAMESPACE
