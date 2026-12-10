// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "RenderGraphDefinitions.h"
#include "RHIUtilities.h"
#include "RayTracingTypes.h"
#include "Templates/PimplPtr.h"
#include "CoreMinimal.h"

#if RHI_RAYTRACING

class FGPUScene;
class FGPUSceneResourceParametersRHI;
class FRDGBuilder;
struct FRayTracingCullingParameters;
struct FDFVector3;

struct FRayTracingGeometryInstance;

struct FRayTracingInstanceStreamData;

struct FRayTracingInstanceBufferBuilderInitializer
{
	TConstArrayView<FRayTracingGeometryInstance> Instances;
	TBitArray<> VisibleInstances;
	FVector PreViewTranslation;
	bool bUseLightingChannels = false;
	bool bForceOpaque = false;
	bool bDisableTriangleCull = false;
};

struct FRayTracingInstanceBufferBuildParams
{
	FRDGBufferUAVRef InstancesUAV = nullptr;
	FRDGBufferUAVRef HitGroupContributionsUAV = nullptr;
	FRDGBufferUAVRef InstanceExtraDataUAV = nullptr;
	uint32 MaxNumInstances = 0;
	const FGPUScene* GPUScene = nullptr;
	const FRayTracingCullingParameters* CullingParameters = nullptr;
	uint32 BaseOutputInstanceIndex = 0; // Ignored when bCompactOutput is true
	bool bCompactOutput = false;

	// Range reserved at the end of the output buffer for instances whose existence is only known on the GPU.
	FRDGBufferUAVRef AppendInstanceAllocatorUAV = nullptr;
	uint32 AppendBaseOutputInstanceIndex = 0; // Ignored when bCompactOutput is true
	uint32 MaxAppendInstances = 0;

	FRDGBufferUAVRef OutputStatsUAV = nullptr;
	uint32 OutputStatsOffset = 0;
	ERDGPassFlags ComputePassFlags = ERDGPassFlags::Compute;
};

class FRayTracingInstanceBufferBuilder
{
public:

	RENDERER_API FRayTracingInstanceBufferBuilder();

	RENDERER_API void Init(TConstArrayView<FRayTracingGeometryInstance> InInstances, FVector InPreViewTranslation);
	RENDERER_API void Init(FRayTracingInstanceBufferBuilderInitializer Initializer);

	RENDERER_API void FillRayTracingInstanceUploadBuffer(FRDGBuilder& GraphBuilder);
	RENDERER_API void FillAccelerationStructureAddressesBuffer(FRDGBuilder& GraphBuilder);

	RENDERER_API void BuildRayTracingInstanceBuffer(FRDGBuilder& GraphBuilder, const FRayTracingInstanceBufferBuildParams& Params);

	UE_DEPRECATED(5.9, "Use the FRDGBuilder overload instead.")
	RENDERER_API void FillRayTracingInstanceUploadBuffer(FRHICommandList& RHICmdList);
	UE_DEPRECATED(5.9, "Use the FRDGBuilder overload instead.")
	RENDERER_API void FillAccelerationStructureAddressesBuffer(FRHICommandList& RHICmdList);

	UE_DEPRECATED(5.9, "Use the FRDGBuilder overload instead.")
	RENDERER_API void BuildRayTracingInstanceBuffer(
		FRHICommandList& RHICmdList,
		const FGPUScene* GPUScene,
		const FGPUSceneResourceParametersRHI* GPUSceneParameters,
		const FRayTracingCullingParameters* CullingParameters,
		FRHIUnorderedAccessView* InstancesUAV,
		FRHIUnorderedAccessView* HitGroupContributionsUAV,
		uint32 MaxNumInstances,
		FRHIShaderResourceView* NaniteBLASDataSRV,
		bool bCompactOutput,
		FRHIUnorderedAccessView* OutputStatsUAV,
		uint32 OutputStatsOffset,
		FRHIUnorderedAccessView* InstanceExtraDataUAV);

	RENDERER_API uint32 GetMaxNumInstances() const;

	RENDERER_API TConstArrayView<FRHIRayTracingGeometry*> GetReferencedGeometries() const;
	
	RENDERER_API TArrayView<uint32> GetInstanceGeometryIndices();
	RENDERER_API TConstArrayView<uint32> GetInstanceGeometryIndices() const;

	UE_DEPRECATED(6.0, "Should no longer be used.")
	RENDERER_API TConstArrayView<uint32> GetBaseInstancePrefixSum() const;

private:

	TPimplPtr<FRayTracingInstanceStreamData> Data;

	FBufferRHIRef InstanceGroupUploadBuffer;
	FShaderResourceViewRHIRef InstanceGroupUploadSRV;

	FBufferRHIRef InstanceUploadBuffer;
	FShaderResourceViewRHIRef InstanceUploadSRV;

	FBufferRHIRef TransformUploadBuffer;
	FShaderResourceViewRHIRef TransformUploadSRV;

	FByteAddressBuffer AccelerationStructureAddressesBuffer;
};

#endif // RHI_RAYTRACING
