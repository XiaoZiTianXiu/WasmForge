// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ChaosMover/ChaosMoverSimulationBehavior.h"

/**
 * Built-in ChaosMover simulation behaviors registered by FChaosMoverModule::StartupModule.
 * Each behavior activates based on its own internal interface or input-struct check.
 * All are replaceable by name via UChaosMoverSubsystem::ReplaceBehavior.
 */

// ---------------------------------------------------------------------------
// FChaosCharacterDefaultInputBehavior
//
// Trigger: FCharacterDefaultInputs present in the input collection.
// Pre-sim: normalizes an invalid move type; consumes SuggestedMovementMode.
// ---------------------------------------------------------------------------

class FChaosCharacterDefaultInputBehavior : public IChaosMoverSimulationBehavior
{
public:
	virtual void PreSimTick(FChaosMoverPreSimContext& Context) override;
};

// ---------------------------------------------------------------------------
// FChaosMovementSettingsOverrideBehavior
//
// Trigger: FChaosMovementSettingsOverrides or FChaosMovementSettingsOverridesRemover
//          present in the input collection.
// Pre-sim: applies or clears per-mode max speed and acceleration overrides via
//          IChaosMotionParametersInterface.
// ---------------------------------------------------------------------------

class FChaosMovementSettingsOverrideBehavior : public IChaosMoverSimulationBehavior
{
public:
	virtual void PreSimTick(FChaosMoverPreSimContext& Context) override;
};

// ---------------------------------------------------------------------------
// FChaosCharacterFloorBehavior
//
// Trigger: IChaosCharacterFloorInterface on the mode or its executor.
// Pre-sim: UpdateCurrentFloor -- sweeps for the floor and updates the blackboard.
// Post-sim: ApplyGroundAndWaterResults -- writes floor/water results to output data
//           and sets the movement base on the sync state for ground modes.
// ---------------------------------------------------------------------------

class FChaosCharacterFloorBehavior : public IChaosMoverSimulationBehavior
{
public:
	virtual void PreSimTick(FChaosMoverPreSimContext& Context) override;
	virtual void PostSimTick(FChaosMoverPostSimContext& Context) override;
};

// ---------------------------------------------------------------------------
// FChaosCharacterConstraintBehavior
//
// Trigger: IChaosCharacterConstraintInterface on the mode or its executor.
// Post-sim: ConfigureCharacterGroundConstraint -- enables the constraint when
//           ShouldEnableConstraint returns true and applies settings and target deltas.
// ---------------------------------------------------------------------------

class FChaosCharacterConstraintBehavior : public IChaosMoverSimulationBehavior
{
public:
	virtual void PostSimTick(FChaosMoverPostSimContext& Context) override;
};

// ---------------------------------------------------------------------------
// FChaosKinematicActuationBehavior
//
// Trigger: IChaosKinematicActuationInterface on the mode or its executor.
// Post-sim: ensures the controlled particle is set kinematic and drives it to
//           the sync state transform via SetActuationTargetTransform.
//
// No methods are declared on IChaosKinematicActuationInterface because the behavior
// reads everything it needs from the post-sim context. The interface is a marker:
// "I want kinematic actuation to run for this mode."
// ---------------------------------------------------------------------------

class FChaosKinematicActuationBehavior : public IChaosMoverSimulationBehavior
{
public:
	virtual void PostSimTick(FChaosMoverPostSimContext& Context) override;
};
