// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MoverTestBlueprintModifiers.h"
#include "MoveLibrary/MovementUtilsTypes.h"
#include "MoverDataModelTypes.h"
#include "MoverSimulationExtensionLibrary.h"
#include "MoverTestInstancedModifiers.h"
#include "MoverTestTypes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MoverTestBlueprintModifiers)

namespace UE::Mover::Test::Private
{
	// Reads FTestMoveInputs::WantsToTurnPct through the step handle, as Get StepHandle Input Data does.
	static TOptional<float> ReadTurnInput(FMoverSimulationStepHandle StepHandle)
	{
		FTestMoveInputs MoveInputs;
		if (UMoverSimulationExtensionLibrary::CopyDataFromStep(StepHandle, EMoverSimulationStepData::InputCmd, FTestMoveInputs::StaticStruct(), &MoveInputs))
		{
			return MoveInputs.WantsToTurnPct;
		}
		return {};
	}

	// Tries to write the step's FMoverDefaultSyncState back unchanged, as Set StepHandle Sync State Data does. Returns true if the
	// handle refused the write.
	static bool IsSyncStateWriteRejected(FMoverSimulationStepHandle StepHandle)
	{
		FMoverDefaultSyncState SyncState;
		return UMoverSimulationExtensionLibrary::CopyDataFromStep(StepHandle, EMoverSimulationStepData::SyncState, FMoverDefaultSyncState::StaticStruct(), &SyncState)
			&& !UMoverSimulationExtensionLibrary::CopyDataToStep(StepHandle, EMoverSimulationStepData::SyncState, FMoverDefaultSyncState::StaticStruct(), &SyncState);
	}
}

UTestBlueprintModifierLogic::UTestBlueprintModifierLogic()
{
	SetInstancedDataType(FTestVelocityModifierData::StaticStruct());
	ScriptDispatchedEvents = EMovementModifierScriptEvents::All;
}

void UTestBlueprintModifierLogic::K2_OnActivated_Implementation(const FMoverTimeStep& TimeStep, FMoverSimulationStepHandle StepHandle, EMovementModifierActivationReason Reason)
{
	Calls.Add(TEXT("Activated"));
	ActivationReasons.Add(Reason);

	FTestSimpleModifierData WrongTypeData;
	bWrongTypeReadRejected = !ReadActiveModifierData(FTestSimpleModifierData::StaticStruct(), &WrongTypeData);

	FTestVelocityModifierData Data;
	if (ReadActiveModifierData(FTestVelocityModifierData::StaticStruct(), &Data))
	{
		LastActivationStartSimTimeMs = Data.StartSimTimeMs;

		// The write must keep the activation's start time, whatever the written copy holds.
		Data.Velocity *= 2.0;
		Data.StartSimTimeMs = -1.0;
		WriteActiveModifierData(FTestVelocityModifierData::StaticStruct(), &Data);
	}
}

void UTestBlueprintModifierLogic::K2_OnDeactivated_Implementation(const FMoverTimeStep& TimeStep, FMoverSimulationStepHandle StepHandle, EMovementModifierDeactivationReason Reason)
{
	Calls.Add(TEXT("Deactivated"));
	DeactivationReasons.Add(Reason);
}

void UTestBlueprintModifierLogic::K2_OnPreMovement_Implementation(const FMoverTimeStep& TimeStep, FMoverSimulationStepHandle StepHandle)
{
	using namespace UE::Mover::Test::Private;

	Calls.Add(TEXT("PreMovement"));
	++PreMovementCount;
	LastPreMovementHandle = StepHandle;

	FMoverDefaultSyncState SyncState;
	bStartingStateAvailableInPreMovement = UMoverSimulationExtensionLibrary::CopyDataFromStep(StepHandle, EMoverSimulationStepData::SyncState, FMoverDefaultSyncState::StaticStruct(), &SyncState);
	PreMovementInputTurnPct = ReadTurnInput(StepHandle);
	bPreMovementWriteRejected = IsSyncStateWriteRejected(StepHandle);

	FMoverDefaultSyncState ExtensionData;
	bExtensionDataRejected = !UMoverSimulationExtensionLibrary::CopyDataFromStep(StepHandle, EMoverSimulationStepData::ExtensionData, FMoverDefaultSyncState::StaticStruct(), &ExtensionData);
}

