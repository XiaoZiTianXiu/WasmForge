// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MoverTestInstancedModifiers.h"
#include "DefaultMovementSet/InstantMovementEffects/VelocityEffects.h"
#include "MoverDataModelTypes.h"
#include "MoverSimulationTypes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MoverTestInstancedModifiers)

bool FTestSimpleModifierData::operator==(const FMovementModifierInstancedData& Other) const
{
	if (!FMovementModifierInstancedData::operator==(Other))
	{
		return false;
	}

	// The base comparison checked the script struct, so Other is of this type.
	const FTestSimpleModifierData& OtherData = static_cast<const FTestSimpleModifierData&>(Other);
	return PreMovementTickCount == OtherData.PreMovementTickCount;
}

void FTestSimpleModifierData::NetSerialize(FArchive& Ar)
{
	FMovementModifierInstancedData::NetSerialize(Ar);
	Ar << PreMovementTickCount;
}

UTestSimpleModifier::UTestSimpleModifier()
	: CallLog(MakeShared<FTestInstancedModifierCallLog>())
{
	SetInstancedDataType(FTestSimpleModifierData::StaticStruct());
}

void UTestSimpleModifier::OnRegistered(const FInstancedMovementModifierRegistrationParams& Params)
{
	++CallLog->RegisteredCount;
}

void UTestSimpleModifier::OnUnregistered(const FInstancedMovementModifierRegistrationParams& Params)
{
	++CallLog->UnregisteredCount;
}

void UTestSimpleModifier::OnActivated(const FInstancedMovementModifierActivatedParams& Params)
{
	++CallLog->ActivationCount;
	CallLog->LastActivationOutputModifierCount = Params.SyncState.InstancedMovementModifiers.GetActiveModifiers().Num();
	CallLog->LastActivationStartingModifierCount = Params.StartingState.SyncState.InstancedMovementModifiers.GetActiveModifiers().Num();
	CallLog->LastActivationStartSimTimeMs = AccessExecutionData<FTestSimpleModifierData>().StartSimTimeMs;
}

void UTestSimpleModifier::OnDeactivated(const FInstancedMovementModifierDeactivatedParams& Params)
{
	++CallLog->DeactivationCount;
	CallLog->LastDeactivationOutputModifierCount = Params.SyncState.InstancedMovementModifiers.GetActiveModifiers().Num();
}

void UTestSimpleModifier::OnPreMovement(const FInstancedMovementModifierPreMovementParams& Params)
{
	FTestSimpleModifierData& Data = AccessExecutionData<FTestSimpleModifierData>();
	++Data.PreMovementTickCount;

	++CallLog->PreMovementCount;
	CallLog->PreMovementServerFrames.Add(Params.TimeStep.ServerFrame);
	if (Params.SimContext.Simulation != nullptr)
	{
		++CallLog->ContextSimulationCallCount;
	}
}

void UTestSimpleModifier::OnPostMovement(const FInstancedMovementModifierPostMovementParams& Params)
{
	++CallLog->PostMovementCount;
}

void UTestSimpleModifier::GetGameplayTags(const FMovementModifierInstancedData& InstanceData, FGameplayTagContainer& InOutTags) const
{
	// Binding validated the data type, so InstanceData is of this logic's type.
	const FTestSimpleModifierData& Data = static_cast<const FTestSimpleModifierData&>(InstanceData);
	if (Data.GrantedTag.IsValid())
	{
		InOutTags.AddTag(Data.GrantedTag);
	}
}

bool FTestSpeedModifierData::operator==(const FMovementModifierInstancedData& Other) const
{
	// The base comparison checked the script struct, so Other is of this type.
	return FMovementModifierInstancedData::operator==(Other)
		&& MaxSpeedBonus == static_cast<const FTestSpeedModifierData&>(Other).MaxSpeedBonus;
}

void FTestSpeedModifierData::NetSerialize(FArchive& Ar)
{
	FMovementModifierInstancedData::NetSerialize(Ar);
	Ar << MaxSpeedBonus;
}

UTestSpeedModifier::UTestSpeedModifier()
{
	SetInstancedDataType(FTestSpeedModifierData::StaticStruct());
}

float UTestSpeedModifier::SumMaxSpeedBonus(const FMovementModifierInstanceGroup& Modifiers)
{
	float TotalBonus = 0.0f;
	for (const TSharedPtr<FMovementModifierInstance>& Modifier : Modifiers.GetActiveModifiers())
	{
		const UClass* LogicClass = Modifier.IsValid() ? Modifier->GetLogicClass() : nullptr;
		if (LogicClass && LogicClass->IsChildOf(UTestSpeedModifier::StaticClass()) && Modifier->HasValidLogicAndData())
		{
			TotalBonus += static_cast<const FTestSpeedModifierData*>(Modifier->GetData())->MaxSpeedBonus;
		}
	}

	return TotalBonus;
}

bool FTestVelocityModifierData::operator==(const FMovementModifierInstancedData& Other) const
{
	if (!FMovementModifierInstancedData::operator==(Other))
	{
		return false;
	}

	// The base comparison checked the script struct, so Other is of this type.
	const FTestVelocityModifierData& OtherData = static_cast<const FTestVelocityModifierData&>(Other);
	return Velocity == OtherData.Velocity
		&& MixMode == OtherData.MixMode
		&& Priority == OtherData.Priority
		&& NativeActivationCount == OtherData.NativeActivationCount;
}

