// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class UChaosMovementMode;
struct FChaosMoverPreSimContext;
struct FChaosMoverPostSimContext;

/**
 * Interface for a simulation behavior that activates based on its own internal checks.
 *
 * Implementations are registered with UChaosMoverSubsystem at module startup and are
 * called unconditionally each frame from UChaosMoverSimulation::OnPreSimulationTick and
 * OnPostSimulationTick. Each behavior is responsible for checking whether it should do
 * work (e.g. interface presence, input struct presence) at the top of its PreSimTick /
 * PostSimTick and returning early if the check fails.
 */
class IChaosMoverSimulationBehavior
{
public:
	virtual ~IChaosMoverSimulationBehavior() = default;

	virtual void PreSimTick(FChaosMoverPreSimContext& Context) {}

	virtual void PostSimTick(FChaosMoverPostSimContext& Context) {}
};

struct FChaosMoverBehaviorEntry
{
	FName                                     Name;
	TSharedRef<IChaosMoverSimulationBehavior> Behavior;
};
