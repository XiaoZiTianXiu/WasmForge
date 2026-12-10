// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ChaosModularVehicle/ModularVehicleSocket.h"
#include "ChaosModularVehicle/ClusterUnionVehicleComponent.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ModularVehicleSocket)

FModularVehicleSocket::FModularVehicleSocket()
{
	RelativeLocation = FVector::ZeroVector;
	RelativeRotation = FRotator::ZeroRotator;
}

FVector FModularVehicleSocket::GetLocation(const class UClusterUnionVehicleComponent* Component) const
{
	if (ensure(Component))
	{
		const FTransform& LocalT = GetLocalTransform();
		FTransform ComponentT = Component->GetComponentTransform();
		return (LocalT * ComponentT).GetLocation();
	}
	return FVector(0.f);
}

FTransform FModularVehicleSocket::GetLocalTransform() const
{
	return FTransform(RelativeRotation, RelativeLocation);
}

FTransform FModularVehicleSocket::GetTransform(const class UClusterUnionVehicleComponent* Component) const
{
	if (Component)
	{
		const FTransform& LocalT = GetLocalTransform();
		FTransform ComponentT = Component->GetComponentTransform();
		return (LocalT * ComponentT);
	}
	return FTransform::Identity;
}

