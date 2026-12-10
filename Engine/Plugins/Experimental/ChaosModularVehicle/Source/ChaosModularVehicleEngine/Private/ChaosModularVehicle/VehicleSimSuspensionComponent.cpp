// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ChaosModularVehicle/VehicleSimSuspensionComponent.h"
#include "SimModule/SimModulesInclude.h"
#include "ChaosModularVehicle/SuspensionSimModule.h"
#include "VehicleUtility.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(VehicleSimSuspensionComponent)


UVehicleSimSuspensionComponent::UVehicleSimSuspensionComponent()
{
	// set defaults
	SuspensionAxis = FVector(0, 0, -1);
	SuspensionMaxRaise = 5.0f;
	SuspensionMaxDrop = 5.0f;
	SpringRate = 100.0f;
	SpringPreload = 50.0f;
	SpringDamping = 0.9f;
	SuspensionForceEffect = 100.0f;
	bAnimationEnabled = true;
}

Chaos::ISimulationModuleBase* UVehicleSimSuspensionComponent::CreateNewCoreModule() const
{
	// use the UE properties to setup the physics state
	FSuspensionSettings Settings;

	Settings.SuspensionAxis = SuspensionAxis;
	Settings.MaxRaise = SuspensionMaxRaise;
	Settings.MaxDrop = SuspensionMaxDrop;
	Settings.SpringRate = Chaos::MToCm(SpringRate);
	Settings.SpringPreload = Chaos::MToCm(SpringPreload);
	Settings.SpringDamping = SpringDamping;
	Settings.SuspensionForceEffect = SuspensionForceEffect;

	//Settings.SwaybarEffect = SwaybarEffect;

	Chaos::ISimulationModuleBase* Suspension = new FSuspensionSimModule(Settings);
	Suspension->SetAnimationEnabled(bAnimationEnabled);
	return Suspension;

};
