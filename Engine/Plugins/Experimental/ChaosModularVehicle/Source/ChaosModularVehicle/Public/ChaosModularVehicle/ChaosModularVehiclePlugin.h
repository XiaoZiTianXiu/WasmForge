// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"


//////////////////////////////////////////////////////////////////////////
// IChaosModularVehiclePlugin

class IChaosModularVehiclePlugin : public IModuleInterface
{

public:

	/**
	 * Singleton-like access to this module's interface.  This is just for convenience!
	 * Beware of calling this during the shutdown phase, though.  Your module might have been unloaded already.
	 *
	 * @return Returns singleton instance, loading the module on demand if needed
	 */
	static inline IChaosModularVehiclePlugin& Get()
	{
		return FModuleManager::LoadModuleChecked< IChaosModularVehiclePlugin >("ChaosModularVehicle");
	}

	/**
	 * Checks to see if this module is loaded and ready.  It is only valid to call Get() if IsAvailable() returns true.
	 *
	 * @return True if the module is loaded and ready to use
	 */
	static inline bool IsAvailable()
	{
		return FModuleManager::Get().IsModuleLoaded("ChaosModularVehicle");
	}

//private:
//
//	void PhysSceneInit(FPhysScene* PhysScene);
//	void PhysSceneTerm(FPhysScene* PhysScene);
//
//	FDelegateHandle OnPhysSceneInitHandle;
//	FDelegateHandle OnPhysSceneTermHandle;
};
