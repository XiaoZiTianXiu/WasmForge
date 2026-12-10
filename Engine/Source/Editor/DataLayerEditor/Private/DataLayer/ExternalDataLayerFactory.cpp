// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DataLayer/ExternalDataLayerFactory.h"
#include "WorldPartition/DataLayer/ExternalDataLayerAsset.h"
#include "Settings/EditorExperimentalSettings.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ExternalDataLayerFactory)

UExternalDataLayerFactory::UExternalDataLayerFactory(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SupportedClass = UExternalDataLayerAsset::StaticClass();
	bCreateNew = true;
	bEditorImport = false;
	bEditAfterNew = true;
}

bool UExternalDataLayerFactory::CanCreateNew() const
{
	if (!GetDefault<UEditorExperimentalSettings>()->bEnableWorldPartitionExternalDataLayers)
	{
		return false;
	}
	return Super::CanCreateNew();
}

UObject* UExternalDataLayerFactory::FactoryCreateNew(UClass* Class, UObject* InParent, FName InName, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn)
{
	UDataLayerAsset* DataLayerAsset = NewObject<UExternalDataLayerAsset>(InParent, InName, Flags);
	DataLayerAsset->OnCreated();
	return DataLayerAsset;
}
