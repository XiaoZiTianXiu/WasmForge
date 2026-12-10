// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"
#include "RHIDefinitions.h"
#include "RayTracingMeshDrawCommands.h"

#if RHI_RAYTRACING

// Forward declarations used in this header
struct FMeshBatch;
class FPrimitiveSceneProxy;
class FSceneViewFamily;
class FMaterial;
enum EBlendMode : int;

/** Describes what type of ray tracing we are doing. 
 * This is used to know which set of ray flags to use, and is also stored in the mesh command so we know when to invalidate them. */
enum class ERayTracingType : uint8
{
	RayTracing,
	PathTracing,
	LightMapTracing,
};

/** Compute the mask based on blend mode for different ray tracing mode */
RENDERER_API uint8 BlendModeToRayTracingInstanceMask(const EBlendMode BlendMode, bool bIsDitherMasked, bool bCastShadow, ERayTracingType RayTracingType);

void SetupRayTracingMeshCommand(FRayTracingMeshCommand& MeshCommand, const FMeshBatch& MeshBatch, const FMaterial& MaterialResource);

FRayTracingInstanceMaskAndFlags ComputeRayTracingInstanceMaskAndFlags(
	const FRayTracingCachedMeshCommandFlags& CachedMeshCommandFlags,
	bool bNaniteRayTracing,
	bool bIsHairStrands,
	const FPrimitiveSceneProxy& PrimitiveSceneProxy,
	ERayTracingType RayTracingType);

/** Returns true if the instance mask doesn't contain any opaque bits */
bool IsInstanceMaskTranslucent(uint8 InstanceMask, bool bIsHairStrands, ERayTracingType RayTracingType);

#endif
