// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SimModule/AxleModule.h"
#include "SimModule/SimModuleTree.h"
#include "VehicleUtility.h"

#if VEHICLE_DEBUGGING_ENABLED
UE_DISABLE_OPTIMIZATION
#endif

namespace Chaos
{

	FAxleSimModule::FAxleSimModule(const FAxleSettings& Settings)
		: TSimModuleSettings<FAxleSettings>(Settings)
	{

	}

	void FAxleSimModule::Simulate(float DeltaTime, const FAllInputs& Inputs, FSimModuleTree& VehicleModuleSystem)
	{
		float BrakeTorque = 0.0f;
		TransmitTorque(VehicleModuleSystem, DriveTorque, BrakeTorque);
		IntegrateAngularVelocity(DeltaTime, Setup().AxleInertia);
	}


} // namespace Chaos

#if VEHICLE_DEBUGGING_ENABLED
UE_ENABLE_OPTIMIZATION
#endif
