// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "NiagaraParameterStore.h"
#include "NiagaraScriptExecutionParameterStore.h"
#include "NiagaraScriptRuntimeCompiledData.h"

#include "NiagaraScriptRuntimeCookedData.generated.h"

USTRUCT()
struct FNiagaraScriptRuntimeCookedData
{
	GENERATED_BODY();

	UPROPERTY()
	FNiagaraScriptRuntimeCompiledData CookedScriptRuntimeCompiledData;

	/** The equivalent of ScriptExecutionParamStoreCPU (or GPU) cooked for the given platform.*/
	UPROPERTY()
	FNiagaraScriptExecutionParameterStore CookedExecutionParameterStore;

	/** The cooked binding data between ScriptExecutionParamStore and RapidIterationParameters.*/
	UPROPERTY()
	TArray<FNiagaraBoundParameter> CookedRapidIterationBindings;

#if WITH_EDITORONLY_DATA
	void Init(UNiagaraScript& InScript, const FNiagaraScriptRuntimeCompiledData& InScriptRuntimeCompiledData);
#endif //WITH_EDITORONLY_DATA

	bool ValidateWithScript(UNiagaraScript& InScript) const;
};