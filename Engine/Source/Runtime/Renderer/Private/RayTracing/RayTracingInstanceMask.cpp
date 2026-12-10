// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RayTracingInstanceMask.h"

#if RHI_RAYTRACING

#include "DataDrivenShaderPlatformInfo.h"
#include "RayTracingDefinitions.h"
#include "PathTracingDefinitions.h"
#include "PrimitiveSceneProxy.h"
#include "Materials/MaterialRenderProxy.h"
#include "MeshPassProcessor.h"
#include "ScenePrivate.h"
#include "Rendering/NaniteResources.h"

namespace {

// Helper class so we can refer to both RAY_TRACING_MASK_* and PATH_TRACING_MASK_* in a unified way within this file
enum class ERayTracingInstanceMaskType : uint8
{
	// General mask type for primary and secondary rays
	Opaque,
	Translucent,

	// Mask types for shadow rays
	OpaqueShadow,
	NonOpaqueShadow,

	// Geometry specific ray types
	HairStrands,

	// Special purpose ray types
	FirstPersonWorldSpaceRepresentation,

	// Ray types according to illumination type
	VisibleInPrimaryRay,
	VisibleInIndirectRay,
	VisibleInPrimaryOrIndirectRay,
	VisibleInReflectionRay,

};

} // anonymous namespace

static uint8 ComputeRayTracingInstanceMask(ERayTracingInstanceMaskType MaskType, ERayTracingType RayTracingType)
{
	if (RayTracingType == ERayTracingType::RayTracing)
	{
		switch (MaskType)
		{
		case ERayTracingInstanceMaskType::Opaque:
			return RAY_TRACING_MASK_OPAQUE | RAY_TRACING_MASK_OPAQUE_GI | RAY_TRACING_MASK_OPAQUE_REFLECTION;
		case ERayTracingInstanceMaskType::Translucent:
			return RAY_TRACING_MASK_TRANSLUCENT;
		case ERayTracingInstanceMaskType::OpaqueShadow:
			return RAY_TRACING_MASK_OPAQUE_SHADOW;
		case ERayTracingInstanceMaskType::NonOpaqueShadow:
			return RAY_TRACING_MASK_NON_OPAQUE_SHADOW;
		case ERayTracingInstanceMaskType::HairStrands:
			return RAY_TRACING_MASK_HAIR_STRANDS | RAY_TRACING_MASK_NON_OPAQUE_SHADOW;
		case ERayTracingInstanceMaskType::FirstPersonWorldSpaceRepresentation:
			return RAY_TRACING_MASK_OPAQUE_FP_WORLD_SPACE;
		case ERayTracingInstanceMaskType::VisibleInPrimaryRay:
			return RAY_TRACING_MASK_OPAQUE;
		case ERayTracingInstanceMaskType::VisibleInIndirectRay:
			return RAY_TRACING_MASK_OPAQUE_GI;
		case ERayTracingInstanceMaskType::VisibleInPrimaryOrIndirectRay:
			return RAY_TRACING_MASK_TRANSLUCENT | RAY_TRACING_MASK_HAIR_STRANDS;
		case ERayTracingInstanceMaskType::VisibleInReflectionRay:
			return RAY_TRACING_MASK_OPAQUE_REFLECTION;
		default:
			break;
		}
	}
	else if (RayTracingType == ERayTracingType::PathTracing ||
			 RayTracingType == ERayTracingType::LightMapTracing)
	{
		switch (MaskType)
		{
		case ERayTracingInstanceMaskType::Opaque:
			return PATHTRACER_MASK_CAMERA_OPAQUE | PATHTRACER_MASK_INDIRECT_OPAQUE | PATHTRACER_MASK_REFLECTION_OPAQUE | PATHTRACER_MASK_SSS_RANDOM_WALK;
		case ERayTracingInstanceMaskType::Translucent:
			return PATHTRACER_MASK_CAMERA_TRANSLUCENT | PATHTRACER_MASK_INDIRECT_TRANSLUCENT | PATHTRACER_MASK_REFLECTION_TRANSLUCENT | PATHTRACER_MASK_SSS_RANDOM_WALK;
		case ERayTracingInstanceMaskType::OpaqueShadow:
		case ERayTracingInstanceMaskType::NonOpaqueShadow:
			return PATHTRACER_MASK_SHADOW;
		case ERayTracingInstanceMaskType::FirstPersonWorldSpaceRepresentation:
			return PATHTRACER_MASK_IGNORE;
		case ERayTracingInstanceMaskType::HairStrands:
			return PATHTRACER_MASK_CAMERA_OPAQUE | PATHTRACER_MASK_INDIRECT_OPAQUE | PATHTRACER_MASK_REFLECTION_OPAQUE | PATHTRACER_MASK_SHADOW;
		case ERayTracingInstanceMaskType::VisibleInPrimaryRay:
			return PATHTRACER_MASK_CAMERA_OPAQUE | PATHTRACER_MASK_CAMERA_TRANSLUCENT;
		case ERayTracingInstanceMaskType::VisibleInIndirectRay:
			return PATHTRACER_MASK_INDIRECT_OPAQUE | PATHTRACER_MASK_INDIRECT_TRANSLUCENT;
		case ERayTracingInstanceMaskType::VisibleInPrimaryOrIndirectRay:
			return PATHTRACER_MASK_IGNORE;
		case ERayTracingInstanceMaskType::VisibleInReflectionRay:
			return PATHTRACER_MASK_REFLECTION_OPAQUE | PATHTRACER_MASK_REFLECTION_TRANSLUCENT;
		default:
			break;
		}
	}
	checkNoEntry();
	return 0;
}

