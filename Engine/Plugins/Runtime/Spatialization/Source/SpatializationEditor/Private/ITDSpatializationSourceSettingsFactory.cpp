// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ITDSpatializationSourceSettingsFactory.h"
#include "AudioAnalytics.h"
#include "ITDSpatializationSourceSettings.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ITDSpatializationSourceSettingsFactory)

UITDSpatializationSettingsFactory::UITDSpatializationSettingsFactory(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SupportedClass = UITDSpatializationSourceSettings::StaticClass();

	bCreateNew = true;
	bEditorImport = false;
	bEditAfterNew = true;
}

UObject* UITDSpatializationSettingsFactory::FactoryCreateNew(UClass* Class, UObject* InParent, FName InName, EObjectFlags Flags,
	UObject* Context, FFeedbackContext* Warn)
{
	Audio::Analytics::RecordEvent_Usage("Spatialization.SettingsCreated");
	return NewObject<UITDSpatializationSourceSettings>(InParent, InName, Flags);
}

uint32 UITDSpatializationSettingsFactory::GetMenuCategories() const
{
	return EAssetTypeCategories::Sounds;
}
