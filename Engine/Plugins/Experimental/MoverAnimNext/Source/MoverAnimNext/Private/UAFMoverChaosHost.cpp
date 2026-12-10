// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAFMoverChaosHost.h"

#include "ChaosMover/ChaosMoverSimulation.h"
#include "ChaosMover/ChaosMoverSimulationTypes.h"
#include "MovementMode.h"
#include "UAFMoverLog.h"
#include "UAFMoverSimulationHost.h"

namespace UE::UAF::Mover
{
	namespace
	{
		// The host of a ChaosMover simulation: the runner state lives in the simulation's local state
		class FUAFMoverChaosHost : public IUAFMoverSimulationHost
		{
		public:
			explicit FUAFMoverChaosHost(UChaosMoverSimulation& InSimulation)
				: Simulation(InSimulation)
			{
			}

			virtual FMoverDataCollection& GetStepState() override
			{
				return Simulation.GetLocalSimState_Mutable();
			}

			virtual const FMoverDataCollection& GetPreviousStepState() const override
			{
				return Simulation.GetPreviousLocalSimState();
			}

			virtual FTransform GetVisualRelativeTransform() const override
			{
				// The visual offset rides in the local sim input, not in the networked input
				const FChaosMoverSimulationDefaultInputs* DefaultInputs = Simulation.GetLocalSimInput().FindDataByType<FChaosMoverSimulationDefaultInputs>();
				if (!DefaultInputs)
				{
					static bool bWarnedOnce = false;
					UE_CLOGF(!bWarnedOnce, LogUAFMover, Warning, "%ls: no FChaosMoverSimulationDefaultInputs in the local sim input; the visual component offset is taken as identity.", *GetNameSafe(&Simulation));
					bWarnedOnce = true;
					return FTransform::Identity;
				}
				return DefaultInputs->PrimaryVisualComponentRelativeTransform;
			}

			virtual bool PredictTrajectory(
				const FMoverTimeStep& TimeStep,
				const FMoverTickStartData& StartState,
				int32 NumSteps,
				float SecondsPerStep,
				FUAFMoverPredictedTrajectory& Out) override
			{
				FChaosMoverTrajectoryPredictionInputs Inputs;
				Inputs.NumPredictionSteps = NumSteps;
				Inputs.SecondsPerStep = SecondsPerStep;
				FMoverDataCollection PredictionOutput;
				Simulation.PredictTrajectory(TimeStep, StartState.InputCmd, StartState.SyncState, StartState.AuxState, Inputs, PredictionOutput);

				Out = FUAFMoverPredictedTrajectory();
				if (const FChaosMoverPredictedTrajectoryData* Predicted = PredictionOutput.FindDataByType<FChaosMoverPredictedTrajectoryData>())
				{
					Out.BaseTransform = Predicted->BaseTransform;
					Out.Deltas = Predicted->Deltas;
				}
				return true;
			}

			virtual const UBaseMovementMode* FindMovementModeByName(FName ModeName) const override
			{
				return Simulation.FindMovementModeByName(ModeName).Get();
			}

			virtual bool IsAuthority() const override
			{
				return Simulation.GetLocalRole() == ROLE_Authority;
			}

		private:
			UChaosMoverSimulation& Simulation;
		};
	}

	void RegisterChaosHostFactory()
	{
		RegisterHostFactory(
			UChaosMoverSimulation::StaticClass(),
			[](UMoverSimulation& Simulation) -> TSharedPtr<IUAFMoverSimulationHost>
			{
				UChaosMoverSimulation* ChaosSimulation = Cast<UChaosMoverSimulation>(&Simulation);
				if (!ChaosSimulation)
				{
					return nullptr;
				}
				return MakeShared<FUAFMoverChaosHost>(*ChaosSimulation);
			});
	}

	void UnregisterChaosHostFactory()
	{
		UnregisterHostFactory(UChaosMoverSimulation::StaticClass());
	}
}
