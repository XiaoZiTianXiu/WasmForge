// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "HarmonixEditorModule.h"
#include "Modules/ModuleManager.h"
#include "Logging/LogMacros.h"

#include "IAssetTools.h"
#include "ISettingsModule.h"

#include "PropertyEditorModule.h"
#include "Customization/HarmonixPluginSettingsCustomization.h"

#define LOCTEXT_NAMESPACE "HarmonixEditor"

DEFINE_LOG_CATEGORY(LogHarmonixEditor)

void FHarmonixEditorModule::StartupModule()
{
	// Register property customizations
	FPropertyEditorModule& PropertyEditorModule = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");
	PropertyEditorModule.RegisterCustomClassLayout("HarmonixPluginSettings", FOnGetDetailCustomizationInstance::CreateStatic(&FHarmonixPluginSettingsCustomization::MakeInstance));

}

void FHarmonixEditorModule::ShutdownModule()
{
	FPropertyEditorModule& PropertyEditorModule = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");
	PropertyEditorModule.UnregisterCustomClassLayout("HarmonixPluginSettings");
}

IMPLEMENT_MODULE(FHarmonixEditorModule, HarmonixEditor);

#undef LOCTEXT_NAMESPACE
