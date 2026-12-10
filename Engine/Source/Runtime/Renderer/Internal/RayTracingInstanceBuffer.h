// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "RayTracingTypes.h"
#include "RHIUtilities.h"

#if RHI_RAYTRACING

struct FRayTracingGeometryInstance;

// The threadgroup size that must be used by compute shader processing FRayTracingInstanceGroup.
inline constexpr uint32 GRayTracingInstanceGroupSize = 64;

struct FRayTracingInstanceGroup
{
	uint32 BaseInstanceIndex : 30;
	uint32 bIncrementUserDataPerInstance : 1;
	uint32 bReuseInstance : 1;
};

static_assert(sizeof(FRayTracingInstanceGroup) == sizeof(uint32), "FRayTracingInstanceGroup is expected to be same size as uint32.");

struct FRayTracingInstanceGroupEntryRef
{
	uint32 GroupIndex;
	uint32 BaseIndexInGroup;
};

struct FRayTracingInstanceStreamData
{
	TConstArrayView<FRayTracingGeometryInstance> Instances;
	TBitArray<> VisibleInstances;

	FVector PreViewTranslation = FVector::ZeroVector;
	bool bUseLightingChannels = false;
	bool bForceOpaque = false;
	bool bDisableTriangleCull = false;

	uint32 NumGPUInstanceGroups = 0;
	uint32 NumCPUInstanceGroups = 0;
	uint32 NumGPUInstanceDescriptors = 0;
	uint32 NumCPUInstanceDescriptors = 0;

	uint32 NumTLASInstances = 0;
	uint32 NumTransformsToUpload = 0;

	// index of each instance geometry in ReferencedGeometries
	TArray<uint32> InstanceGeometryIndices;
	// base offset of each instance entries in the instance upload buffer
	TArray<uint32> BaseUploadBufferOffsets;
	// prefix sum of `Instance.NumTransforms` for all instances in this stream
	TArray<uint32> BaseInstancePrefixSum;
	// reference to corresponding instance group entry
	TArray<FRayTracingInstanceGroupEntryRef> InstanceGroupEntryRefs;

	// Unique list of geometries referenced by all instances in this stream.
	// Any referenced geometry is kept alive while the scene is alive.
	TArray<FRHIRayTracingGeometry*> ReferencedGeometries;
};

// Computes the upload buffer layout for the visible instances of one stream.
void BuildRayTracingInstanceStreamData(
	TConstArrayView<FRayTracingGeometryInstance> Instances,
	TBitArray<> VisibleInstances,
	FVector PreViewTranslation,
	bool bUseLightingChannels,
	bool bForceOpaque,
	bool bDisableTriangleCull,
	FRayTracingInstanceStreamData& OutData);

// Fills the upload buffers described by Data with instance descriptors. Transforms of CPU instances are copied to OutTransformData.
void FillRayTracingInstanceUploadBuffer(
	const FRayTracingInstanceStreamData& Data,
	TArrayView<FRayTracingInstanceGroup> OutInstanceGroupUploadData,
	TArrayView<FRayTracingInstanceDescriptor> OutInstanceUploadData,
	TArrayView<FVector4f> OutTransformData);

#endif // RHI_RAYTRACING
