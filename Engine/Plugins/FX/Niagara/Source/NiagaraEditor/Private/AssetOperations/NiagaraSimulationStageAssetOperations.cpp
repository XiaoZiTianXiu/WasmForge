// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AssetOperations/NiagaraSimulationStageAssetOperations.h"

#include "NiagaraGraph.h"
#include "NiagaraNode.h"
#include "NiagaraScript.h"
#include "NiagaraScriptMergeManager.h"
#include "NiagaraScriptSource.h"
#include "NiagaraSimulationStageBase.h"
#include "ScopedTransaction.h"
#include "ViewModels/Stack/NiagaraStackGraphUtilities.h"

#define LOCTEXT_NAMESPACE "NiagaraSimulationStageAssetOperations"

namespace UE::Niagara::AssetOperations
{

FOnSimulationStageListChanged& OnSimulationStageListChanged()
{
	static FOnSimulationStageListChanged Delegate;
	return Delegate;
}

bool IsSimulationStageInherited(const UNiagaraSimulationStageBase& SimulationStage)
{
	const FVersionedNiagaraEmitterData* EmitterData = SimulationStage.GetOuterEmitter().GetEmitterData();
	const FVersionedNiagaraEmitter BaseEmitter = EmitterData ? EmitterData->GetParent() : FVersionedNiagaraEmitter();
	return BaseEmitter.Emitter != nullptr && SimulationStage.Script != nullptr && FNiagaraScriptMergeManager::Get()->HasBaseSimulationStage(BaseEmitter, SimulationStage.Script->GetUsageId());
}

UNiagaraSimulationStageBase* AddSimulationStage(const FVersionedNiagaraEmitter& VersionedEmitter, TSubclassOf<UNiagaraSimulationStageBase> StageClass, int32 TargetIndex, bool bShouldTransact)
{
	UNiagaraEmitter* Emitter = VersionedEmitter.Emitter;
	FVersionedNiagaraEmitterData* EmitterData = VersionedEmitter.GetEmitterData();
	UNiagaraScriptSource* Source = EmitterData ? Cast<UNiagaraScriptSource>(EmitterData->GraphSource) : nullptr;
	const bool bValidIndex = TargetIndex == INDEX_NONE || (EmitterData != nullptr && TargetIndex >= 0 && TargetIndex <= EmitterData->GetSimulationStages().Num());
	if (Emitter == nullptr || Source == nullptr || Source->NodeGraph == nullptr || StageClass == nullptr || StageClass->HasAnyClassFlags(CLASS_Abstract) || !bValidIndex)
	{
		return nullptr;
	}

	const FScopedTransaction Transaction(LOCTEXT("AddNewSimulationStagesTransaction", "Add new simulation stage"), bShouldTransact);

	// Created before the emitter is recorded so undo restores the stage list before resetting the new objects.
	UNiagaraSimulationStageBase* AddedSimulationStage = NewObject<UNiagaraSimulationStageBase>(Emitter, StageClass, NAME_None, RF_Transactional);
	AddedSimulationStage->Script = NewObject<UNiagaraScript>(AddedSimulationStage, MakeUniqueObjectName(AddedSimulationStage, UNiagaraScript::StaticClass(), "SimulationStage"), EObjectFlags::RF_Transactional);
	AddedSimulationStage->Script->SetUsage(ENiagaraScriptUsage::ParticleSimulationStageScript);
	AddedSimulationStage->Script->SetUsageId(AddedSimulationStage->GetMergeId());
	AddedSimulationStage->Script->SetLatestSource(Source);
	Emitter->Modify();
	Emitter->AddSimulationStage(AddedSimulationStage, VersionedEmitter.Version);
	if (TargetIndex != INDEX_NONE)
	{
		Emitter->MoveSimulationStageToIndex(AddedSimulationStage, TargetIndex, VersionedEmitter.Version);
	}
	FNiagaraStackGraphUtilities::ResetGraphForOutput(*Source->NodeGraph, ENiagaraScriptUsage::ParticleSimulationStageScript, AddedSimulationStage->Script->GetUsageId());
	OnSimulationStageListChanged().Broadcast(VersionedEmitter);
	return AddedSimulationStage;
}

bool RemoveSimulationStage(UNiagaraSimulationStageBase& SimulationStage, bool bShouldTransact)
{
	const FVersionedNiagaraEmitter VersionedEmitter = SimulationStage.GetOuterEmitter();
	FVersionedNiagaraEmitterData* EmitterData = VersionedEmitter.GetEmitterData();
	UNiagaraScriptSource* Source = EmitterData ? Cast<UNiagaraScriptSource>(EmitterData->GraphSource) : nullptr;
	if (Source == nullptr || Source->NodeGraph == nullptr || SimulationStage.Script == nullptr || !EmitterData->GetSimulationStages().Contains(&SimulationStage) || IsSimulationStageInherited(SimulationStage))
	{
		return false;
	}

	const FScopedTransaction Transaction(FText::Format(LOCTEXT("DeleteSimulationStage", "Delete {0}"), FText::FromName(SimulationStage.SimulationStageName)), bShouldTransact);

	VersionedEmitter.Emitter->Modify();
	Source->NodeGraph->Modify();
	TArray<UNiagaraNode*> SimulationStageNodes;
	Source->NodeGraph->BuildTraversal(SimulationStageNodes, ENiagaraScriptUsage::ParticleSimulationStageScript, SimulationStage.Script->GetUsageId());
	for (UNiagaraNode* Node : SimulationStageNodes)
	{
		Node->Modify();
	}

	VersionedEmitter.Emitter->RemoveSimulationStage(&SimulationStage, VersionedEmitter.Version);
	for (UNiagaraNode* Node : SimulationStageNodes)
	{
		Node->DestroyNode();
	}
	OnSimulationStageListChanged().Broadcast(VersionedEmitter);
	return true;
}

bool MoveSimulationStage(UNiagaraSimulationStageBase& SimulationStage, int32 TargetIndex, bool bShouldTransact)
{
	const FVersionedNiagaraEmitter VersionedEmitter = SimulationStage.GetOuterEmitter();
	FVersionedNiagaraEmitterData* EmitterData = VersionedEmitter.GetEmitterData();
	if (EmitterData == nullptr || !EmitterData->GetSimulationStages().Contains(&SimulationStage) || TargetIndex < 0 || TargetIndex > EmitterData->GetSimulationStages().Num() || IsSimulationStageInherited(SimulationStage))
	{
		return false;
	}

	const FScopedTransaction Transaction(FText::Format(LOCTEXT("MoveSimulationStage", "Move Shader Stage {0}"), FText::FromName(SimulationStage.SimulationStageName)), bShouldTransact);
	VersionedEmitter.Emitter->Modify();
	VersionedEmitter.Emitter->MoveSimulationStageToIndex(&SimulationStage, TargetIndex, VersionedEmitter.Version);
	OnSimulationStageListChanged().Broadcast(VersionedEmitter);
	return true;
}

}

#undef LOCTEXT_NAMESPACE
