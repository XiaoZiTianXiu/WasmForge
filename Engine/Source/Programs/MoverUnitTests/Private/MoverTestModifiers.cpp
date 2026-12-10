// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MoverTestModifiers.h"
#include "MoverSimulationTypes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MoverTestModifiers)

FTestContextAwareModifier::FTestContextAwareModifier()
	: CallLog(MakeShared<FTestModifierCallLog>())
{
}

FTestLegacyModifier::FTestLegacyModifier()
	: CallLog(MakeShared<FTestModifierCallLog>())
{
}

void FTestContextAwareModifier::OnActivated(const FMovementModifierActivatedParams& Params)
{
	++CallLog->ActivationCallCount;
}

void FTestContextAwareModifier::OnDeactivated(const FMovementModifierDeactivatedParams& Params)
{
	++CallLog->DeactivationCallCount;
}

void FTestContextAwareModifier::OnPreMovement(const FMovementModifierPreMovementParams& Params)
{
	++CallLog->PreMovementCallCount;
	CallLog->LastServerFrame = Params.TimeStep.ServerFrame;
	CallLog->ServerFrames.Add(Params.TimeStep.ServerFrame);
	CallLog->StepMilliseconds.Add(Params.TimeStep.StepMs);
	if (Params.SimContext.Simulation != nullptr)
	{
		++CallLog->ContextSimulationCallCount;
	}
}

void FTestContextAwareModifier::OnPostMovement(const FMovementModifierPostMovementParams& Params)
{
	++CallLog->PostMovementCallCount;
	CallLog->PostServerFrames.Add(Params.TimeStep.ServerFrame);
	CallLog->PostStepMilliseconds.Add(Params.TimeStep.StepMs);
	if (Params.SimContext.Simulation != nullptr)
	{
		++CallLog->PostContextSimulationCallCount;
	}
}

FMovementModifierBase* FTestContextAwareModifier::Clone() const
{
	return new FTestContextAwareModifier(*this);
}

// Definitions of the deprecated overrides. Each is only reached if FMovementModifierBase's params overload
// forwards to it, which is exactly what these counters verify.
PRAGMA_DISABLE_DEPRECATION_WARNINGS

void FTestLegacyModifier::OnStart(UMoverComponent* MoverComp, const FMoverTimeStep& TimeStep, const FMoverSyncState& SyncState, const FMoverAuxStateContext& AuxState)
{
	++CallLog->ActivationCallCount;
}

void FTestLegacyModifier::OnEnd(UMoverComponent* MoverComp, const FMoverTimeStep& TimeStep, const FMoverSyncState& SyncState, const FMoverAuxStateContext& AuxState)
{
	++CallLog->DeactivationCallCount;
}

void FTestLegacyModifier::OnPreMovement(UMoverComponent* MoverComp, const FMoverTimeStep& TimeStep)
{
	++CallLog->PreMovementCallCount;
	CallLog->LastServerFrame = TimeStep.ServerFrame;
	CallLog->ServerFrames.Add(TimeStep.ServerFrame);
	CallLog->StepMilliseconds.Add(TimeStep.StepMs);
}

void FTestLegacyModifier::OnPostMovement(UMoverComponent* MoverComp, const FMoverTimeStep& TimeStep, const FMoverSyncState& SyncState, const FMoverAuxStateContext& AuxState)
{
	++CallLog->PostMovementCallCount;
	CallLog->PostServerFrames.Add(TimeStep.ServerFrame);
	CallLog->PostStepMilliseconds.Add(TimeStep.StepMs);
}

PRAGMA_ENABLE_DEPRECATION_WARNINGS

FMovementModifierBase* FTestLegacyModifier::Clone() const
{
	return new FTestLegacyModifier(*this);
}
