// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ThrustSystem.h"

#if VEHICLE_DEBUGGING_ENABLED
UE_DISABLE_OPTIMIZATION
#endif

namespace Chaos
{

	FSimpleThrustSim::FSimpleThrustSim(const FSimpleThrustConfig* SetupIn) : TVehicleSystem<FSimpleThrustConfig>(SetupIn)
		, ThrottlePosition(0.f)
		, ThrustForce(FVector::ZeroVector)
		, ThrustDirection(FVector::ZeroVector)
		, ThrusterStarted(false)
		, WorldVelocity(FVector::ZeroVector)
		, Pitch(0.f)
		, Roll(0.f)
		, Yaw(0.f)
	{

	}

	const FVector FSimpleThrustSim::GetThrustLocation() const
	{
		FVector Location = Setup().Offset;

		//if (Setup().Type == EThrustType::HelicopterRotor)
		//{
		//	Location += FVector(Pitch, -Roll, 0.f) * Setup().MaxControlAngle;
		//}

		return Location;
	}

	void FSimpleThrustSim::Simulate(float DeltaTime)
	{
		ThrustDirection = Setup().Axis;

		//if (Setup().Type != EThrustType::HelicopterRotor)
		//{
		//	FRotator SteeringRotator(Pitch, Yaw, Roll);
		//	ThrustDirection = SteeringRotator.RotateVector(ThrustDirection);
		//}
		ThrustForce = ThrustDirection * (ThrottlePosition * Setup().MaxThrustForce);
	}

} // namespace Chaos

#if VEHICLE_DEBUGGING_ENABLED
UE_ENABLE_OPTIMIZATION
#endif
