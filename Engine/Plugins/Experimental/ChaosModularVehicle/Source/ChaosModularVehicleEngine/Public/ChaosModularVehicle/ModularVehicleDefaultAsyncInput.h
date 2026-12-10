// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "ChaosModularVehicle/ChaosSimModuleManagerAsyncCallback.h"
#include "CollisionQueryParams.h"

class UModularVehicleComponent;

struct FModularVehicleDefaultAsyncInput : public FModularVehicleAsyncInput
{
	mutable FCollisionQueryParams TraceParams;
	mutable FCollisionResponseContainer TraceCollisionResponse;

	FModularVehicleDefaultAsyncInput();

	virtual TUniquePtr<FModularVehicleAsyncOutput> Simulate(UWorld* World, const float DeltaSeconds, const float TotalSeconds, bool& bWakeOut, Chaos::FPBDRigidParticleHandle* RigidHandle) const override;
	virtual void ApplyDeferredForces() const override;

	void SetVehicle(UModularVehicleComponent* VehicleIn) { GCVehicle = VehicleIn; }
	UModularVehicleComponent* GetVehicle() { return GCVehicle; }

	private:

	UModularVehicleComponent* GCVehicle;
};