// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Factories/RemoteControlPresetFactory.h"

#include "AssetToolsModule.h"
#include "EngineAnalytics.h"
#include "IAssetTools.h"
#include "RemoteControlPreset.h"

#define LOCTEXT_NAMESPACE "RemoteControlPresetFactory"

URemoteControlPresetFactory::URemoteControlPresetFactory()
{
	bCreateNew = true;
	bEditAfterNew = true;
	SupportedClass = URemoteControlPreset::StaticClass();
}

UObject* URemoteControlPresetFactory::FactoryCreateNew(UClass* Class, UObject* InParent, FName Name, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn)
{
	if (FEngineAnalytics::IsAvailable())
	{
		FEngineAnalytics::GetProvider().RecordEvent(TEXT("RemoteControl.CreateRemoteControlPreset"));	
	}
	return NewObject<URemoteControlPreset>(InParent, Name, Flags);
}

bool URemoteControlPresetFactory::ShouldShowInNewMenu() const
{
	return true;
}

uint32 URemoteControlPresetFactory::GetMenuCategories() const
{
	IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();
	return AssetTools.FindAdvancedAssetCategory("VirtualProduction");
}

#undef LOCTEXT_NAMESPACE
