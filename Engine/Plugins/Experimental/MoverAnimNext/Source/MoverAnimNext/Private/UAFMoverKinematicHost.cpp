// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAFMoverKinematicHost.h"

#include "KinematicActorSimulation.h"
#include "MovementMode.h"
#include "MoverComponent.h"
#include "MoverDataModelTypes.h"

namespace UE::UAF::Mover
{
	FUAFMoverKinematicHost::FUAFMoverKinematicHost(UMoverComponent& InMoverComp)
		: MoverComp(&InMoverComp)
	{
	}

	FMoverDataCollection& FUAFMoverKinematicHost::GetStepState()
	{
		return StepState;
	}

	const FMoverDataCollection& FUAFMoverKinematicHost::GetPreviousStepState() const
	{
		return PreviousStepState;
	}

	FTransform FUAFMoverKinematicHost::GetVisualRelativeTransform() const
	{
		check(IsInGameThread());
		const UMoverComponent* Mover = MoverComp.Get();
		const USceneComponent* Visual = Mover ? Mover->GetPrimaryVisualComponent() : nullptr;
		return Visual ? Visual->GetRelativeTransform() : FTransform::Identity;
	}

	bool FUAFMoverKinematicHost::PredictTrajectory(
		const FMoverTimeStep& TimeStep,
		const FMoverTickStartData& StartState,
		int32 NumSteps,
		float SecondsPerStep,
		FUAFMoverPredictedTrajectory& Out)
	{
		Out = FUAFMoverPredictedTrajectory();
		const FMoverDefaultSyncState* SyncState = StartState.SyncState.SyncStateCollection.FindDataByType<FMoverDefaultSyncState>();
		if (!SyncState || NumSteps <= 0)
		{
			return false;
		}

		// Constant velocity: every sample keeps the start orientation and moves along the start velocity
		const FQuat Orientation = SyncState->GetOrientation_WorldSpace().Quaternion();
		const FVector Velocity = SyncState->GetVelocity_WorldSpace();
		Out.BaseTransform = FTransform(Orientation, SyncState->GetLocation_WorldSpace());

		// Deltas are relative to the previous sample, whose frame is the start orientation
		const FVector StepTranslation = Orientation.UnrotateVector(Velocity * SecondsPerStep);

		Out.Deltas.Reserve(NumSteps);
		for (int32 Index = 0; Index < NumSteps; ++Index)
		{
			FTrajectorySampleInfo& Sample = Out.Deltas.AddDefaulted_GetRef();
			Sample.SimTimeMs = TimeStep.BaseSimTimeMs + Index * SecondsPerStep * 1000.0;
			Sample.LinearVelocity = Velocity;
			Sample.Transform = FTransform::Identity;
			if (Index > 0)
			{
				Sample.Transform.SetTranslation(StepTranslation);
			}
		}
		return true;
	}

	const UBaseMovementMode* FUAFMoverKinematicHost::FindMovementModeByName(FName ModeName) const
	{
		const UMoverComponent* Mover = MoverComp.Get();
		return Mover ? Mover->FindMovementModeByName(ModeName) : nullptr;
	}

	bool FUAFMoverKinematicHost::IsAuthority() const
	{
		const UMoverComponent* Mover = MoverComp.Get();
		return Mover && Mover->GetOwnerRole() == ROLE_Authority;
	}

	void RegisterKinematicHostFactory()
	{
		RegisterHostFactory(
			UKinematicActorSimulation::StaticClass(),
			[](UMoverSimulation& Simulation) -> TSharedPtr<IUAFMoverSimulationHost>
			{
				// The backends create the simulation with the mover component as its outer
				UMoverComponent* Mover = Simulation.GetTypedOuter<UMoverComponent>();
				if (!Mover)
				{
					return nullptr;
				}
				return MakeShared<FUAFMoverKinematicHost>(*Mover);
			});
	}

	void UnregisterKinematicHostFactory()
	{
		UnregisterHostFactory(UKinematicActorSimulation::StaticClass());
	}
}
