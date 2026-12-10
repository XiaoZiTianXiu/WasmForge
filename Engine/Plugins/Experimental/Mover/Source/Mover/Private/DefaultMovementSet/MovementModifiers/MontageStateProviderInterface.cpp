// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DefaultMovementSet/MovementModifiers/MontageStateProviderInterface.h"
#include "DefaultMovementSet/LayeredMoves/MontageStateProvider.h"
#include "MovementModifierLogic.h"
#include "MoverSimulation.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MontageStateProviderInterface)

namespace UE::Mover::Private
{
	/** Calls Func for each montage state provider until it returns false. */
	static void VisitMontageStateProviders(const FMovementModifierInstanceGroup& Modifiers, const UMoverSimulation* Simulation,
		TFunctionRef<bool(const IMontageStateProvider& Provider, const FMovementModifierInstancedData& InstanceData)> Func)
	{
		for (const TSharedPtr<FMovementModifierInstance>& Modifier : Modifiers.GetActiveModifiers())
		{
			const FMovementModifierInstancedData* InstanceData = Modifier.IsValid() ? Modifier->GetData() : nullptr;
			if (!InstanceData)
			{
				continue;
			}

			const UMovementModifierLogic* Logic = Modifier->GetLogicObject();
			if (!Logic && Simulation)
			{
				Logic = Simulation->FindRegisteredModifierLogicObject(const_cast<UClass*>(Modifier->GetLogicClass()));
			}

			if (!Logic)
			{
				continue;
			}

			// The provider reads the data through its own data type
			const IMontageStateProvider* Provider = Cast<IMontageStateProvider>(Logic);
			if (!Provider || !Logic->IsCompatibleDataType(InstanceData->GetScriptStruct()))
			{
				continue;
			}

			if (!Func(*Provider, *InstanceData))
			{
				return;
			}
		}
	}
}

void UE::Mover::ForEachMontageStateProvider(const FMovementModifierInstanceGroup& Modifiers, const UMoverSimulation* Simulation,
	TFunctionRef<void(const IMontageStateProvider& Provider, const FMovementModifierInstancedData& InstanceData)> Func)
{
	Private::VisitMontageStateProviders(Modifiers, Simulation,
		[&Func](const IMontageStateProvider& Provider, const FMovementModifierInstancedData& InstanceData)
		{
			Func(Provider, InstanceData);
			return true;
		});
}

bool UE::Mover::FindModifierMontageState(const FMovementModifierInstanceGroup& Modifiers, const UMoverSimulation* Simulation, FMoverAnimMontageState& OutMontageState)
{
	bool bFound = false;
	Private::VisitMontageStateProviders(Modifiers, Simulation,
		[&bFound, &OutMontageState](const IMontageStateProvider& Provider, const FMovementModifierInstancedData& InstanceData)
		{
			bFound = Provider.GetMontageState(InstanceData, OutMontageState);
			return !bFound;
		});

	return bFound;
}
