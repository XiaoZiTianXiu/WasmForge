// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "PCGToolsetCustomTypes.h"
#include "ToolsetRegistry/UToolsetRegistry.h"
#include "PCGSpatialToolset.generated.h"

UCLASS(BlueprintType)
class UPCGSpatialToolset : public UToolsetDefinition
{
	GENERATED_BODY()

public:
	// Graph -----------------------------------------------------------------------------------------------------------
	/**
	 * Runs an instant PCG graph with the specified parameters.
	 * Returns an asynchronous result containing execution messages.
	 *
	 * @param Graph - The PCG graph to execute
	 * @param Params - Key-value parameters to pass to the graph
	 * @return Array of per-node execution messages emitted while running the graph (empty on success with no issues).
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Execute"), Category = "PCG|Graph")
	static UPCGExecuteGraphInstanceAsyncResult* RunPCGInstantGraph(UPCGGraph* Graph, const TMap<FString, FString>& Params);
};
