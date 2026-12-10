// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "NiagaraEmitter.h"
#include "Templates/SubclassOf.h"

class UNiagaraSimulationStageBase;

namespace UE::Niagara::AssetOperations
{
	DECLARE_MULTICAST_DELEGATE_OneParam(FOnSimulationStageListChanged, const FVersionedNiagaraEmitter&);

	/** Broadcasts after a stage is added, removed or moved, within the operation's transaction scope. */
	FOnSimulationStageListChanged& OnSimulationStageListChanged();

	/** Whether the stage comes from the emitter's parent; inherited stages can only be removed or moved in the parent. */
	bool IsSimulationStageInherited(const UNiagaraSimulationStageBase& SimulationStage);

	/** Adds a stage with its script and output graph at TargetIndex (INDEX_NONE appends); null on an invalid class, index or emitter. */
	UNiagaraSimulationStageBase* AddSimulationStage(const FVersionedNiagaraEmitter& VersionedEmitter, TSubclassOf<UNiagaraSimulationStageBase> StageClass, int32 TargetIndex = INDEX_NONE, bool bShouldTransact = true);

	/** Removes the stage and the graph nodes of its script. Returns false for an inherited stage or one not in its emitter's stage list. */
	bool RemoveSimulationStage(UNiagaraSimulationStageBase& SimulationStage, bool bShouldTransact = true);

	/** Inserts the stage before the one currently at TargetIndex (the stage count appends); false for inherited, detached or out of range. */
	bool MoveSimulationStage(UNiagaraSimulationStageBase& SimulationStage, int32 TargetIndex, bool bShouldTransact = true);
}
