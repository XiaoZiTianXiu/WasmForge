// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/NonNullPointer.h"

struct FChaosMoverPreSimContext;
struct FChaosMoverPostSimContext;
class IChaosMotionParametersInterface;
class IChaosCharacterFloorInterface;
class IChaosCharacterOrientationInterface;
class IChaosCharacterConstraintInterface;
class UChaosMoveExecutorBase;

namespace UE::ChaosMover
{
	/**
	 * Runs the character floor sweep and stores the result in the blackboard.
	 * Skipped unless bEnablePreSimGroundCheck is set or this is the first frame of
	 * resimulation (the blackboard is invalidated on rollback so the result must refresh).
	 * The sweep radius is derived from the interface: non-zero GetFloorQueryRadius() is
	 * used directly (air executors); zero falls back to GetGroundQueryRadius() capped to
	 * the capsule inner radius (walking executors).
	 */
	void UpdateCurrentFloor(FChaosMoverPreSimContext& Context, IChaosCharacterFloorInterface& FloorInterface);

	/**
	 * Reconciles particle velocity with game-side sync state. Drives the particle from the
	 * sync state in normal simulation; reads back from the particle for non-resim sim proxies.
	 * OrientationInterface may be null -- null means "no upright opinion": linear velocity
	 * is still applied, angular velocity is left to physics and reflected back into sync state.
	 */
	void ReconcileParticleVelocity(FChaosMoverPostSimContext& Context, IChaosCharacterOrientationInterface* OrientationInterface);

	/**
	 * Propagates floor and water sensing results into output data and assigns the movement
	 * base on the sync state when in a ground mode with a blocking floor hit.
	 * No-ops if FloorInterface is null.
	 */
	void ApplyGroundAndWaterResults(FChaosMoverPostSimContext& Context, IChaosCharacterFloorInterface* FloorInterface);

	/**
	 * Configures the character ground constraint for the next physics tick, using the sync
	 * state and floor result to compute target position and facing deltas.
	 * No-ops if ConstraintInterface is null or ShouldEnableConstraint returns false.
	 */
	void ConfigureCharacterGroundConstraint(
		FChaosMoverPostSimContext& Context,
		IChaosCharacterConstraintInterface* ConstraintInterface);

	/**
	 * Returns height from the character geometry's origin to the floor, and capsule radius, if valid geometry is available.
	 * If no valid geometry is found, the values will be left untouched.
	 * Note: supports capsules only! Changes will be needed in the future to support other geometry.
	*/
	void GetBodyCapsuleDimensions(const TNonNullPtr<UChaosMoveExecutorBase> Executor, float& InOutGroundToOriginHeight, float& InOutRadius);
}
