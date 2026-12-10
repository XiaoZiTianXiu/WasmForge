// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ChaosModularVehicle/VehicleSimClutchComponent.h"
#include "SimModule/SimModulesInclude.h"
#include "VehicleUtility.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(VehicleSimClutchComponent)

UVehicleSimClutchComponent::UVehicleSimClutchComponent()
{
	// set defaults
	ClutchStrength = 1.0f;
}

Chaos::ISimulationModuleBase* UVehicleSimClutchComponent::CreateNewCoreModule() const
{
	// use the UE properties to setup the physics state
	Chaos::FClutchSettings Settings;

	Settings.ClutchStrength = ClutchStrength;
	Chaos::ISimulationModuleBase* Clutch = new Chaos::FClutchSimModule(Settings);
	return Clutch;
}

