// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ComputeFramework/ComputeGraph.h"
#include "OptimusShaderText.h"

#include "OptimusComputeGraph.generated.h"

enum class EMeshDeformerOutputBuffer : uint8;
class UOptimusDeformer;
class UOptimusNode;
class UOptimusGraphDataInterface;

UCLASS()
class UOptimusComputeGraph :
	public UComputeGraph
{
	GENERATED_BODY()

public:
	// UObject overrides
	void Serialize(FArchive& Ar) override;
	void PostLoad() override;

	// UComputeGraph overrides
	void OnKernelCompilationComplete(int32 InKernelIndex, FComputeKernelCompileResults const& InCompileResults) override;

	EMeshDeformerOutputBuffer GetOutputBuffers() const;
protected:
	// Lookup into Graphs array from the UComputeGraph kernel index.
	UPROPERTY()
	TArray<TSoftObjectPtr<const UOptimusNode>> KernelToNode;

	UOptimusGraphDataInterface* GetGraphDataInterfaceForPostLoadFixUp();
	bool HasHalfEdgeDataInterface() const;
	
	friend class UOptimusDeformer;
};
