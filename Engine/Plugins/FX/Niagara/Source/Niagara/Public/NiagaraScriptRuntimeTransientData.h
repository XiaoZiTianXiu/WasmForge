// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "NiagaraScriptExecutionParameterStore.h"
#include "VectorVM.h"

struct FNiagaraScriptRuntimeCompiledData;

class FNiagaraScriptRuntimeTransientData
{
public:

#if WITH_EDITOR
	FNiagaraScriptRuntimeTransientData(UNiagaraScript& Script, const FNiagaraScriptRuntimeCompiledData& ScriptRuntimeCompiledData);
#endif
		
	FNiagaraScriptRuntimeTransientData(UNiagaraScript& Script, const FNiagaraScriptRuntimeCompiledData& ScriptRuntimeCompiledData, FNiagaraScriptExecutionParameterStore& CookedExecutionReadyParameterStore);

	~FNiagaraScriptRuntimeTransientData();

	const FNiagaraScriptExecutionParameterStore* GetExecutionReadyParameterStore() const { return ExecutionReadyParameterStore; }
	TConstArrayView<FVMExternalFunction> GetCalledVMExternalFunctionBindings() const { return MakeConstArrayView(CalledVMExternalFunctionBindings); }

private:
	void GenerateDefaultFunctionBindings(const UNiagaraScript& Script, const TArray<FNiagaraScriptResolvedDataInterfaceInfo>& ResolvedDataInterfaces);

private:
	FNiagaraScriptExecutionParameterStore* ExecutionReadyParameterStore;
	bool bOwnsParameterStore;

	TArray<FVMExternalFunction> CalledVMExternalFunctionBindings;
};