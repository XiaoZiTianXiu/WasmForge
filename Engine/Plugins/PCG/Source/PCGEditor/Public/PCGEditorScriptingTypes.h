// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreTypes.h"
#include "PCGGraph.h"
#include "PCGVolume.h"
#include "AsyncFunctionResult/AsyncFunctionResult.h"
#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "StructUtils/InstancedStruct.h"
#include "UObject/ObjectMacros.h"
#include "PCGEditorScriptingTypes.generated.h"

USTRUCT(meta = (PythonType))
struct FPCGGraphInstanceInfo
{
	GENERATED_BODY()

	UPROPERTY(meta = (PythonReadOnly))
	TObjectPtr<APCGVolume> Actor = nullptr;

	UPROPERTY(meta = (PythonReadOnly))
	TObjectPtr<UPCGGraph> Graph = nullptr;
};

USTRUCT(meta = (PythonType))
struct FPCGParamDefinition
{
	GENERATED_BODY()

	UPROPERTY(meta = (PythonReadWrite))
	FName Name;

	UPROPERTY(meta = (PythonReadWrite))
	EPCGMetadataTypes Type = EPCGMetadataTypes::Unknown;

	UPROPERTY(meta = (PythonReadWrite))
	FString Description;

	UPROPERTY(meta = (PythonReadWrite))
	EPropertyBagContainerType ContainerType = EPropertyBagContainerType::None;

	UPROPERTY(meta = (PythonReadWrite))
	FString DefaultValueJson = TEXT("");
};

USTRUCT(meta = (PythonType))
struct FPCGPinInfo
{
	GENERATED_BODY()

	UPROPERTY(meta = (PythonReadOnly))
	FString Name;

	UPROPERTY(meta = (PythonReadOnly))
	FString Type;

	UPROPERTY(meta = (PythonReadOnly))
	FString Description;
};

USTRUCT(meta = (PythonType))
struct FPCGEdgeInfo
{
	GENERATED_BODY()

	UPROPERTY(meta = (PythonReadOnly))
	FString SrcNode;

	UPROPERTY(meta = (PythonReadOnly))
	FString SrcPin;

	UPROPERTY(meta = (PythonReadOnly))
	FString DestNode;

	UPROPERTY(meta = (PythonReadOnly))
	FString DestPin;
};

USTRUCT(meta = (PythonType))
struct FPCGNodeInfo
{
	GENERATED_BODY()

	UPROPERTY(meta = (PythonReadOnly))
	FString Name;

	UPROPERTY(meta = (PythonReadOnly))
	FString Path;

	UPROPERTY(meta = (PythonReadOnly))
	FString Position;

	UPROPERTY(meta = (PythonReadOnly))
	FString Title;

	UPROPERTY(meta = (PythonReadOnly))
	bool bEnabled = true;

	UPROPERTY(meta = (PythonReadOnly))
	FString Comment;

	UPROPERTY(meta = (PythonReadOnly))
	FString NodeType;

	UPROPERTY(meta = (PythonReadOnly))
	FInstancedPropertyBag ParamOverrides;
};

USTRUCT(meta = (PythonType))
struct FPCGGraphStructure
{
	GENERATED_BODY()

	UPROPERTY(meta = (PythonReadOnly))
	FString Name;

	UPROPERTY(meta = (PythonReadOnly))
	FString Description;

	UPROPERTY(meta = (PythonReadOnly))
	TArray<FPCGNodeInfo> Nodes;

	UPROPERTY(meta = (PythonReadOnly))
	TArray<FPCGEdgeInfo> Edges;
};

USTRUCT(meta = (PythonType))
struct FPCGGraphSchema
{
	GENERATED_BODY()

	UPROPERTY(meta = (PythonReadOnly))
	FString Name;

	UPROPERTY(meta = (PythonReadOnly))
	FString GraphParamsSchema;

	UPROPERTY(meta = (PythonReadOnly))
	TArray<FPCGPinInfo> InputPins;

	UPROPERTY(meta = (PythonReadOnly))
	TArray<FPCGPinInfo> OutputPins;
};

USTRUCT(meta = (PythonType))
struct FPCGNativeNodeSchema
{
	GENERATED_BODY()

	UPROPERTY(meta = (PythonReadOnly))
	FString Name;

	UPROPERTY(meta = (PythonReadOnly))
	FString Description;

	UPROPERTY(meta = (PythonReadOnly))
	FString PropertiesSchema;

	UPROPERTY(meta = (PythonReadOnly))
	TArray<FPCGPinInfo> InputPins;

	UPROPERTY(meta = (PythonReadOnly))
	TArray<FPCGPinInfo> OutputPins;
};

USTRUCT(BlueprintType, meta = (BlueprintInternalUseOnly = "true"))
struct FPCGNodeExecutionMessage
{
	GENERATED_BODY()

	UPROPERTY(meta = (PythonReadOnly))
	FString Message;

	UPROPERTY(meta = (PythonReadOnly))
	FString Severity;

	UPROPERTY(meta = (PythonReadOnly))
	FString ReporterNode;
};

UCLASS()
class UPCGExecuteGraphInstanceAsyncResult : public UAsyncFunctionResult
{
	GENERATED_BODY()

public:
	bool SetValue(TArray<FPCGNodeExecutionMessage>&& InValue) { return MaybeBroadcastSuccessfulCompletion(MoveTemp(InValue), Value); }

	UPROPERTY(BlueprintReadOnly, Category = "PCG")
	TArray<FPCGNodeExecutionMessage> Value;
};
