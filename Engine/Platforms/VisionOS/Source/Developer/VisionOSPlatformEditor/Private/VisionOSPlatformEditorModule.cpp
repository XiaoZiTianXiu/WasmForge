// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ISettingsModule.h"
#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"
#include "VisionOSRuntimeSettings.h"

#define LOCTEXT_NAMESPACE "FVisionOSPlatformEditorModule"


/**
 * Module for VisionOS as a target platform
 */
class FVisionOSPlatformEditorModule
	: public IModuleInterface
{
	// IModuleInterface interface

	virtual void StartupModule() override
	{
		// register settings
		ISettingsModule* SettingsModule = FModuleManager::GetModulePtr<ISettingsModule>("Settings");
		if (SettingsModule != nullptr)
		{
			SettingsModule->RegisterSettings("Project", "Platforms", "VisionOS",
				LOCTEXT("VisionOSSettingsName", "visionOS"),
				LOCTEXT("VisionOSSettingsDescription", "Settings for visionOS projects"),
				GetMutableDefault<UVisionOSRuntimeSettings>());

		}
	}

	virtual void ShutdownModule() override
	{
		ISettingsModule* SettingsModule = FModuleManager::GetModulePtr<ISettingsModule>("Settings");

		if (SettingsModule != nullptr)
		{
			SettingsModule->UnregisterSettings("Project", "Platforms", "VisionOS");
		}
	}
};


IMPLEMENT_MODULE(FVisionOSPlatformEditorModule, VisionOSPlatformEditor);

#undef LOCTEXT_NAMESPACE