uint8 BlendModeToRayTracingInstanceMask(const EBlendMode BlendMode, bool bIsDitherMasked, bool bCastShadow, ERayTracingType RayTracingType)
{
	ERayTracingInstanceMaskType MaskTypePrimary = ERayTracingInstanceMaskType::Opaque;
	ERayTracingInstanceMaskType MaskTypeShadows = ERayTracingInstanceMaskType::OpaqueShadow;

	const bool bIsOpaqueOrMasked = IsOpaqueOrMaskedBlendMode(BlendMode);

	// RayTracing treats dithered masked materials the same as regular masked materials for speed
	// PathTracing/LightmapTracing both upgrade dithered masking to translucent internally and therefore need to take them with those bits
	if ((RayTracingType == ERayTracingType::RayTracing && !bIsOpaqueOrMasked) ||
		(RayTracingType != ERayTracingType::RayTracing && (!bIsOpaqueOrMasked || bIsDitherMasked)))
	{
		MaskTypePrimary = ERayTracingInstanceMaskType::Translucent;
		MaskTypeShadows = ERayTracingInstanceMaskType::NonOpaqueShadow;
	}

	return ComputeRayTracingInstanceMask(MaskTypePrimary, RayTracingType) |	(bCastShadow ? ComputeRayTracingInstanceMask(MaskTypeShadows, RayTracingType) : 0);
}

namespace {

/** Util struct and function to derive mask related info from scene proxy*/
struct FSceneProxyRayTracingMaskInfo
{
	bool bVisibleToCamera = false;
	bool bVisibleToShadow = false;
	bool bVisibleToIndirect = false;
	bool bVisibleToReflections = false;
	bool bIsFirstPersonWorldSpaceRepresentation = false;
	ERayTracingType RayTracingType = ERayTracingType::RayTracing;

