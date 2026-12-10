// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MoverSimulation.h"

#include "UAFMoverHostRegistryTestTypes.generated.h"

// Simulation classes the host registry test registers factories for
UCLASS(Transient)
class UUAFMoverHostTestSimulationBase : public UMoverSimulation
{
	GENERATED_BODY()
};

UCLASS(Transient)
class UUAFMoverHostTestSimulationDerived : public UUAFMoverHostTestSimulationBase
{
	GENERATED_BODY()
};
