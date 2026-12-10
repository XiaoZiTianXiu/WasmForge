// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Modules/ModuleManager.h"
#include "Styles/RemoteControlComponentsEditorStyle.h"

class FRemoteControlComponentsEditorModule : public IModuleInterface
{
public:
	//~ Begin IModuleInterface
	virtual void StartupModule() override
	{
		// Initialize the Style on Startup Module
		FRemoteControlComponentsEditorStyle::Get();
	}
	//~ End IModuleInterface
};

IMPLEMENT_MODULE(FRemoteControlComponentsEditorModule, RemoteControlComponentsEditor)
