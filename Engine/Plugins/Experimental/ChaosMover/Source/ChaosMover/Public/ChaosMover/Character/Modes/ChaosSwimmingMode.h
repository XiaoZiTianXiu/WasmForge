// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ChaosMover/ChaosCompositeMovementMode.h"

#include "ChaosSwimmingMode.generated.h"

#define UE_API CHAOSMOVER_API

/**
 * Chaos character swimming mode.
 *
 * Inherits from UChaosCompositeMovementMode. Move generation is delegated to
 * UChaosCharacterSwimmingSource (set as MoveSource in the constructor) and physics
 * application to UChaosCharacterAirExecutor (set as MoveExecutor in the constructor).
 *
 * Swimming uses the same constraint profile as air: RadialForceLimit = 0 (no positional
 * driving), upright swing torque only.
 */
UCLASS(MinimalAPI, Blueprintable, BlueprintType, EditInlineNew, DefaultToInstanced)
class UChaosSwimmingMode : public UChaosCompositeMovementMode
{
	GENERATED_BODY()

public:
	UE_API UChaosSwimmingMode(const FObjectInitializer& ObjectInitializer);
};

#undef UE_API
