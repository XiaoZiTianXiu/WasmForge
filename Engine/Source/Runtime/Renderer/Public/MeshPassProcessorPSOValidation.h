// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/*=============================================================================
	MeshPassProcessorPSOValidation.h: Renderer-side PSO precache validation helpers.
	These live in the Renderer module because they depend on
	FGraphicsMinimalPipelineStateInitializer / FMinimalBoundShaderStateInput
=============================================================================*/

#pragma once

#include "CoreMinimal.h"
#include "PSOPrecacheValidation.h"

#if PSO_PRECACHING_VALIDATE

class FGraphicsMinimalPipelineStateInitializer;
struct FMinimalBoundShaderStateInput;
class FMaterial;
class FVertexFactoryType;
class FPrimitiveSceneProxy;

namespace PSOCollectorStats
{
	/**
	 * Create a shaders-only initializer where all state except for shaders is removed from the given initializer.
	 */
	RENDERER_API extern FGraphicsMinimalPipelineStateInitializer GetShadersOnlyInitializer(const FGraphicsMinimalPipelineStateInitializer& Initializer);

	/**
	 * Apply a custom mask to the given initializer removing some state.
	 */
	RENDERER_API extern FGraphicsMinimalPipelineStateInitializer PatchMinimalPipelineStateToCheck(const FGraphicsMinimalPipelineStateInitializer& Initializer);

	/**
	 * Compute the hash of a minimal graphics PSO initializer to be used by PSO precaching validation.
	 */
	RENDERER_API extern uint64 GetPSOPrecacheHash(const FGraphicsMinimalPipelineStateInitializer& Initializer);

	/**
	 * Draw-time equivalent of GetShaderPreloadHash(FShaderPreloadData): reads the cooked FShaderHash off
	 * each shader-map resource in the minimal bound shader state (no RHI shader materialization) and
	 * combines them with the same recipe, so producer and consumer keys agree in preload mode.
	 */
	RENDERER_API extern uint64 GetShaderPreloadHash(const FMinimalBoundShaderStateInput& BoundShaderState);

	/**
	 * Check if the ShaderOnly PSO is precached and if not log information.
	 */
	RENDERER_API extern void CheckShaderOnlyStateInCache(const FGraphicsMinimalPipelineStateInitializer& Initializer, const FMaterial& Material, const FVertexFactoryType* VFType, const FPrimitiveSceneProxy* PrimitiveSceneProxy, int32 PSOCollectorIndex);

	/**
	 * Check if the minimal graphics PSO is precached and if not log information.
	 */
	RENDERER_API extern void CheckMinimalPipelineStateInCache(const FGraphicsMinimalPipelineStateInitializer& Initializer, const FMaterial& Material, const FVertexFactoryType* VFType, const FPrimitiveSceneProxy* PrimitiveSceneProxy, int32 PSOCollectorIndex);
}

/**
 * Log a shaders-only PSO precache miss for the preload path. Lives in Renderer because it reads the
 * minimal bound shader state directly (avoiding RHI shader materialization). Reuses the shared Engine
 * formatting helpers (LogGeneralPSOMissInfo / LogMaterialPSOPrecacheRequestData).
 */
RENDERER_API extern void LogPSOMissInfoShadersOnly(
	const FGraphicsMinimalPipelineStateInitializer& GraphicsPSOInitializer,
	EPSOPrecacheResult PrecacheResult,
	const FMaterial* Material,
	const FVertexFactoryType* VFType,
	const FPrimitiveSceneProxy* PrimitiveSceneProxy,
	EPSOPrecacheType PSOPrecacheType,
	int32 PSOCollectorIndex,
	uint64 ShadersOnlyPSOInitializerHash);

#endif // PSO_PRECACHING_VALIDATE
