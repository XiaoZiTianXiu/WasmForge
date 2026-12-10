// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "RHIDefinitions.h"

#if RHI_RAYTRACING

struct FRayTracingWPOInputs
{
	bool bHasValidRayTracingGeometry = true;
	bool bInstanced = false;
	bool bNaniteProxyMesh = false;
	bool bMaterialsUseWorldPositionOffset = false;
	bool bEvaluateWorldPositionOffset = false; // UPrimitiveComponent::bEvaluateWorldPositionOffset
	bool bEvaluateWorldPositionOffsetInRayTracing = false; // UStaticMeshComponent::bEvaluateWorldPositionOffsetInRayTracing

	// Whether the proxy supports instanced dynamic geometry. Used to populate bPerInstanceDynamicGeometryRefused.
	bool bSupportsPerInstanceDynamicGeometry = true;
};

struct FRayTracingWPOConfig
{
	bool bHasRayTracingRepresentation = false;
	bool bDynamicRayTracingGeometry = false;

	// Set when bDynamicRayTracingGeometry would've been true but was refused because the proxy cannot support it.
	bool bPerInstanceDynamicGeometryRefused = false;
};

ENGINE_API FRayTracingWPOConfig ResolveRayTracingWPOConfig(const FRayTracingWPOInputs& Inputs);

#endif // RHI_RAYTRACING