    void ApplyToMask(uint8& Mask) const
    {
        if (!bVisibleToCamera)
        {
            // If the object is not visible to camera, remove all direct visibility bits.
            Mask &= ~ComputeRayTracingInstanceMask(ERayTracingInstanceMaskType::VisibleInPrimaryRay, RayTracingType);
        }

        if (!bVisibleToIndirect)
        {
            // If the object does not affect indirect lighting, remove all indirect bits.
            Mask &= ~ComputeRayTracingInstanceMask(ERayTracingInstanceMaskType::VisibleInIndirectRay, RayTracingType);
        }

		if (!bVisibleToCamera && !bVisibleToIndirect)
		{
			// Clear bits that need to stay set as long as the object is visible to either primary or indirect (i.e. these bits can only be cleared when invisible in both).
			Mask &= ~ComputeRayTracingInstanceMask(ERayTracingInstanceMaskType::VisibleInPrimaryOrIndirectRay, RayTracingType);
		}

        if (!bVisibleToReflections)
        {
            // If the object does not affect reflections, remove all reflection bits.
            Mask &= ~ComputeRayTracingInstanceMask(ERayTracingInstanceMaskType::VisibleInReflectionRay, RayTracingType);
        }

        if (!bVisibleToShadow)
        {
            // Not casting shadows, remove any set shadow flags
            Mask &= ~(
                ComputeRayTracingInstanceMask(ERayTracingInstanceMaskType::OpaqueShadow, RayTracingType) |
                ComputeRayTracingInstanceMask(ERayTracingInstanceMaskType::NonOpaqueShadow, RayTracingType)
            );
        }

        if (bIsFirstPersonWorldSpaceRepresentation)
        {
            const uint8 OpaqueMaskType = 
                ComputeRayTracingInstanceMask(ERayTracingInstanceMaskType::Opaque, RayTracingType) |
                ComputeRayTracingInstanceMask(ERayTracingInstanceMaskType::OpaqueShadow, RayTracingType);
            const bool bIsOpaque = (Mask & OpaqueMaskType) != 0;
            // Tag world space representations of first person meshes so rays originating from first person meshes can skip them.
            // We currently only support opaque world space representations of first person objects, so set the mask to 0 otherwise.
            Mask = bIsOpaque ? ComputeRayTracingInstanceMask(ERayTracingInstanceMaskType::FirstPersonWorldSpaceRepresentation, RayTracingType) : 0;
        }
    }
};

FSceneProxyRayTracingMaskInfo GetSceneProxyRayTracingMaskInfo(const FPrimitiveSceneProxy& PrimitiveSceneProxy, ERayTracingType RayTracingType)
{
	FSceneProxyRayTracingMaskInfo MaskInfo = {};
	MaskInfo.RayTracingType = RayTracingType;

	if (PrimitiveSceneProxy.IsRayTracingFarField())
	{
		MaskInfo.bVisibleToCamera = true;
		MaskInfo.bVisibleToShadow = true;
		MaskInfo.bVisibleToIndirect = true;
	}
	else if (PrimitiveSceneProxy.IsDrawnInGame())
	{
		MaskInfo.bVisibleToCamera = true;
		MaskInfo.bVisibleToShadow = true;
		MaskInfo.bVisibleToIndirect = PrimitiveSceneProxy.AffectsDynamicIndirectLighting();
	}
	else
	{
		MaskInfo.bVisibleToCamera = false;
		MaskInfo.bVisibleToShadow = PrimitiveSceneProxy.CastsHiddenShadow();
		MaskInfo.bVisibleToIndirect = PrimitiveSceneProxy.AffectsIndirectLightingWhileHidden();
	}

	MaskInfo.bVisibleToReflections = MaskInfo.bVisibleToIndirect && PrimitiveSceneProxy.IsVisibleInReflections();
	MaskInfo.bIsFirstPersonWorldSpaceRepresentation = PrimitiveSceneProxy.IsFirstPersonWorldSpaceRepresentation();

	return MaskInfo;
}

} // anonymous namespace

