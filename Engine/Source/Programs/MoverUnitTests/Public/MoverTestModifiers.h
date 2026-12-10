// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MovementModifier.h"
#include "MoverTestModifiers.generated.h"

/**
 * Records modifier callback activity for test assertions.
 * Held by shared pointer so the counts remain observable after the state machine deep-copies a
 * modifier into the sync state's modifier group. @see CopyModifierArray
 */
struct FTestModifierCallLog
{
	int32 PreMovementCallCount = 0;
	int32 ContextSimulationCallCount = 0;
	int32 LastServerFrame = INDEX_NONE;
	TArray<int32> ServerFrames;
	TArray<float> StepMilliseconds;
	int32 ActivationCallCount = 0;
	int32 DeactivationCallCount = 0;
	int32 PostMovementCallCount = 0;
	int32 PostContextSimulationCallCount = 0;
	TArray<int32> PostServerFrames;
	TArray<float> PostStepMilliseconds;
};

/**
 * Test modifier to exercise movement modifier test callbacks from the movement simulation state machine
 */
USTRUCT()
struct FTestContextAwareModifier : public FMovementModifierBase
{
	GENERATED_BODY()

	FTestContextAwareModifier();

	virtual void OnActivated(const FMovementModifierActivatedParams& Params) override;
	virtual void OnDeactivated(const FMovementModifierDeactivatedParams& Params) override;
	virtual void OnPreMovement(const FMovementModifierPreMovementParams& Params) override;
	virtual void OnPostMovement(const FMovementModifierPostMovementParams& Params) override;
	virtual FMovementModifierBase* Clone() const override;
	virtual UScriptStruct* GetScriptStruct() const override { return StaticStruct(); }

	TSharedPtr<FTestModifierCallLog> CallLog;
};

/**
 * Test modifier that overrides only the deprecated callbacks, standing in for modifiers written before the
 * params overloads existed. It is reached solely through the base implementations' forwarding, so it is what
 * guards that compatibility path. Deliberately does NOT override the params overloads: doing so would replace
 * the forwarding defaults and leave the legacy path untested.
 */
USTRUCT()
struct FTestLegacyModifier : public FMovementModifierBase
{
	GENERATED_BODY()

	FTestLegacyModifier();

	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	virtual void OnStart(UMoverComponent* MoverComp, const FMoverTimeStep& TimeStep, const FMoverSyncState& SyncState, const FMoverAuxStateContext& AuxState) override;
	virtual void OnEnd(UMoverComponent* MoverComp, const FMoverTimeStep& TimeStep, const FMoverSyncState& SyncState, const FMoverAuxStateContext& AuxState) override;
	virtual void OnPreMovement(UMoverComponent* MoverComp, const FMoverTimeStep& TimeStep) override;
	virtual void OnPostMovement(UMoverComponent* MoverComp, const FMoverTimeStep& TimeStep, const FMoverSyncState& SyncState, const FMoverAuxStateContext& AuxState) override;
	PRAGMA_ENABLE_DEPRECATION_WARNINGS

	virtual FMovementModifierBase* Clone() const override;
	virtual UScriptStruct* GetScriptStruct() const override { return StaticStruct(); }

	TSharedPtr<FTestModifierCallLog> CallLog;
};
