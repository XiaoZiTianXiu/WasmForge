// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NiagaraEditApiSimulationStages.h"

#include "AssetOperations/NiagaraSimulationStageAssetOperations.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraSystem.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(NiagaraEditApiSimulationStages)

namespace NiagaraEditApiSimulationStagesPrivate
{
	/** The handle's emitter data, or null with OutError set. */
	const FNiagaraEmitterHandle* FindEmitterHandle(const UNiagaraSystem* System, const FGuid& EmitterHandleId, FString& OutError)
	{
		if (System == nullptr)
		{
			OutError = TEXT("No system was given.");
			return nullptr;
		}

		const FNiagaraEmitterHandle* Handle = System->GetEmitterHandles().FindByPredicate([&EmitterHandleId](const FNiagaraEmitterHandle& Candidate) { return Candidate.GetId() == EmitterHandleId; });
		if (Handle == nullptr)
		{
			OutError = FString::Printf(TEXT("System '%s' has no emitter handle with id %s."), *System->GetName(), *EmitterHandleId.ToString());
			return nullptr;
		}

		if (Handle->GetEmitterData() == nullptr)
		{
			OutError = FString::Printf(TEXT("Emitter '%s' has no simulation stages; lightweight emitters do not support them."), *Handle->GetName().ToString());
			return nullptr;
		}
		return Handle;
	}

	FString DescribeStage(const UNiagaraSimulationStageBase& SimulationStage)
	{
		return FString::Printf(TEXT("'%s'"), *SimulationStage.SimulationStageName.ToString());
	}
}

TArray<UNiagaraSimulationStageBase*> UNiagaraEditApiSimulationStages::GetSimulationStages(const UNiagaraSystem* System, FGuid EmitterHandleId, FString& OutError)
{
	using namespace NiagaraEditApiSimulationStagesPrivate;

	OutError.Reset();
	const FNiagaraEmitterHandle* Handle = FindEmitterHandle(System, EmitterHandleId, OutError);
	return Handle ? TArray<UNiagaraSimulationStageBase*>(Handle->GetEmitterData()->GetSimulationStages()) : TArray<UNiagaraSimulationStageBase*>();
}

UNiagaraSimulationStageBase* UNiagaraEditApiSimulationStages::AddSimulationStage(UNiagaraSystem* System, FGuid EmitterHandleId, TSubclassOf<UNiagaraSimulationStageBase> StageClass, int32 Index, FString& OutError)
{
	using namespace NiagaraEditApiSimulationStagesPrivate;

	OutError.Reset();
	const FNiagaraEmitterHandle* Handle = FindEmitterHandle(System, EmitterHandleId, OutError);
	if (Handle == nullptr)
	{
		return nullptr;
	}

	if (StageClass == nullptr || StageClass->HasAnyClassFlags(CLASS_Abstract))
	{
		OutError = FString::Printf(TEXT("'%s' is not a concrete simulation stage class; use NiagaraSimulationStageGeneric."), *GetNameSafe(StageClass.Get()));
		return nullptr;
	}

	const int32 NumStages = Handle->GetEmitterData()->GetSimulationStages().Num();
	if (Index != INDEX_NONE && (Index < 0 || Index > NumStages))
	{
		OutError = FString::Printf(TEXT("Index %d is out of range; emitter '%s' has %d stages, so use 0 to %d, or -1 to append."), Index, *Handle->GetName().ToString(), NumStages, NumStages);
		return nullptr;
	}

	UNiagaraSimulationStageBase* SimulationStage = UE::Niagara::AssetOperations::AddSimulationStage(Handle->GetInstance(), StageClass, Index);
	if (SimulationStage == nullptr)
	{
		OutError = FString::Printf(TEXT("Could not add a stage to emitter '%s'; it has no script graph."), *Handle->GetName().ToString());
	}
	return SimulationStage;
}

FString UNiagaraEditApiSimulationStages::RemoveSimulationStage(UNiagaraSimulationStageBase* SimulationStage)
{
	using namespace NiagaraEditApiSimulationStagesPrivate;

	if (SimulationStage == nullptr)
	{
		return TEXT("No simulation stage was given.");
	}
	if (UE::Niagara::AssetOperations::IsSimulationStageInherited(*SimulationStage))
	{
		return FString::Printf(TEXT("Stage %s is inherited from the parent emitter and can only be removed there."), *DescribeStage(*SimulationStage));
	}
	if (!UE::Niagara::AssetOperations::RemoveSimulationStage(*SimulationStage))
	{
		return FString::Printf(TEXT("Could not remove stage %s; it is no longer one of its emitter's stages."), *DescribeStage(*SimulationStage));
	}
	return FString();
}

FString UNiagaraEditApiSimulationStages::MoveSimulationStage(UNiagaraSimulationStageBase* SimulationStage, int32 Index)
{
	using namespace NiagaraEditApiSimulationStagesPrivate;

	if (SimulationStage == nullptr)
	{
		return TEXT("No simulation stage was given.");
	}
	const FVersionedNiagaraEmitterData* EmitterData = SimulationStage->GetOuterEmitter().GetEmitterData();
	const int32 CurrentIndex = EmitterData ? EmitterData->GetSimulationStages().IndexOfByKey(SimulationStage) : INDEX_NONE;
	if (CurrentIndex == INDEX_NONE)
	{
		return FString::Printf(TEXT("Stage %s is not part of an emitter."), *DescribeStage(*SimulationStage));
	}

	const int32 NumStages = EmitterData->GetSimulationStages().Num();
	if (Index < 0 || Index >= NumStages)
	{
		return FString::Printf(TEXT("Index %d is out of range; the emitter has %d stages, so use 0 to %d."), Index, NumStages, NumStages - 1);
	}
	if (Index == CurrentIndex)
	{
		return FString();
	}
	if (UE::Niagara::AssetOperations::IsSimulationStageInherited(*SimulationStage))
	{
		return FString::Printf(TEXT("Stage %s is inherited from the parent emitter and can only be moved there."), *DescribeStage(*SimulationStage));
	}

	// The operation takes the insert position in the current order, which is one past the final index when moving later.
	const int32 InsertIndex = Index > CurrentIndex ? Index + 1 : Index;
	if (!UE::Niagara::AssetOperations::MoveSimulationStage(*SimulationStage, InsertIndex))
	{
		return FString::Printf(TEXT("Could not move stage %s."), *DescribeStage(*SimulationStage));
	}
	return FString();
}