void SetupRayTracingMeshCommand(FRayTracingMeshCommand& MeshCommand, const FMeshBatch& MeshBatch, const FMaterial& MaterialResource)
{
	const FVertexFactory* VertexFactory = MeshBatch.VertexFactory;

	MeshCommand.bCastRayTracedShadows = MeshBatch.CastRayTracedShadow && MaterialResource.CastsRayTracedShadows() && !IsAdditiveBlendMode(MaterialResource);
	MeshCommand.bOpaque = IsOpaqueBlendMode(MaterialResource);
	MeshCommand.bAlphaMasked = IsMaskedBlendMode(MaterialResource); // Used by Lumen only
	MeshCommand.bDitherMasked = MaterialResource.IsDitherMasked();
	MeshCommand.bIsTranslucent = IsTranslucentBlendMode(MaterialResource);
	MeshCommand.bDecal = MaterialResource.IsDeferredDecal();
	MeshCommand.bIsSky = MaterialResource.IsSky();
	MeshCommand.bTwoSided = MaterialResource.IsTwoSided() || MeshBatch.bDisableBackfaceCulling || MeshBatch.bForceTwoSidedInRayTracing;
	MeshCommand.bNaniteRayTracing = VertexFactory->GetType()->SupportsNaniteRendering();
	MeshCommand.bProceduralPrimitive = VertexFactory->GetType()->SupportsRayTracingProceduralPrimitive() && FDataDrivenShaderPlatformInfo::GetSupportsRayTracingProceduralPrimitive(GMaxRHIShaderPlatform);

	// MeshBatch.ReverseCulling is generally not what we want as the value could be set including the transform's orientation.
	// This is because cached mesh commands are shared with rasterization.
	// For ray tracing, only the user decision of wanting reversed culling matters, so the flag is derived from FPrimitiveSceneProxy::IsCullingReversedByComponent() when setting up the instance later.
}

