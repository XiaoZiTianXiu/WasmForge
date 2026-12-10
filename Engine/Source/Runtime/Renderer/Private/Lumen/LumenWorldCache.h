// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "RenderGraphFwd.h"
#include "ShaderParameterMacros.h"

class FRHIRayTracingShader;
class FSceneViewFamily;
class FViewInfo;
struct FLumenSceneFrameTemporaries;
struct FShaderCompilerEnvironment;
enum EShaderPlatform : uint16;

BEGIN_SHADER_PARAMETER_STRUCT(FLumenWorldCacheParameters, )
	SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint>, LumenWorldCacheHashTable)
	SHADER_PARAMETER_RDG_BUFFER_SRV(Buffer<uint>, LumenWorldCacheHeader)
	SHADER_PARAMETER_RDG_BUFFER_SRV(Buffer<float3>, LumenWorldCacheLighting)
	SHADER_PARAMETER(uint32, LumenWorldCacheMaxEntries)
	SHADER_PARAMETER(uint32, LumenWorldCacheHashToIndexShift)
	SHADER_PARAMETER(float, LumenWorldCacheCellSize)
	SHADER_PARAMETER(float, LumenWorldCachePreExposure)
	SHADER_PARAMETER(float, LumenWorldCacheOneOverPreExposure)
	SHADER_PARAMETER(FVector3f, LumenWorldCacheQuantizationError)
	SHADER_PARAMETER(FVector3f, LumenWorldCacheOriginOffset)
	SHADER_PARAMETER(FIntVector, LumenWorldCacheSnappedCameraCellCoord)
	SHADER_PARAMETER(FVector3f, LumenWorldCacheSnappedCameraTranslatedWorldPosition)
	SHADER_PARAMETER(uint32, LumenWorldCacheFilterLookup)
END_SHADER_PARAMETER_STRUCT()

// Per-view frame temporary data
class FLumenWorldCacheViewContext
{
public:
	const FViewInfo* View = nullptr;

	FRDGBufferRef HashTable = nullptr;
	FRDGBufferRef Header = nullptr;
	FRDGBufferRef Lighting = nullptr;
	FRDGBufferRef Accumulation = nullptr;

	uint32 MaxEntries = 0;
	uint32 MaxEntriesLog2 = 0;
	float CellSize = 1.0f;

	FVector CacheOrigin = FVector::ZeroVector;
	FVector LastUpdateCacheOrigin = FVector::ZeroVector;

	// Positions snapped to the MinClipmap level grid, used to avoid LWC precision issues in shaders
	FVector SnappedCameraPosition = FVector::ZeroVector;
	FIntVector SnappedCameraCellCoord = FIntVector::ZeroValue;

	bool bFrozen = false;
};

namespace LumenWorldCache
{
	bool ShouldCompileShaders(EShaderPlatform ShaderPlatform);

	bool IsEnabled(const FSceneViewFamily& ViewFamily);

	void PrepareHardwareRayTracing(const FViewInfo& View, TArray<FRHIRayTracingShader*>& OutRayGenShaders);

	void SetSamplingParameters(
		FRDGBuilder& GraphBuilder,
		const FViewInfo& View,
		int32 ViewIndex,
		const FLumenSceneFrameTemporaries& FrameTemporaries,
		FLumenWorldCacheParameters& OutParameters);
}
