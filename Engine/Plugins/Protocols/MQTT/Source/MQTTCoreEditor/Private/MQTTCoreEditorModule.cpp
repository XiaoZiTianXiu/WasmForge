// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MQTTCoreEditorModule.h"

#include "ISettingsModule.h"
#include "MQTTClientSettings.h"
#include "Modules/ModuleManager.h"

#define LOCTEXT_NAMESPACE "MQTTCoreEditor"

void FMQTTCoreEditorModule::StartupModule()
{
	ISettingsModule* SettingsModule = FModuleManager::GetModulePtr<ISettingsModule>("Settings");

	// Register global settings
	if (SettingsModule != nullptr)
	{
		SettingsModule->RegisterSettings("Project", "Plugins", "MQTT",
										LOCTEXT("ProjectSettings_Label", "MQTT"),
										LOCTEXT("ProjectSettings_Description", "Configure MQTT settings"),
										GetMutableDefault<UMQTTClientSettings>()
		);
	}
}

void FMQTTCoreEditorModule::ShutdownModule()
{
	// Unregister global settings
	ISettingsModule* SettingsModule = FModuleManager::GetModulePtr<ISettingsModule>("Settings");
	if (SettingsModule)
	{
		SettingsModule->UnregisterSettings("Project", "Plugins", "MQTT");
	}
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FMQTTCoreEditorModule, MQTTCoreEditor)