FRayTracingInstanceMaskAndFlags ComputeRayTracingInstanceMaskAndFlags(
	const FRayTracingCachedMeshCommandFlags& CachedMeshCommandFlags,
	bool bNaniteRayTracing,
	bool bIsHairStrands,
	const FPrimitiveSceneProxy& PrimitiveSceneProxy,
	ERayTracingType RayTracingType)
{
	FRayTracingInstanceMaskAndFlags MaskAndFlags;

	if (CachedMeshCommandFlags.bAnySegmentsOpaque || CachedMeshCommandFlags.bAnySegmentsAlphaMasked)
	{
		MaskAndFlags.Mask |= ComputeRayTracingInstanceMask(ERayTracingInstanceMaskType::Opaque, RayTracingType);
	}

	if (CachedMeshCommandFlags.bAnySegmentsTranslucent)
	{
		MaskAndFlags.Mask |= ComputeRayTracingInstanceMask(ERayTracingInstanceMaskType::Translucent, RayTracingType);
	}

	if (CachedMeshCommandFlags.bAnySegmentsOpaqueCastShadow || CachedMeshCommandFlags.bAnySegmentsAlphaMaskedCastShadow)
	{
		MaskAndFlags.Mask |= ComputeRayTracingInstanceMask(ERayTracingInstanceMaskType::OpaqueShadow, RayTracingType);
	}

	if (CachedMeshCommandFlags.bAnySegmentsTranslucentCastShadow)
	{
		MaskAndFlags.Mask |= ComputeRayTracingInstanceMask(ERayTracingInstanceMaskType::NonOpaqueShadow, RayTracingType);
	}

	if (RayTracingType == ERayTracingType::RayTracing)
	{
		// RayTracing treats dithered masked materials the same as regular masked materials for speed
		if (CachedMeshCommandFlags.bAnySegmentsDitherMasked)
		{
			MaskAndFlags.Mask |= ComputeRayTracingInstanceMask(ERayTracingInstanceMaskType::Opaque, RayTracingType);
		}
		if (CachedMeshCommandFlags.bAnySegmentsDitherMaskedCastShadow)
		{
			MaskAndFlags.Mask |= ComputeRayTracingInstanceMask(ERayTracingInstanceMaskType::OpaqueShadow, RayTracingType);
		}
	}
	else
	{
		// PathTracing/LightmapTracing both upgrade dithered masking to translucent internally and therefore need to take them with those bits
		if (CachedMeshCommandFlags.bAnySegmentsDitherMasked)
		{
			MaskAndFlags.Mask |= ComputeRayTracingInstanceMask(ERayTracingInstanceMaskType::Translucent, RayTracingType);
		}
		if (CachedMeshCommandFlags.bAnySegmentsDitherMaskedCastShadow)
		{
			MaskAndFlags.Mask |= ComputeRayTracingInstanceMask(ERayTracingInstanceMaskType::NonOpaqueShadow, RayTracingType);
		}
	}

	const FSceneProxyRayTracingMaskInfo MaskInfo = GetSceneProxyRayTracingMaskInfo(PrimitiveSceneProxy, RayTracingType);

	// combine CachedMeshCommandFlags and MaskInfo.bVisibleToShadow before calculating bForceOpaque and InstanceMask for hair strands below
	const bool bAllSegmentsCastShadow = MaskInfo.bVisibleToShadow && CachedMeshCommandFlags.bAllSegmentsCastShadow;
	const bool bAnySegmentsCastShadow = MaskInfo.bVisibleToShadow && CachedMeshCommandFlags.bAnySegmentsCastShadow;

	// Run AHS for alpha masked and meshes with only some sections casting shadows, which require per mesh section filtering in AHS
	bool bForceOpaque = CachedMeshCommandFlags.bAllSegmentsOpaque && (bAllSegmentsCastShadow || !bAnySegmentsCastShadow);

	if (bIsHairStrands)
	{
		// Reset all hair strands bits "on"
		MaskAndFlags.Mask = ComputeRayTracingInstanceMask(ERayTracingInstanceMaskType::HairStrands, RayTracingType);

		if (!bAnySegmentsCastShadow)
		{
			// If none of the segments cast shadows, remove any shadow flags set as a side-effect of ERayTracingInstanceMaskType::HairStrands
			MaskAndFlags.Mask &= ~(
				ComputeRayTracingInstanceMask(ERayTracingInstanceMaskType::OpaqueShadow, RayTracingType) |
				ComputeRayTracingInstanceMask(ERayTracingInstanceMaskType::NonOpaqueShadow, RayTracingType)
				);
		}

		bForceOpaque = true;
	}

	MaskInfo.ApplyToMask(MaskAndFlags.Mask);

	MaskAndFlags.Flags = ERayTracingInstanceFlags::None;
	if (bForceOpaque)
	{
		MaskAndFlags.Flags |= ERayTracingInstanceFlags::ForceOpaque;
	}
	if (CachedMeshCommandFlags.bTwoSided)
	{
		MaskAndFlags.Flags |= ERayTracingInstanceFlags::TriangleCullDisable;
	}
	if (PrimitiveSceneProxy.IsCullingReversedByComponent())
	{
		MaskAndFlags.Flags |= ERayTracingInstanceFlags::TriangleCullReverse;
	}
	if (bNaniteRayTracing)
	{
		MaskAndFlags.Flags |= ERayTracingInstanceFlags::NaniteRayTracing;
	}

	return MaskAndFlags;
}

bool IsInstanceMaskTranslucent(uint8 InstanceMask, bool bIsHairStrands, ERayTracingType RayTracingType)
{
	if (bIsHairStrands)
	{
		return false;
	}

	check(RayTracingType != ERayTracingType::RayTracing || (InstanceMask & RAY_TRACING_MASK_HAIR_STRANDS) == 0);

	const uint8 OpaqueMask = ComputeRayTracingInstanceMask(ERayTracingInstanceMaskType::Opaque, RayTracingType)
		| ComputeRayTracingInstanceMask(ERayTracingInstanceMaskType::OpaqueShadow, RayTracingType)
		| ComputeRayTracingInstanceMask(ERayTracingInstanceMaskType::FirstPersonWorldSpaceRepresentation, RayTracingType);
	return InstanceMask != 0 && (InstanceMask & OpaqueMask) == 0;
}

#endif
