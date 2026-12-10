// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "MoverTypes.h"
#include "UAFMoverSimulationHost.h"

class UMoverComponent;

namespace UE::UAF::Mover
{
	// Simulation host for the game thread kinematic Mover backend. The runner state lives in the host and moves
	// between steps via the sync state (FUAFMoverSyncStateSyncExtension).
	class FUAFMoverKinematicHost : public IUAFMoverSimulationHost
	{
	public:
		explicit FUAFMoverKinematicHost(UMoverComponent& InMoverComp);

		virtual FMoverDataCollection& GetStepState() override;
		virtual const FMoverDataCollection& GetPreviousStepState() const override;
		virtual FTransform GetVisualRelativeTransform() const override;
		virtual bool PredictTrajectory(
			const FMoverTimeStep& TimeStep,
			const FMoverTickStartData& StartState,
			int32 NumSteps,
			float SecondsPerStep,
			FUAFMoverPredictedTrajectory& Out) override;
		virtual const UBaseMovementMode* FindMovementModeByName(FName ModeName) const override;
		virtual bool IsAuthority() const override;
		virtual bool UsesSyncStateStorage() const override { return true; }

		// The previous step runner state, exposed for the sync extension to seed the current step.
		FMoverDataCollection& GetPreviousStepState_Mutable() { return PreviousStepState; }

	private:
		TWeakObjectPtr<UMoverComponent> MoverComp;
		FMoverDataCollection StepState;
		FMoverDataCollection PreviousStepState;
	};

	// Registers and unregisters the simulation host for UKinematicActorSimulation
	void RegisterKinematicHostFactory();
	void UnregisterKinematicHostFactory();
}
