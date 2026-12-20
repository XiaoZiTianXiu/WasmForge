// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "NNERuntime.h"
#include "NNERuntimeCPU.h"
#include "NNERuntimeGPU.h"
#include "NNERuntimeRDG.h"
#include "UObject/Object.h"

#include "NNERuntimeWasm.generated.h"

DECLARE_LOG_CATEGORY_EXTERN(LogNNERuntimeWasm, Log, All);

UCLASS()
class UNNERuntimeWasmCpu : public UObject, public INNERuntime
{
	GENERATED_BODY()

public:
	static FGuid GUID;
	static int32 Version;

	virtual ~UNNERuntimeWasmCpu() = default;

	virtual FString GetRuntimeName() const override;

	virtual ECanCreateModelDataStatus CanCreateModelData(const FString& FileType, TConstArrayView64<uint8> FileData, const TMap<FString, TConstArrayView64<uint8>>& AdditionalFileData, const FGuid& FileId, const ITargetPlatform* TargetPlatform) const override;
	virtual TSharedPtr<UE::NNE::FSharedModelData> CreateModelData(const FString& FileType, TConstArrayView64<uint8> FileData, const TMap<FString, TConstArrayView64<uint8>>& AdditionalFileData, const FGuid& FileId, const ITargetPlatform* TargetPlatform) override;
	virtual FString GetModelDataIdentifier(const FString& FileType, TConstArrayView64<uint8> FileData, const TMap<FString, TConstArrayView64<uint8>>& AdditionalFileData, const FGuid& FileId, const ITargetPlatform* TargetPlatform) const override;
};

UCLASS()
class UNNERuntimeWasmCpuRuntime : public UNNERuntimeWasmCpu, public INNERuntimeCPU
{
	GENERATED_BODY()

public:
	virtual ~UNNERuntimeWasmCpuRuntime() = default;

	virtual ECanCreateModelCPUStatus CanCreateModelCPU(const TObjectPtr<UNNEModelData> ModelData) const override;
	virtual TSharedPtr<UE::NNE::IModelCPU> CreateModelCPU(const TObjectPtr<UNNEModelData> ModelData) override;
};

UCLASS()
class UNNERuntimeWasmGpu : public UObject, public INNERuntime
{
	GENERATED_BODY()

public:
	static FGuid GUID;
	static int32 Version;

	virtual ~UNNERuntimeWasmGpu() = default;

	virtual FString GetRuntimeName() const override;

	virtual ECanCreateModelDataStatus CanCreateModelData(const FString& FileType, TConstArrayView64<uint8> FileData, const TMap<FString, TConstArrayView64<uint8>>& AdditionalFileData, const FGuid& FileId, const ITargetPlatform* TargetPlatform) const override;
	virtual TSharedPtr<UE::NNE::FSharedModelData> CreateModelData(const FString& FileType, TConstArrayView64<uint8> FileData, const TMap<FString, TConstArrayView64<uint8>>& AdditionalFileData, const FGuid& FileId, const ITargetPlatform* TargetPlatform) override;
	virtual FString GetModelDataIdentifier(const FString& FileType, TConstArrayView64<uint8> FileData, const TMap<FString, TConstArrayView64<uint8>>& AdditionalFileData, const FGuid& FileId, const ITargetPlatform* TargetPlatform) const override;
};

UCLASS()
class UNNERuntimeWasmGpuRuntime : public UNNERuntimeWasmGpu, public INNERuntimeGPU, public INNERuntimeRDG
{
	GENERATED_BODY()

public:
	virtual ~UNNERuntimeWasmGpuRuntime() = default;

	virtual ECanCreateModelGPUStatus CanCreateModelGPU(const TObjectPtr<UNNEModelData> ModelData) const override;
	virtual TSharedPtr<UE::NNE::IModelGPU> CreateModelGPU(const TObjectPtr<UNNEModelData> ModelData) override;

	virtual ECanCreateModelRDGStatus CanCreateModelRDG(const TObjectPtr<UNNEModelData> ModelData) const override;
	virtual TSharedPtr<UE::NNE::IModelRDG> CreateModelRDG(const TObjectPtr<UNNEModelData> ModelData) override;
};
