// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

/*================================================================================================
	RayTracingDebugTypes.h: used in ray tracing shaders and C++ code to define common types
	!!! Changing this file requires recompilation of the engine !!!
=================================================================================================*/

#ifdef __cplusplus
#define UINT32_TYPE uint32
#define UINT64_TYPE uint64
#else
#define UINT32_TYPE uint
#define UINT64_TYPE uint64_t
#endif

struct FRayTracingInstanceDebugData
{
	UINT32_TYPE Flags;
	UINT32_TYPE ProxyHash;
	UINT64_TYPE GeometryAddress;
	UINT32_TYPE RayTracingGroupId;
	// Keeps the stride a multiple of 8 so the C++ and HLSL layouts match.
	UINT32_TYPE Padding;

#ifdef __cplusplus
	FRayTracingInstanceDebugData()
		: Flags(0)
		, ProxyHash(0)
		, GeometryAddress(0)
		, RayTracingGroupId(UINT32_MAX)
		, Padding(0)
	{}
#endif
};

// Values of FRayTracingInstanceExtraData::NaniteAssemblyTransformIndex that are not hierarchy assembly transform indices.
#define RAY_TRACING_INSTANCE_NANITE_ASSEMBLY_NONE	0xFFFFFFFFu	// Not a Nanite assembly instance (or not known, e.g. not written by the Nanite instance builder).
#define RAY_TRACING_INSTANCE_NANITE_ASSEMBLY_BASE	0xFFFFFFFEu	// Base (non-part) geometry of a Nanite assembly.

struct FRayTracingInstanceExtraData
{
	UINT32_TYPE SceneInstanceIndex;
	UINT32_TYPE GPUSceneInstanceId;
	// Hierarchy assembly transform index of the Nanite assembly part this TLAS instance represents (CLAS mode only), or one of RAY_TRACING_INSTANCE_NANITE_ASSEMBLY_*.
	UINT32_TYPE NaniteAssemblyTransformIndex;

#ifdef __cplusplus
	FRayTracingInstanceExtraData()
		: SceneInstanceIndex(-1)
		, GPUSceneInstanceId(-1)
		, NaniteAssemblyTransformIndex(RAY_TRACING_INSTANCE_NANITE_ASSEMBLY_NONE)
	{}
#endif
};

struct FRayTracingPickingFeedback
{
	// Hit data
	UINT32_TYPE InstanceIndex;
	UINT32_TYPE GeometryIndex;
	UINT32_TYPE TriangleIndex;

	// Geometry data
	UINT64_TYPE GeometryAddress; // TODO: Usage GeometryHandle instead

	// Instance data
	UINT32_TYPE InstanceId;
	UINT32_TYPE Mask;
	UINT32_TYPE InstanceContributionToHitGroupIndex;
	UINT32_TYPE Flags;

#ifdef __cplusplus
	FRayTracingPickingFeedback()
		: InstanceIndex(0xFFFFFFFF)
		, GeometryAddress(0xFFFFFFFFFFFFFFFF)
	{}
#endif
};

struct FRayTracingHitStatsEntry
{
	UINT32_TYPE PrimitiveID;
	UINT32_TYPE Count;

#ifdef __cplusplus
	FRayTracingHitStatsEntry()
	{}
#endif
};

#undef UINT32_TYPE
#undef UINT64_TYPE
