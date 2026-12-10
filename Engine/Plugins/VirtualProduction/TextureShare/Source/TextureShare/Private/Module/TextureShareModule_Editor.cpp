// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Module/TextureShareModule.h"

#if WITH_EDITOR
#include "Module/TextureShareLog.h"
#include "Misc/TextureShareStrings.h"

#include "ISettingsModule.h"
#include "Game/Settings/TextureShareSettings.h"

//////////////////////////////////////////////////////////////////////////////////////////////
#define LOCTEXT_NAMESPACE "TextureShare"

//////////////////////////////////////////////////////////////////////////////////////////////
// FTextureShareModule
//////////////////////////////////////////////////////////////////////////////////////////////
void FTextureShareModule::RegisterSettings_Editor()
{
	if (ISettingsModule* SettingsModule = FModuleManager::GetModulePtr<ISettingsModule>("Settings"))
	{
		SettingsModule->RegisterSettings(
			UTextureShareSettings::Container,
			UTextureShareSettings::Category,
			UTextureShareSettings::Section,
			LOCTEXT("RuntimeSettingsName", "TextureShare"),
			LOCTEXT("RuntimeSettingsDescription", "Configure TextureShare"),
			GetMutableDefault<UTextureShareSettings>()
		);
	}
}
void FTextureShareModule::UnregisterSettings_Editor()
{
	if (ISettingsModule* SettingsModule = FModuleManager::GetModulePtr<ISettingsModule>("Settings"))
	{
		SettingsModule->UnregisterSettings(UTextureShareSettings::Container, UTextureShareSettings::Category, UTextureShareSettings::Section);
	}
}

#undef LOCTEXT_NAMESPACE 

#endif
