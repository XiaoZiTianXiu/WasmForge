// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "BlueprintMovementModifierLogic.h"
#include "MoverTestInstancedModifiers.h"
#include "UObject/Script.h"
#include "MoverTestBlueprintModifiers.generated.h"

/** Counts the Blueprint script exceptions raised on the game thread while it exists, such as a custom thunk rejecting its input. */
struct FScopedScriptExceptionCounter
{
	FScopedScriptExceptionCounter()
	{
		Handle = FBlueprintCoreDelegates::OnScriptException.AddLambda([this](const UObject*, const FFrame&, const FBlueprintExceptionInfo&)
			{
				++Count;
			});
	}

	~FScopedScriptExceptionCounter()
	{
		FBlueprintCoreDelegates::OnScriptException.Remove(Handle);
	}

	UE_NONCOPYABLE(FScopedScriptExceptionCounter);

	int32 Count = 0;

private:
	FDelegateHandle Handle;
};

/**
 * Stands in for a modifier written entirely in Blueprint. The test program can't compile Blueprints, so the events are implemented
 * natively and every event is routed through ScriptDispatchedEvents, which dispatches them through ProcessEvent the way a Blueprint
 * override is reached.
 *
 * Uses FTestVelocityModifierData: OnActivated doubles the activation's velocity through the data accessors, and GenerateMove
 * proposes that velocity.
 */
UCLASS()
class UTestBlueprintModifierLogic : public UBlueprintMovementModifierLogic
{
	GENERATED_BODY()

public:
	UTestBlueprintModifierLogic();

	using UBlueprintMovementModifierLogic::ReadActiveModifierData;
	using UBlueprintMovementModifierLogic::WriteActiveModifierData;

	void SetGameplayTags(const FGameplayTagContainer& InTags) { GameplayTags = InTags; }

	/** Event names in the order they ran. */
	mutable TArray<FName> Calls;

	/** The activation's StartSimTimeMs as read inside the last OnActivated. */
	double LastActivationStartSimTimeMs = -1.0;

	/** Whether reading the activation data as an unrelated data type was rejected inside the last OnActivated. */
	bool bWrongTypeReadRejected = false;

	/** When non-negative, Is Finished ends the activation after this many pre-movement events instead of using its duration. */
	int32 FinishAfterPreMovements = INDEX_NONE;

	int32 PreMovementCount = 0;

	/** Whether the step handle read the substep's FMoverDefaultSyncState inside the last On Pre Movement. */
	bool bStartingStateAvailableInPreMovement = false;

	/** FTestMoveInputs::WantsToTurnPct as the step handle read it inside the last On Pre Movement. Unset if the read failed. */
	TOptional<float> PreMovementInputTurnPct;

	/** Same as PreMovementInputTurnPct, inside the last Generate Move and On Post Movement. */
	mutable TOptional<float> GenerateMoveInputTurnPct;
	TOptional<float> PostMovementInputTurnPct;

	/** Whether the step handle refused writes inside the last On Pre Movement and Generate Move, which can't change the state. */
	bool bPreMovementWriteRejected = false;
	mutable bool bGenerateMoveWriteRejected = false;

	/** Whether the step handle refused to read extension data, which modifier events don't have, inside the last On Pre Movement. */
	bool bExtensionDataRejected = false;

	/** The handles the last On Pre Movement and On Post Movement received. */
	FMoverSimulationStepHandle LastPreMovementHandle;
	FMoverSimulationStepHandle LastPostMovementHandle;

	/** The velocity the step handle read inside the last On Post Movement: the state movement produced. */
	FVector LastPostMovementVelocity = FVector::ZeroVector;

	/** When set, On Post Movement writes this velocity into the produced FMoverDefaultSyncState through the step handle. */
	TOptional<FVector> PostMovementVelocityToWrite;

	/** Whether the last On Post Movement write succeeded. */
	bool bPostMovementWriteSucceeded = false;

	/** The reasons On Activated received, in order. */
	TArray<EMovementModifierActivationReason> ActivationReasons;

	/** The reasons On Deactivated received, in order. */
	TArray<EMovementModifierDeactivationReason> DeactivationReasons;

	/** When non-zero, Generate Move writes this priority into the activation's data, as Set Active Modifier Data does. */
	uint8 PriorityToWriteInGenerateMove = 0;

protected:
	virtual void K2_OnActivated_Implementation(const FMoverTimeStep& TimeStep, FMoverSimulationStepHandle StepHandle, EMovementModifierActivationReason Reason) override;
	virtual void K2_OnDeactivated_Implementation(const FMoverTimeStep& TimeStep, FMoverSimulationStepHandle StepHandle, EMovementModifierDeactivationReason Reason) override;
	virtual void K2_OnPreMovement_Implementation(const FMoverTimeStep& TimeStep, FMoverSimulationStepHandle StepHandle) override;
	virtual void K2_OnPostMovement_Implementation(const FMoverTimeStep& TimeStep, FMoverSimulationStepHandle StepHandle) override;
	virtual bool K2_IsFinished_Implementation(const FMoverTimeStep& TimeStep) const override;
	virtual bool K2_GenerateMove_Implementation(const FMoverTimeStep& TimeStep, FMoverSimulationStepHandle StepHandle, FProposedMove& OutProposedMove) const override;
};

/** A Blueprint-style modifier that implements no events, using the base data type. */
UCLASS()
class UTestEmptyBlueprintModifierLogic : public UBlueprintMovementModifierLogic
{
	GENERATED_BODY()
};

/**
 * Stands in for a Blueprint subclass of a native modifier logic, UTestVelocityModifier, that overrides On Activated, On Deactivated and Generate Move, the
 * same way UTestBlueprintModifierLogic stands in for a Blueprint. Generate Move calls the parent, then scales the proposed velocity.
 * On Deactivated always passes Finished to its parent, to show the parent uses the dispatch's own reason.
 */
UCLASS()
class UTestBlueprintVelocityChildModifierLogic : public UTestVelocityModifier
{
	GENERATED_BODY()

public:
	UTestBlueprintVelocityChildModifierLogic();

	/** Event names in the order they ran. */
	mutable TArray<FName> Calls;

	/** Whether On Activated calls its parent, which runs the native OnActivated. */
	bool bCallParentOnActivated = true;

	/** Applied to the velocity the parent Generate Move proposes. */
	double VelocityScale = 3.0;

protected:
	virtual void K2_OnActivated_Implementation(const FMoverTimeStep& TimeStep, FMoverSimulationStepHandle StepHandle, EMovementModifierActivationReason Reason) override;
	virtual void K2_OnDeactivated_Implementation(const FMoverTimeStep& TimeStep, FMoverSimulationStepHandle StepHandle, EMovementModifierDeactivationReason Reason) override;
	virtual bool K2_GenerateMove_Implementation(const FMoverTimeStep& TimeStep, FMoverSimulationStepHandle StepHandle, FProposedMove& OutProposedMove) const override;
};
