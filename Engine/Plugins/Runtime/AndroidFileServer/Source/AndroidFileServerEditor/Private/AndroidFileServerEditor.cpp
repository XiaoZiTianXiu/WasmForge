// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AndroidFileServerEditor.h"
#include "ISettingsModule.h"
#include "AndroidFileServerRuntimeSettings.h"
#include "Modules/ModuleManager.h"

/**
 * Implements the AndroidFileServerEditor module.
 */

#define LOCTEXT_NAMESPACE "AndroidFileServer"

void FAndroidFileServerEditorModule::StartupModule()
{
	// register settings
	ISettingsModule* SettingsModule = FModuleManager::GetModulePtr<ISettingsModule>("Settings");

	if (SettingsModule != nullptr)	
	{
		SettingsModule->RegisterSettings("Project", "Plugins", "AndroidFileServer",
			LOCTEXT("AndroidFileServerSettingsName", "AndroidFileServer"),
			LOCTEXT("AndroidFileServerSettingsDescription", "Project settings for AndroidFileServer plugin"),
			GetMutableDefault<UAndroidFileServerRuntimeSettings>()
		);
	}
}

void FAndroidFileServerEditorModule::ShutdownModule()
{
	// unregister settings
	ISettingsModule* SettingsModule = FModuleManager::GetModulePtr<ISettingsModule>("Settings");

	if (SettingsModule != nullptr)
	{
       		SettingsModule->UnregisterSettings("Project", "Plugins", "AndroidFileServer");
	}
}


IMPLEMENT_MODULE(FAndroidFileServerEditorModule, AndroidFileServerEditor);

#undef LOCTEXT_NAMESPACE
