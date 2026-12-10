// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NiagaraSimCacheDebugData.h"
#include "NiagaraSimCacheHelper.h"
#include "NiagaraEmitterInstanceImpl.h"

#include "Misc/Crc.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(NiagaraSimCacheDebugData)

namespace NSCDebugDataPrivate
{
	// Data interfaces / UObjects are deliberately excluded, we don't display them and the cache shouldn't keep them alive
	bool ShouldCaptureParameter(const FNiagaraVariableWithOffset& Parameter)
	{
		return Parameter.IsValid() && !Parameter.IsDataInterface() && !Parameter.IsUObject() && Parameter.Offset != INDEX_NONE;
	}

	bool HasCapturableParameters(const FNiagaraParameterStore& SourceStore)
	{
		for (const FNiagaraVariableWithOffset& Parameter : SourceStore.ReadParameterVariables())
		{
			if (ShouldCaptureParameter(Parameter))
			{
				return true;
			}
		}
		return false;
	}

	uint32 GetParameterStoreHash(const FNiagaraParameterStore& SourceStore)
	{
		uint32 Hash = 0;
		for (const FNiagaraVariableWithOffset& Parameter : SourceStore.ReadParameterVariables())
		{
			if (ShouldCaptureParameter(Parameter))
			{
				Hash = HashCombine(Hash, GetTypeHash(static_cast<const FNiagaraVariableBase&>(Parameter)));
				Hash = HashCombine(Hash, FCrc::MemCrc32(SourceStore.GetParameterData(Parameter), Parameter.GetSizeInBytes()));
			}
		}
		return Hash;
	}

	bool IsPooledStoreEqualTo(const FNiagaraParameterStore& PooledStore, const FNiagaraParameterStore& SourceStore)
	{
		TArrayView<const FNiagaraVariableWithOffset> PooledParameters = PooledStore.ReadParameterVariables();

		int32 PooledIndex = 0;
		for (const FNiagaraVariableWithOffset& SourceParameter : SourceStore.ReadParameterVariables())
		{
			if (ShouldCaptureParameter(SourceParameter) == false)
			{
				continue;
			}
			if (PooledIndex >= PooledParameters.Num())
			{
				return false;
			}

			const FNiagaraVariableWithOffset& PooledParameter = PooledParameters[PooledIndex++];
			if (PooledParameter != SourceParameter)
			{
				return false;
			}
			if (FMemory::Memcmp(PooledStore.GetParameterData(PooledParameter), SourceStore.GetParameterData(SourceParameter), SourceParameter.GetSizeInBytes()) != 0)
			{
				return false;
			}
		}
		return PooledIndex == PooledParameters.Num();
	}

	void CopyParameters(FNiagaraParameterStore& DestStore, const FNiagaraParameterStore& SourceStore)
	{
		for (const FNiagaraVariableWithOffset& Parameter : SourceStore.ReadParameterVariables())
		{
			if (ShouldCaptureParameter(Parameter) == false)
			{
				continue;
			}

			int32 DestOffset = INDEX_NONE;
			DestStore.AddParameter(Parameter, false, false, &DestOffset);
			if (DestOffset != INDEX_NONE)
			{
				DestStore.SetParameterData(SourceStore.GetParameterData(Parameter), DestOffset, Parameter.GetSizeInBytes());
			}
		}
	}

#if WITH_EDITORONLY_DATA
	void AddStaticVariables(FNiagaraParameterStore& DestStore, const UNiagaraScript* Script)
	{
		if (Script)
		{
			for (const FNiagaraVariable& StaticVar : Script->GetVMExecutableData().StaticVariablesWritten)
			{
				DestStore.AddParameter(StaticVar, true, false);
			}
		}
	}
#endif
}

UNiagaraSimCacheDebugData::UNiagaraSimCacheDebugData(const FObjectInitializer& ObjectInitializer)
{
}

