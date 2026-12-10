// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ChaosModularVehicle/ChaosModularVehicleEnginePlugin.h"

#include "Modules/ModuleManager.h"
#include "ChaosModularVehicle/ChaosSimModuleManager.h"
#include "PhysicsPublic.h"

class FChaosModularVehicleEnginePlugin : public IChaosModularVehicleEnginePlugin
{
  public:
	/** IModuleInterface implementation */

	virtual void StartupModule() override
	{
		check(GConfig);
		OnPhysSceneInitHandle = FPhysicsDelegates::OnPhysSceneInit.AddRaw(this, &FChaosModularVehicleEnginePlugin::PhysSceneInit);
		OnPhysSceneTermHandle = FPhysicsDelegates::OnPhysSceneTerm.AddRaw(this, &FChaosModularVehicleEnginePlugin::PhysSceneTerm);
	}

	virtual void ShutdownModule() override
	{
		FPhysicsDelegates::OnPhysSceneInit.Remove(OnPhysSceneInitHandle);
		FPhysicsDelegates::OnPhysSceneTerm.Remove(OnPhysSceneTermHandle);
	}

	void PhysSceneInit(FPhysScene* PhysScene)
	{
		new FChaosSimModuleManager(PhysScene);
	}

	void PhysSceneTerm(FPhysScene* PhysScene)
	{
		FChaosSimModuleManager* VehicleManager = FChaosSimModuleManager::GetManagerFromScene(PhysScene);
		if (VehicleManager != nullptr)
		{
			VehicleManager->DetachFromPhysScene(PhysScene);
			delete VehicleManager;
			VehicleManager = nullptr;
		}
	}

	FDelegateHandle OnPhysSceneInitHandle;
	FDelegateHandle OnPhysSceneTermHandle;

};

IMPLEMENT_MODULE(FChaosModularVehicleEnginePlugin, ChaosModularVehicleEngine)