void UTestBlueprintModifierLogic::K2_OnPostMovement_Implementation(const FMoverTimeStep& TimeStep, FMoverSimulationStepHandle StepHandle)
{
	Calls.Add(TEXT("PostMovement"));
	LastPostMovementHandle = StepHandle;
	PostMovementInputTurnPct = UE::Mover::Test::Private::ReadTurnInput(StepHandle);

	FMoverDefaultSyncState SyncState;
	if (!UMoverSimulationExtensionLibrary::CopyDataFromStep(StepHandle, EMoverSimulationStepData::SyncState, FMoverDefaultSyncState::StaticStruct(), &SyncState))
	{
		return;
	}

	LastPostMovementVelocity = SyncState.GetVelocity_WorldSpace();

	if (PostMovementVelocityToWrite.IsSet())
	{
		SyncState.SetTransforms_WorldSpace(SyncState.GetLocation_WorldSpace(), SyncState.GetOrientation_WorldSpace(), PostMovementVelocityToWrite.GetValue(),
			SyncState.GetAngularVelocityDegrees_WorldSpace(), SyncState.GetMovementBase(), SyncState.GetMovementBaseBoneName());
		bPostMovementWriteSucceeded = UMoverSimulationExtensionLibrary::CopyDataToStep(StepHandle, EMoverSimulationStepData::SyncState, FMoverDefaultSyncState::StaticStruct(), &SyncState);
	}
}

bool UTestBlueprintModifierLogic::K2_IsFinished_Implementation(const FMoverTimeStep& TimeStep) const
{
	if (FinishAfterPreMovements >= 0)
	{
		return PreMovementCount >= FinishAfterPreMovements;
	}

	return Super::K2_IsFinished_Implementation(TimeStep);
}

bool UTestBlueprintModifierLogic::K2_GenerateMove_Implementation(const FMoverTimeStep& TimeStep, FMoverSimulationStepHandle StepHandle, FProposedMove& OutProposedMove) const
{
	Calls.Add(TEXT("GenerateMove"));
	GenerateMoveInputTurnPct = UE::Mover::Test::Private::ReadTurnInput(StepHandle);
	bGenerateMoveWriteRejected = UE::Mover::Test::Private::IsSyncStateWriteRejected(StepHandle);

	FTestVelocityModifierData Data;
	if (!ReadActiveModifierData(FTestVelocityModifierData::StaticStruct(), &Data))
	{
		return false;
	}

	if (PriorityToWriteInGenerateMove != 0)
	{
		// A value derived from inputs rather than accumulated, so a re-run of a refunded substep writes the same thing.
		Data.Priority = PriorityToWriteInGenerateMove;
		WriteActiveModifierData(FTestVelocityModifierData::StaticStruct(), &Data);
	}

	OutProposedMove.LinearVelocity = Data.Velocity;
	OutProposedMove.MixMode = Data.MixMode;
	return true;
}

UTestBlueprintVelocityChildModifierLogic::UTestBlueprintVelocityChildModifierLogic()
{
	ScriptDispatchedEvents = EMovementModifierScriptEvents::OnActivated | EMovementModifierScriptEvents::OnDeactivated | EMovementModifierScriptEvents::GenerateMove;
}

void UTestBlueprintVelocityChildModifierLogic::K2_OnActivated_Implementation(const FMoverTimeStep& TimeStep, FMoverSimulationStepHandle StepHandle, EMovementModifierActivationReason Reason)
{
	Calls.Add(TEXT("Activated"));

	if (bCallParentOnActivated)
	{
		// Always Started, so a test can tell that the native OnActivated receives the dispatch's reason instead.
		Super::K2_OnActivated_Implementation(TimeStep, StepHandle, EMovementModifierActivationReason::Started);
	}
}

void UTestBlueprintVelocityChildModifierLogic::K2_OnDeactivated_Implementation(const FMoverTimeStep& TimeStep, FMoverSimulationStepHandle StepHandle, EMovementModifierDeactivationReason Reason)
{
	Calls.Add(TEXT("Deactivated"));
	Super::K2_OnDeactivated_Implementation(TimeStep, StepHandle, EMovementModifierDeactivationReason::Finished);
}

bool UTestBlueprintVelocityChildModifierLogic::K2_GenerateMove_Implementation(const FMoverTimeStep& TimeStep, FMoverSimulationStepHandle StepHandle, FProposedMove& OutProposedMove) const
{
	Calls.Add(TEXT("GenerateMove"));

	if (!Super::K2_GenerateMove_Implementation(TimeStep, StepHandle, OutProposedMove))
	{
		return false;
	}

	OutProposedMove.LinearVelocity *= VelocityScale;
	return true;
}
