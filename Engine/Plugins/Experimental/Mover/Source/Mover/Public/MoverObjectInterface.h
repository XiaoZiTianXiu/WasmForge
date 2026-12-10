// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Interface.h"
#include "Math/Vector.h"
#include "Math/Rotator.h"
#include "Math/Quat.h"
#include "MovementModifier.h"
#include "MoverTypes.h"
#include "MoverObjectInterface.generated.h"

struct FMoverSyncState;
struct FMoverAuxStateContext;
struct FModeChangeParams;
struct FQueueModifierParams;
struct FQueueInstantMovementEffectParams;
struct FQueueLayeredMoveParams;
struct FQueueInstancedMovementModifierParams;
struct FMoverSimulationEventData;

class UBaseMovementMode;
class UMoverSimulation;

/**
 * MoverObjectInterface: abstraction over the object that Mover operates on.
 * Both Actor-based (UMoverComponent) and Entity-based (verse::component) Mover
 * objects implement this interface, allowing core systems to work with either model.
 */
UINTERFACE(MinimalAPI)
class UMoverObjectInterface : public UInterface
{
	GENERATED_BODY()
};

class IMoverObjectInterface
{
	GENERATED_BODY()

public:
	// ── Spatial state queries ───────────────────────────────────

	virtual FVector  GetLocation() const { return FVector::ZeroVector; }
	virtual FQuat    GetQuat() const { return FQuat::Identity; }
	virtual FRotator GetRotation() const { return GetQuat().Rotator(); }
	virtual FVector  GetVelocity() const { return FVector::ZeroVector; }
	/** World-space angular velocity in degrees per second as a rotation vector: the direction is the rotation axis and the magnitude is the rate. */
	virtual FVector  GetAngularVelocity() const { return FVector::ZeroVector; }


	// ── Lifecycle ──────────────────────────────────────────
	virtual void SetSimulation(UMoverSimulation& InSimulation) { }

	/** Called by the simulation/system when a new sync state and aux state are produced. */
	virtual void OnStateUpdated(const FMoverSyncState& SyncState, const FMoverAuxStateContext& AuxState) { }

	/** Called by the simulation/system when a simulation event is ready for object-side dispatch. */
	virtual void DispatchSimulationEvent(const FMoverSimulationEventData& EventData) { }

	// ── Movement Changes ──────────────────────────────────────

	/** Queue a movement mode change. The mode will switch at the next simulation tick boundary. */
	virtual void QueueModeChange(const FModeChangeParams& ModeChangeParams) { }

	/** Queue a movement modifier to activate on the next simulation tick. Returns a handle that can be used to reference it. */
	virtual FMovementModifierHandle QueueModifier(const FQueueModifierParams& QueueModifierParams) { return FMovementModifierHandle(MODIFIER_INVALID_HANDLE); }

	/** Cancel an active or queued movement modifier. If active, it will deactivate at the next opportunity. */
	virtual void CancelModifier(FMovementModifierHandle ModifierHandle) { }

	/** Queue an instant movement effect for the next simulation tick. */
	virtual void QueueInstantMovementEffect(const FQueueInstantMovementEffectParams& Params) {}

	/** Queue a layered move to activate on the next simulation tick. */
	virtual void QueueLayeredMove(const FQueueLayeredMoveParams& Params) {}

	/** Queue an instanced movement modifier activation for the next simulation tick. Returns an invalid handle if the request is rejected. */
	virtual FMoverInstanceHandle QueueInstancedMovementModifier(const FQueueInstancedMovementModifierParams& Params) { return FMoverInstanceHandle(); }

	/** Cancel a queued or active instanced movement modifier by its activation handle. If active, it deactivates at the next substep boundary. */
	virtual void CancelInstancedMovementModifier(const FMoverInstanceHandle& Handle) {}

	// ── Movement state queries ──────────────────────────────────

	/** Returns the movement mode registered under ModeName, or null if there isn't one. */ 
	virtual const UBaseMovementMode* FindMovementModeByName(FName ModeName) const { return nullptr; }

};