void FTestVelocityModifierData::NetSerialize(FArchive& Ar)
{
	FMovementModifierInstancedData::NetSerialize(Ar);
	Ar << Velocity;
	Ar << MixMode;
	Ar << Priority;
	Ar << NativeActivationCount;
}

UTestVelocityModifier::UTestVelocityModifier()
{
	SetInstancedDataType(FTestVelocityModifierData::StaticStruct());
}

void UTestVelocityModifier::OnActivated(const FInstancedMovementModifierActivatedParams& Params)
{
	++AccessExecutionData<FTestVelocityModifierData>().NativeActivationCount;
	NativeActivationReasons.Add(Params.Reason);
}

void UTestVelocityModifier::OnDeactivated(const FInstancedMovementModifierDeactivatedParams& Params)
{
	NativeDeactivationReasons.Add(Params.Reason);
}

bool UTestVelocityModifier::GenerateMove(const FInstancedMovementModifierGenerateMoveParams& Params, FProposedMove& OutProposedMove) const
{
	const FTestVelocityModifierData& Data = AccessExecutionData<FTestVelocityModifierData>();
	OutProposedMove.MixMode = Data.MixMode;
	OutProposedMove.LinearVelocity = Data.Velocity;
	return true;
}

uint8 UTestVelocityModifier::GetMovePriority() const
{
	return AccessExecutionData<FTestVelocityModifierData>().Priority;
}

UTestScaledVelocityModifier::UTestScaledVelocityModifier()
{
	SetInstancedDataType(FTestScaledVelocityModifierData::StaticStruct());
}

bool UTestScaledVelocityModifier::GenerateMove(const FInstancedMovementModifierGenerateMoveParams& Params, FProposedMove& OutProposedMove) const
{
	if (!Super::GenerateMove(Params, OutProposedMove))
	{
		return false;
	}

	OutProposedMove.LinearVelocity *= AccessExecutionData<FTestScaledVelocityModifierData>().Scale;
	return true;
}

bool FTestStartingVelocityModifierData::operator==(const FMovementModifierInstancedData& Other) const
{
	if (!FMovementModifierInstancedData::operator==(Other))
	{
		return false;
	}

	// The base comparison checked the script struct, so Other is of this type.
	const FTestStartingVelocityModifierData& OtherData = static_cast<const FTestStartingVelocityModifierData&>(Other);
	return bProposeStartingVelocity == OtherData.bProposeStartingVelocity
		&& bSetVelocityOnDeactivation == OtherData.bSetVelocityOnDeactivation
		&& bSetVelocityOnPostMovement == OtherData.bSetVelocityOnPostMovement
		&& FinishVelocity == OtherData.FinishVelocity;
}

UTestStartingVelocityModifier::UTestStartingVelocityModifier()
{
	SetInstancedDataType(FTestStartingVelocityModifierData::StaticStruct());
}

void UTestStartingVelocityModifier::OnDeactivated(const FInstancedMovementModifierDeactivatedParams& Params)
{
	// State applied from outside the tick already includes what the deactivation did.
	if (AccessExecutionData<FTestStartingVelocityModifierData>().bSetVelocityOnDeactivation
		&& Params.Reason != EMovementModifierDeactivationReason::StateApplied)
	{
		QueueFinishVelocityEffect(Params.SimContext, Params.TimeStep);
	}
}

void UTestStartingVelocityModifier::OnPostMovement(const FInstancedMovementModifierPostMovementParams& Params)
{
	if (AccessExecutionData<FTestStartingVelocityModifierData>().bSetVelocityOnPostMovement)
	{
		QueueFinishVelocityEffect(Params.SimContext, Params.TimeStep);
	}
}

void UTestStartingVelocityModifier::QueueFinishVelocityEffect(const FMoverSimContext& SimContext, const FMoverTimeStep& TimeStep) const
{
	if (SimContext.Simulation)
	{
		TSharedPtr<FMovementModifierFinishVelocityEffect> Effect = MakeShared<FMovementModifierFinishVelocityEffect>();
		Effect->Settings.FinishVelocityMode = EMovementModifierFinishVelocityMode::SetVelocity;
		Effect->Settings.SetVelocity = AccessExecutionData<FTestStartingVelocityModifierData>().FinishVelocity;
		SimContext.Simulation->QueueInstantMovementEffect_Internal(TimeStep, Effect);
	}
}

bool UTestStartingVelocityModifier::GenerateMove(const FInstancedMovementModifierGenerateMoveParams& Params, FProposedMove& OutProposedMove) const
{
	const FMoverDefaultSyncState* SyncState = Params.StartingState.SyncState.SyncStateCollection.FindDataByType<FMoverDefaultSyncState>();
	if (!AccessExecutionData<FTestStartingVelocityModifierData>().bProposeStartingVelocity || !SyncState)
	{
		return false;
	}

	OutProposedMove.MixMode = EMoveMixMode::OverrideVelocity;
	OutProposedMove.LinearVelocity = SyncState->GetVelocity_WorldSpace();
	return true;
}
