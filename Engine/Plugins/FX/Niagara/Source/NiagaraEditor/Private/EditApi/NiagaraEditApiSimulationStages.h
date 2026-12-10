// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Kismet/BlueprintFunctionLibrary.h"
#include "NiagaraSimulationStageBase.h"
#include "Templates/SubclassOf.h"

#include "NiagaraEditApiSimulationStages.generated.h"

class UNiagaraSystem;

/** Stage operations reflection can't reach (stages live in versioned emitter data); mutating calls return an error, empty on success. */
UCLASS(meta = (PythonType))
class UNiagaraEditApiSimulationStages : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** The emitter's stages in execution order. Lightweight emitters have none and report it as an error. */
	UFUNCTION(meta = (PythonCallable))
	static TArray<UNiagaraSimulationStageBase*> GetSimulationStages(const UNiagaraSystem* System, FGuid EmitterHandleId, FString& OutError);

	/** Adds a stage of StageClass at Index in the execution order; INDEX_NONE appends. Name and settings are then set on the returned stage. */
	UFUNCTION(meta = (PythonCallable))
	static UNiagaraSimulationStageBase* AddSimulationStage(UNiagaraSystem* System, FGuid EmitterHandleId, TSubclassOf<UNiagaraSimulationStageBase> StageClass, int32 Index, FString& OutError);

	/** Inherited stages can only be removed in the parent emitter. */
	UFUNCTION(meta = (PythonCallable))
	static FString RemoveSimulationStage(UNiagaraSimulationStageBase* SimulationStage);

	/** Moves the stage so it ends up at Index in the execution order. Inherited stages can only be moved in the parent emitter. */
	UFUNCTION(meta = (PythonCallable))
	static FString MoveSimulationStage(UNiagaraSimulationStageBase* SimulationStage, int32 Index);
};
