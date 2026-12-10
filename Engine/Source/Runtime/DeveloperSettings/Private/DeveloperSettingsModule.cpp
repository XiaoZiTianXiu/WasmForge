// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Modules/ModuleManager.h"
#include "Modules/ModuleInterface.h"

class FDeveloperSettingsModule : public IModuleInterface
{
public:
	/** IModuleInterface implementation */
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
};

void FDeveloperSettingsModule::StartupModule()
{
}

void FDeveloperSettingsModule::ShutdownModule()
{
}

IMPLEMENT_MODULE(FDeveloperSettingsModule, DeveloperSettings );
