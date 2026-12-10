// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Modules/ModuleManager.h"

#include "RemoteControlPreset.h"
#include "Controller/RCControllerContainer.h"

/**
 * Remote Control Logic Module Class
 */
class FRemoteControlLogicModule : public IModuleInterface
{
public:
	//~ Begin IModuleInterface
	virtual void StartupModule() override
	{
		URemoteControlPreset::OnPostInitPropertiesRemoteControlPreset.AddRaw(this, &FRemoteControlLogicModule::OnPostInitPropertiesRemoteControlPreset);
	}

	virtual void ShutdownModule() override
	{
		URemoteControlPreset::OnPostInitPropertiesRemoteControlPreset.RemoveAll(this);
	}
	//~ End IModuleInterface

private:
	void OnPostInitPropertiesRemoteControlPreset(URemoteControlPreset* InPreset) const
	{
		// Create a new controller for preset if that does not exists
		if (InPreset && !InPreset->IsControllerContainerValid())
		{
			URCControllerContainer* ControllerContainer = NewObject<URCControllerContainer>(InPreset, NAME_None, RF_Transactional);
			ControllerContainer->PresetWeakPtr = InPreset;

			InPreset->SetControllerContainer(ControllerContainer);
		}
	}
};

IMPLEMENT_MODULE(FRemoteControlLogicModule, RemoteControlLogic);