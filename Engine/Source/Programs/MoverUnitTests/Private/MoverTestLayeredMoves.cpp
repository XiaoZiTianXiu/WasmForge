// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MoverTestLayeredMoves.h"
#include "MoverSimulationTypes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MoverTestLayeredMoves)

FTestContextAwareLayeredMove::FTestContextAwareLayeredMove()
	: CallLog(MakeShared<FTestLayeredMoveCallLog>())
{
	DurationMs = -1.0f;
	MixMode = EMoveMixMode::AdditiveVelocity;
}

FTestLegacyLayeredMove::FTestLegacyLayeredMove()
	: CallLog(MakeShared<FTestLayeredMoveCallLog>())
{
	DurationMs = -1.0f;
	MixMode = EMoveMixMode::AdditiveVelocity;
}

void FTestContextAwareLayeredMove::OnActivated(const FLayeredMoveOnActivatedParams& Params)
{
	++CallLog->ActivationCallCount;
	CallLog->LastActivationTimeMs = static_cast<int32>(Params.SimTime.TimeMs);
}

void FTestContextAwareLayeredMove::OnDeactivated(const FLayeredMoveOnDeactivatedParams& Params)
{
	++CallLog->DeactivationCallCount;
	CallLog->LastDeactivationTimeMs = Params.SimTime.TimeMs;
}

bool FTestContextAwareLayeredMove::GenerateMove(const FLayeredMoveGenerateMoveParams& Params, FProposedMove& OutProposedMove)
{
	++CallLog->GenerateMoveCallCount;
	CallLog->GenerateServerFrames.Add(Params.TimeStep.ServerFrame);
	OutProposedMove.LinearVelocity = FVector(10.0f, 0.0f, 0.0f);
	return true;
}

FLayeredMoveBase* FTestContextAwareLayeredMove::Clone() const
{
	return new FTestContextAwareLayeredMove(*this);
}

PRAGMA_DISABLE_DEPRECATION_WARNINGS

void FTestLegacyLayeredMove::OnStart(const UMoverComponent* MoverComp, UMoverBlackboard* SimBlackboard)
{
	++CallLog->ActivationCallCount;
}

void FTestLegacyLayeredMove::OnEnd(const UMoverComponent* MoverComp, UMoverBlackboard* SimBlackboard, double CurrentSimTimeMs)
{
	++CallLog->DeactivationCallCount;
	CallLog->LastDeactivationTimeMs = CurrentSimTimeMs;
}

bool FTestLegacyLayeredMove::GenerateMove(const FMoverTickStartData& StartState, const FMoverTimeStep& TimeStep, const UMoverComponent* MoverComp, UMoverBlackboard* SimBlackboard, FProposedMove& OutProposedMove)
{
	++CallLog->GenerateMoveCallCount;
	OutProposedMove.LinearVelocity = FVector(5.0f, 0.0f, 0.0f);
	return true;
}

PRAGMA_ENABLE_DEPRECATION_WARNINGS

FLayeredMoveBase* FTestLegacyLayeredMove::Clone() const
{
	return new FTestLegacyLayeredMove(*this);
}

UTestTypedLayeredMoveLogic::UTestTypedLayeredMoveLogic()
{
	InstancedDataStructType = FTestTypedLayeredMoveData::StaticStruct();
}

void UTestLayeredMoveLogic::OnStart_Implementation(const FMoverTimeStep& TimeStep, UMoverBlackboard* SimBlackboard)
{
	++StartCallCount;
}

bool UTestLayeredMoveLogic::GenerateMove_Implementation(const FMoverTimeStep& TimeStep, UMoverBlackboard* SimBlackboard, const FMoverTickStartData& StartState, FProposedMove& OutProposedMove)
{
	++GenerateMoveCallCount;
	OutProposedMove.LinearVelocity = FVector(20.0f, 0.0f, 0.0f);
	return true;
}
