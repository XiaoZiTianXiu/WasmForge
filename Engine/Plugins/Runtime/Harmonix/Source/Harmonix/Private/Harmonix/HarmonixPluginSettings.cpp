// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "Harmonix/HarmonixPluginSettings.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(HarmonixPluginSettings)


#define LOCTEXT_NAMESPACE "Harmonix"

UHarmonixPluginSettings::UHarmonixPluginSettings()
{
	CategoryName = TEXT("Plugins");
	SectionName = TEXT("Harmonix");
}

#if WITH_EDITOR

FText UHarmonixPluginSettings::GetSectionText() const
{
	return LOCTEXT("PluginSettingsDisplayName", "Harmonix");
}


#endif

#undef LOCTEXT_NAMESPACE