void UNiagaraSimCacheDebugData::CaptureFrame(FNiagaraSimCacheHelper& Helper, int FrameNumber)
{
	using namespace NSCDebugDataPrivate;

	Frames.SetNum(FrameNumber + 1);

	FNiagaraSimCacheDebugDataFrame& FrameData = Frames[FrameNumber];

	// Add Override Parameters
	if (const FNiagaraParameterStore* OverrideParameterStore = Helper.SystemInstance->GetOverrideParameters())
	{
		AddParameterStore(FrameData, TEXTVIEW("OverrideParameters"), *OverrideParameterStore);
	}

	// Add Instance Parameters
	AddParameterStore(FrameData, TEXTVIEW("InstanceParameters"), Helper.SystemInstance->GetInstanceParameters());

	// Add System Script Parameters
	if (FNiagaraSystemSimulation* SystemSimulation = Helper.SystemInstance->GetSystemSimulation().Get())
	{
		AddParameterStore(FrameData, TEXTVIEW("System Spawn"), SystemSimulation->GetSpawnExecutionContext());
		AddParameterStore(FrameData, TEXTVIEW("System Update"), SystemSimulation->GetUpdateExecutionContext());

	#if WITH_EDITORONLY_DATA
		if (UNiagaraSystem* NiagaraSystem = SystemSimulation->GetSystem())
		{
			FNiagaraParameterStore StaticVariables;
			AddStaticVariables(StaticVariables, NiagaraSystem->GetSystemSpawnScript());
			AddStaticVariables(StaticVariables, NiagaraSystem->GetSystemUpdateScript());
			AddParameterStore(FrameData, TEXTVIEW("Static Variables"), StaticVariables);
		}
	#endif
	}

	// Add Emitter Parameters
	for (const FNiagaraEmitterInstanceRef& EmitterRef : Helper.SystemInstance->GetEmitters())
	{
		const FNiagaraEmitterHandle& EmitterHandle = EmitterRef->GetEmitterHandle();
		const FString EmitterName = EmitterHandle.GetName().ToString();

		AddParameterStore(FrameData, FString::Printf(TEXT("%s RendererBindings"), *EmitterName), EmitterRef->GetRendererBoundVariables());
		AddParameterStore(FrameData, FString::Printf(TEXT("%s GPUContext"), *EmitterName), EmitterRef->GetGPUContext());

		if (FNiagaraEmitterInstanceImpl* StatefulEmitter = EmitterRef->AsStateful())
		{
			AddParameterStore(FrameData, FString::Printf(TEXT("%s Spawn"), *EmitterName), &StatefulEmitter->GetSpawnExecutionContext());
			AddParameterStore(FrameData, FString::Printf(TEXT("%s Update"), *EmitterName), &StatefulEmitter->GetUpdateExecutionContext());
		}
	}
}

const FNiagaraParameterStore* UNiagaraSimCacheDebugData::FindParameterStore(int32 FrameIndex, const FString& StoreName) const
{
	if (Frames.IsValidIndex(FrameIndex))
	{
		const int32* StoreIndex = Frames[FrameIndex].ParameterStoreIndices.Find(StoreName);
		if (StoreIndex && ParameterStores.IsValidIndex(*StoreIndex))
		{
			return &ParameterStores[*StoreIndex];
		}
	}
	return nullptr;
}

void UNiagaraSimCacheDebugData::AddParameterStore(FNiagaraSimCacheDebugDataFrame& FrameData, FStringView StoreName, const FNiagaraParameterStore& SourceStore)
{
	using namespace NSCDebugDataPrivate;

	if (HasCapturableParameters(SourceStore))
	{
		FrameData.ParameterStoreIndices.Emplace(FString(StoreName), FindOrAddParameterStore(SourceStore));
	}
}

void UNiagaraSimCacheDebugData::AddParameterStore(FNiagaraSimCacheDebugDataFrame& FrameData, FStringView StoreName, const FNiagaraScriptExecutionContextBase* ExecContext)
{
	if (ExecContext)
	{
		AddParameterStore(FrameData, StoreName, ExecContext->Parameters);
	}
}

void UNiagaraSimCacheDebugData::AddParameterStore(FNiagaraSimCacheDebugDataFrame& FrameData, FStringView StoreName, const FNiagaraComputeExecutionContext* ExecContext)
{
	if (ExecContext)
	{
		AddParameterStore(FrameData, StoreName, ExecContext->CombinedParamStore);
	}
}

int32 UNiagaraSimCacheDebugData::FindOrAddParameterStore(const FNiagaraParameterStore& SourceStore)
{
	using namespace NSCDebugDataPrivate;

	const uint32 StoreHash = GetParameterStoreHash(SourceStore);
	for (auto It=ParameterStoreHashLookup.CreateConstKeyIterator(StoreHash); It; ++It)
	{
		if (IsPooledStoreEqualTo(ParameterStores[It.Value()], SourceStore))
		{
			return It.Value();
		}
	}

	const int32 StoreIndex = ParameterStores.AddDefaulted();
	CopyParameters(ParameterStores[StoreIndex], SourceStore);
	ParameterStoreHashLookup.Add(StoreHash, StoreIndex);
	return StoreIndex;
}
