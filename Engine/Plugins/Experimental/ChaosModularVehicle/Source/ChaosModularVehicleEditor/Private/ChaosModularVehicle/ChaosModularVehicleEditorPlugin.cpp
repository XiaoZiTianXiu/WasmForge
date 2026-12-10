// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ChaosModularVehicle/ChaosModularVehicleEditorPlugin.h"

#include "Modules/ModuleManager.h"
#include "ChaosModularVehicle/ChaosSimModuleManager.h"


class FChaosModularVehicleEditorPlugin : public IChaosModularVehicleEditorPlugin
{
  public:
	/** IModuleInterface implementation */

	virtual void StartupModule() override
	{
	}

	virtual void ShutdownModule() override
	{
	}

};

IMPLEMENT_MODULE(FChaosModularVehicleEditorPlugin, ChaosModularVehicleEditor)
