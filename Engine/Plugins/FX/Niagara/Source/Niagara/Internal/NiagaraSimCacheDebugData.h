// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/StringView.h"
#include "NiagaraCommon.h"
#include "NiagaraScript.h"
#include "NiagaraSystemEmitterState.h"

#include "NiagaraSimCacheDebugData.generated.h"

struct FNiagaraComputeExecutionContext;
struct FNiagaraScriptExecutionContextBase;
struct FNiagaraSimCacheHelper;

USTRUCT()
struct FNiagaraSimCacheDebugDataFrame
{
	GENERATED_BODY()

	UPROPERTY()
	TMap<FString, int32> ParameterStoreIndices;
};

// Contains data useful for debugging a Niagara system
UCLASS(MinimalAPI)
class UNiagaraSimCacheDebugData : public UObject
{
	GENERATED_UCLASS_BODY()

public:
	void CaptureFrame(FNiagaraSimCacheHelper& Helper, int FrameNumber);

	NIAGARA_API const FNiagaraParameterStore* FindParameterStore(int32 FrameIndex, const FString& StoreName) const;

public:
	UPROPERTY(VisibleAnywhere, Category="DebugData")
	FNiagaraSystemStateData SystemStateData;

	UPROPERTY()
	TArray<FNiagaraSimCacheDebugDataFrame> Frames;

	UPROPERTY()
	TArray<FNiagaraParameterStore> ParameterStores;

private:
	void AddParameterStore(FNiagaraSimCacheDebugDataFrame& FrameData, FStringView StoreName, const FNiagaraParameterStore& SourceStore);
	void AddParameterStore(FNiagaraSimCacheDebugDataFrame& FrameData, FStringView StoreName, const FNiagaraScriptExecutionContextBase* ExecContext);
	void AddParameterStore(FNiagaraSimCacheDebugDataFrame& FrameData, FStringView StoreName, const FNiagaraComputeExecutionContext* ExecContext);

	int32 FindOrAddParameterStore(const FNiagaraParameterStore& SourceStore);

	TMultiMap<uint32, int32> ParameterStoreHashLookup;
};
