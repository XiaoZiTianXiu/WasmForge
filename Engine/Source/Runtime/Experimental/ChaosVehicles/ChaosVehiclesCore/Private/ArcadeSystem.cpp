// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ArcadeSystem.h"

#if VEHICLE_DEBUGGING_ENABLED
UE_DISABLE_OPTIMIZATION
#endif

namespace Chaos
{

	FTorqueControlSim::FTorqueControlSim(const FTorqueControlConfig* SetupIn) 
		: TVehicleSystem<FTorqueControlConfig>(SetupIn)
	{

	}

	FTargetRotationControlSim::FTargetRotationControlSim(const FTargetRotationControlConfig* SetupIn) 
		: TVehicleSystem<FTargetRotationControlConfig>(SetupIn)
	{

	}

	FStabilizeControlSim::FStabilizeControlSim(const FStabilizeControlConfig* SetupIn) 
		: TVehicleSystem<FStabilizeControlConfig>(SetupIn)
	{

	}

} // namespace Chaos

#if VEHICLE_DEBUGGING_ENABLED
UE_ENABLE_OPTIMIZATION
#endif
