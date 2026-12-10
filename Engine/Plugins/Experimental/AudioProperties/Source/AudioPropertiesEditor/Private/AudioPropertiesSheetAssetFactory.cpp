// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AudioPropertiesSheetAssetFactory.h"

#include "AudioPropertiesSheet.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AudioPropertiesSheetAssetFactory)

UAudioPropertiesSheetAssetFactory::UAudioPropertiesSheetAssetFactory(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SupportedClass = UAudioPropertiesSheetAsset::StaticClass();
	bCreateNew = true;
	bEditorImport = false;
	bEditAfterNew = true;
}


UObject* UAudioPropertiesSheetAssetFactory::FactoryCreateNew(UClass* Class, UObject* InParent, FName Name, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn)
{
	return NewObject<UAudioPropertiesSheetAsset>(InParent, Name, Flags);
}
