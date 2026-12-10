// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ChaosMover/ChaosMovementMode.h"

#include "ChaosMover/ChaosMovementModeTransition.h"
#include "ChaosMover/ChaosMoverLog.h"
#if WITH_EDITOR
#include "ChaosMover/Backends/ChaosMoverBackend.h"
#include "ChaosMover/Backends/ChaosMoverBackendComponent.h"
#include "Internationalization/Text.h"
#include "Misc/DataValidation.h"
#include "MoverComponent.h"
#endif // WITH_EDITOR

#include UE_INLINE_GENERATED_CPP_BY_NAME(ChaosMovementMode)

#define LOCTEXT_NAMESPACE "ChaosMovementMode"

UChaosMovementMode::UChaosMovementMode(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
	, Simulation(nullptr)
{
}

void UChaosMovementMode::SetSimulation(UChaosMoverSimulation* InSimulation)
{
	Simulation = InSimulation;
	for (TObjectPtr<UBaseMovementModeTransition>& Transition : Transitions)
	{
		if (UChaosMovementModeTransition* ChaosTransition = Cast<UChaosMovementModeTransition>(Transition.Get()))
		{
			ChaosTransition->SetSimulation(InSimulation);
		}
	}
}

void UChaosMovementMode::CollectSimulationInterfaces(FChaosMoverSimulationInterfaceCache& OutCache)
{
	if (IChaosMoverSimulationTickInterface* SimTick = Cast<IChaosMoverSimulationTickInterface>(this))
	{
		OutCache.SimTickInterfaces.AddUnique(SimTick);
	}
}

#if WITH_EDITOR
EDataValidationResult UChaosMovementMode::IsDataValid(class FDataValidationContext& Context) const
{
	EDataValidationResult Result = Super::IsDataValid(Context);

	if (const UMoverComponent* MoverComponent = GetMoverComponent())
	{
		const UClass* BackendClass = MoverComponent->BackendClass;
		if (BackendClass && !BackendClass->IsChildOf<UChaosMoverBackendComponent>())
		{
			Context.AddError(NSLOCTEXT("ChaosMover", "ChaosMovementModeHasValidBackend", "Chaos movement modes need to have a backend class that supports Chaos Physics (UChaosMoverBackendComponent)."));
			Result = EDataValidationResult::Invalid;
		}
	}

	return Result;
}
#endif // WITH_EDITOR

#undef LOCTEXT_NAMESPACE