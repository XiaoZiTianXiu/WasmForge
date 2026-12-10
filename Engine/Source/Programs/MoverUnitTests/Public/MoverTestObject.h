// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Object.h"
#include "MoverObjectInterface.h"
#include "MoverSimulationTypes.h"
#include "MovementMode.h"
#include "MoverSimulation.h"
#include "MoverTestObject.generated.h"

/**
 * Test UObject implementing IMoverObjectInterface and IMoverInputProducerInterface
 * for validating the Mover abstraction layer outside of Actor or Entity frameworks.
 * Stores local transform state and provides movement modes.
 */
UCLASS(BlueprintType)
class UMoverTestObject : public UObject, public IMoverObjectInterface, public IMoverInputProducerInterface
{
	GENERATED_BODY()

public:
	UMoverTestObject();
	virtual void BeginDestroy() override;

	// ── begin IMoverObjectInterface ───────────────────────────────
	virtual FVector GetLocation() const override { return Location; }
	virtual FRotator GetRotation() const override { return Rotation; }
	virtual FQuat GetQuat() const override { return Rotation.Quaternion(); }
	virtual FVector GetVelocity() const override { return Velocity; }
	virtual FVector GetAngularVelocity() const override { return AngularVelocity; }

	virtual void SetSimulation(UMoverSimulation& InSimulation) override { MoverSimulationPtr = &InSimulation; }

	virtual void OnStateUpdated(const FMoverSyncState& InSyncState, const FMoverAuxStateContext& InAuxState) override
	{
		LastSyncState = InSyncState;
		LastAuxState = InAuxState;
	}

	virtual void DispatchSimulationEvent(const FMoverSimulationEventData& EventData) override
	{
		if (const FMovementModeChangedEventData* ModeChangedEvent = EventData.CastTo<FMovementModeChangedEventData>())
		{
			ReceivedPreviousModeNames.Add(ModeChangedEvent->PreviousModeName);
			ReceivedNewModeNames.Add(ModeChangedEvent->NewModeName);
		}
	}

	virtual void QueueModeChange(const FModeChangeParams& InModeChangeParams) override
	{
		if (UMoverSimulation* Sim = MoverSimulationPtr.Get())
		{
			Sim->QueueNextMode(InModeChangeParams);
		}
	}

	virtual FMovementModifierHandle QueueModifier(const FQueueModifierParams& QueueModifierParams) override
	{
		if (UMoverSimulation* Sim = MoverSimulationPtr.Get())
		{
			return Sim->QueueMovementModifier(QueueModifierParams.Modifier);
		}

		return FMovementModifierHandle(MODIFIER_INVALID_HANDLE);
	}

	virtual void CancelModifier(FMovementModifierHandle ModifierHandle) override
	{
		if (UMoverSimulation* Sim = MoverSimulationPtr.Get())
		{
			Sim->CancelModifierFromHandle(ModifierHandle);
		}
	}

	virtual void QueueInstantMovementEffect(const FQueueInstantMovementEffectParams& Params) override
	{
		if (UMoverSimulation* Sim = MoverSimulationPtr.Get())
		{
			FScheduledInstantMovementEffect ScheduledEffect;
			ScheduledEffect.SchedulingInfo.bIsFixedDt = true;
			ScheduledEffect.SchedulingInfo.ServerExecutionTime.FrameCount = 0;
			ScheduledEffect.Effect = Params.Effect;
			Sim->QueueInstantMovementEffect(ScheduledEffect);
		}
	}
	virtual void QueueLayeredMove(const FQueueLayeredMoveParams& Params) override
	{
		if (UMoverSimulation* Sim = MoverSimulationPtr.Get())
		{
			FScheduledLayeredMove ScheduledMove;
			ScheduledMove.SchedulingInfo.bIsFixedDt = true;
			ScheduledMove.SchedulingInfo.ServerExecutionTime.FrameCount = 0;
			ScheduledMove.Move = Params.Move;
			Sim->QueueLayeredMove(ScheduledMove);
		}
	}

	virtual FMoverInstanceHandle QueueInstancedMovementModifier(const FQueueInstancedMovementModifierParams& Params) override
	{
		if (UMoverSimulation* Sim = MoverSimulationPtr.Get())
		{
			return Sim->QueueInstancedMovementModifier(Params);
		}

		return FMoverInstanceHandle();
	}

	virtual void CancelInstancedMovementModifier(const FMoverInstanceHandle& Handle) override
	{
		if (UMoverSimulation* Sim = MoverSimulationPtr.Get())
		{
			Sim->CancelInstancedMovementModifier(Handle);
		}
	}

	// ── end IMoverObjectInterface ───────────────────────────────


	/** Movement-input scaling factor, range [-1, 1]. Set before each tick. */
	float WantsToMovePct = 0.0f;

	/** Turn-input scaling factor, range [-1, 1]. Set before each tick. */
	float WantsToTurnPct = 0.0f;

	/** When set, input includes FCharacterDefaultInputs with the jump just pressed. Set before each tick. */
	bool bWantsToJump = false;

	// ── IMoverInputProducerInterface ────────────────────────
	virtual void ProduceInput_Implementation(int32 SimTimeMs, FMoverInputCmdContext& InputCmdResult);
	// -- Test Helpers (convenience wrappers, not part of IMoverObjectInterface) --------
	void SetLocation(const FVector& InLocation) { Location = InLocation; }
	void SetRotation(const FRotator& InRotation) { Rotation = InRotation; }
	void SetVelocity(const FVector& InVelocity) { Velocity = InVelocity; }
	void SetAngularVelocity(const FVector& InAngularVelocityDegrees) { AngularVelocity = InAngularVelocityDegrees; }
	UMoverSimulation* GetSimulation() const { return MoverSimulationPtr.Get(); }

	/** Registered movement modes for this test object */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Instanced, Category = "Mover|Test", meta = (FullyExpand = true))
	TMap<FName, TObjectPtr<UBaseMovementMode>> MovementModes;

	/** Transitions evaluated regardless of the active mode, after the mode's own transitions. Mirrors UMoverComponent::Transitions. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Instanced, Category = "Mover|Test")
	TArray<TObjectPtr<UBaseMovementModeTransition>> Transitions;

	/** Most recently reported sync state from the simulation tick */
	UPROPERTY(Transient)
	FMoverSyncState LastSyncState;

	/** Most recently reported aux state from the simulation tick */
	UPROPERTY(Transient)
	FMoverAuxStateContext LastAuxState;

	/** Movement-mode change events dispatched by the simulation. */
	TArray<FName> ReceivedPreviousModeNames;
	TArray<FName> ReceivedNewModeNames;

private:
	/** Weak back-pointer to the simulation, set via SetSimulation. */
	TWeakObjectPtr<UMoverSimulation> MoverSimulationPtr;

	FVector Location = FVector::ZeroVector;
	FRotator Rotation = FRotator::ZeroRotator;
	FVector Velocity = FVector::ZeroVector;
	FVector AngularVelocity = FVector::ZeroVector;
};

