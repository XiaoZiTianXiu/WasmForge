// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#ifdef __cplusplus
#define UINT32_TYPE uint32
#define UINT64_TYPE uint64
#else
#define UINT32_TYPE uint
#define UINT64_TYPE uint64_t
#endif

#define NANITE_RAYTRACING_CUT_REQUEST_INDEX_BITS	32
#define NANITE_RAYTRACING_CLUSTER_COUNT_NOT_EMITTED (~0U)

// --- Stats ---------------------------------------------------------------------------------------------------------

#define NANITERT_STAT_BLAS_BUILD_COUNT		0
#define NANITERT_STAT_BLAS_UNUSED_COUNT		1
#define NANITERT_STAT_BLAS_SKIPPED_COUNT    2
#define NANITERT_STAT_BLAS_CACHED_COUNT		3
#define NANITERT_STAT_BLAS_CACHED_SIZE		4
#define NANITERT_STAT_BLAS_STAGING_SIZE		5
#define NANITERT_STAT_CLAS_BUILD_COUNT		6
#define NANITERT_STAT_APPEND_INSTANCE_PEAK	7
#define NANITERT_STAT_NUM					8

// --- Cluster Operations API Structures -----------------------------------------------------------------------------

typedef UINT64_TYPE GPU_VIRTUAL_ADDRESS;

struct GPU_VIRTUAL_ADDRESS_AND_STRIDE
{
	GPU_VIRTUAL_ADDRESS StartAddress;
	UINT64_TYPE         StrideInBytes;
}; // 16 bytes

// Per-triangle flags in the top bits of GeometryIndexAndFlags (NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_GEOMETRY_FLAGS)
#define RAYTRACING_CLUSTER_OPS_GEOMETRY_FLAG_CULL_DISABLE (1u << 29)

struct RAYTRACING_CLUSTER_OPS_MOVE_DESC // NVAPI_D3D12_RAYTRACING_ACCELERATION_STRUCTURE_MULTI_INDIRECT_MOVE_ARGS
{
	GPU_VIRTUAL_ADDRESS SrcAccelerationStructure; // GPUVA of the object to move
}; // 8 bytes

struct RAYTRACING_CLUSTER_OPS_BUILD_CLAS_DESC // NVAPI_D3D12_RAYTRACING_ACCELERATION_STRUCTURE_MULTI_INDIRECT_TRIANGLE_CLUSTER_ARGS
{
	UINT32_TYPE ClusterId;
	UINT32_TYPE ClusterFlags;

	UINT32_TYPE TriangleCount : 9;
	UINT32_TYPE VertexCount: 9;
	UINT32_TYPE PositionTruncateBitCount : 6;
	UINT32_TYPE IndexFormat : 4;
	UINT32_TYPE OpacityMicromapIndexFormat : 4;

	UINT32_TYPE BaseGeometryIndexAndFlags;

	UINT32_TYPE IndexBufferStride : 16;
	UINT32_TYPE VertexBufferStride : 16;

	UINT32_TYPE GeometryIndexAndFlagsBufferStride : 16;
	UINT32_TYPE OpacityMicromapIndexBufferStride : 16;

	GPU_VIRTUAL_ADDRESS IndexBuffer;
	GPU_VIRTUAL_ADDRESS VertexBuffer;
	GPU_VIRTUAL_ADDRESS GeometryIndexAndFlagsBuffer;
	GPU_VIRTUAL_ADDRESS OpacityMicromapArray;
	GPU_VIRTUAL_ADDRESS OpacityMicromapIndexBuffer;
}; // 64 bytes

struct RAYTRACING_CLUSTER_OPS_BUILD_CLAS_TEMPLATE_DESC // NVAPI_D3D12_RAYTRACING_ACCELERATION_STRUCTURE_MULTI_INDIRECT_TRIANGLE_TEMPLATE_ARGS
{
	UINT32_TYPE ClusterId;
	UINT32_TYPE ClusterFlags;

	UINT32_TYPE TriangleCount : 9;
	UINT32_TYPE VertexCount : 9;
	UINT32_TYPE PositionTruncateBitCount : 6;
	UINT32_TYPE IndexFormat : 4;
	UINT32_TYPE OpacityMicromapIndexFormat : 4;

	UINT32_TYPE BaseGeometryIndexAndFlags;

	UINT32_TYPE IndexBufferStride : 16;
	UINT32_TYPE VertexBufferStride : 16;

	UINT32_TYPE GeometryIndexAndFlagsBufferStride  : 16;
	UINT32_TYPE OpacityMicromapIndexBufferStride : 16;

	GPU_VIRTUAL_ADDRESS IndexBuffer;
	GPU_VIRTUAL_ADDRESS VertexBuffer;
	GPU_VIRTUAL_ADDRESS GeometryIndexAndFlagsBuffer;
	GPU_VIRTUAL_ADDRESS OpacityMicromapArray;
	GPU_VIRTUAL_ADDRESS OpacityMicromapIndexBuffer;
	GPU_VIRTUAL_ADDRESS InstantiationBoundingBoxLimit;
}; // 72 bytes

struct RAYTRACING_CLUSTER_OPS_INSTANTIATE_CLAS_TEMPLATE_DESC // NVAPI_D3D12_RAYTRACING_ACCELERATION_STRUCTURE_MULTI_INDIRECT_INSTANTIATE_TEMPLATE_ARGS
{
	UINT32_TYPE ClusterIdOffset;
	UINT32_TYPE GeometryIndexOffset;

	GPU_VIRTUAL_ADDRESS ClusterTemplate;
	GPU_VIRTUAL_ADDRESS_AND_STRIDE VertexBuffer;
}; // 32 bytes

struct RAYTRACING_CLUSTER_OPS_BUILD_BLAS_DESC // NVAPI_D3D12_RAYTRACING_ACCELERATION_STRUCTURE_MULTI_INDIRECT_CLUSTER_ARGS
{
	UINT32_TYPE ClusterCount;
	UINT32_TYPE Reserved;
	GPU_VIRTUAL_ADDRESS ClusterVAs; // Array of CLAS addresses
}; // 16 bytes

// --- Nanite Ray Tracing Structures -----------------------------------------------------------------------------

struct FNaniteRayTracingPageData
{
	UINT32_TYPE BaseCLASDataIndex;
	UINT32_TYPE NumClusters;
	UINT32_TYPE NumAllocatedBlocks;
};

struct FNaniteRayTracingASData
{
	GPU_VIRTUAL_ADDRESS Address;
	UINT32_TYPE Size;
	UINT32_TYPE AllocationIndex;
};

struct FNaniteRayTracingResourceData
{
	UINT32_TYPE NumBLAS;
};

// Run of consecutive assembly parts of a single ray tracing instance
// (produced by NaniteRayTracingBuildInstanceBufferCS and expanded into one TLAS instance per part by NaniteRayTracingAppendAssemblyInstancesCS).
struct FNaniteRayTracingAssemblyInstanceRun
{
	UINT32_TYPE SourceGroupIndex;		// Instance group the source descriptor belongs to.
	UINT32_TYPE SourceGroupThreadIndex;	// Thread index within that group, needed to undo the run length encoding.
	UINT32_TYPE BaseBLASIndex;			// First assembly part covered by the run.
	UINT32_TYPE NumBLAS;				// Number of parts covered. The last run of an instance is partial.
};

#define NANITE_RAYTRACING_ASDATA_ALLOCATION_INDEX_OFFSET 12u
#define NANITE_RAYTRACING_RESOURCE_NUM_BLAS_OFFSET 0u

#ifdef __cplusplus
static_assert(offsetof(FNaniteRayTracingASData, AllocationIndex) == NANITE_RAYTRACING_ASDATA_ALLOCATION_INDEX_OFFSET, "NANITE_RAYTRACING_ASDATA_ALLOCATION_INDEX_OFFSET needs to be updated");
static_assert(offsetof(FNaniteRayTracingResourceData, NumBLAS) == NANITE_RAYTRACING_RESOURCE_NUM_BLAS_OFFSET, "NANITE_RAYTRACING_RESOURCE_NUM_BLAS_OFFSET needs to be updated");
#endif // __cplusplus

struct FClusterStreamOutRequest
{
	UINT32_TYPE GPUPageIndex;
	UINT32_TYPE ClusterIndex;
	UINT32_TYPE VertexBufferOffset;
	UINT32_TYPE IndexBufferOffset;
	UINT32_TYPE GeometryIndexAndFlagsBufferOffset;
	UINT32_TYPE SegmentMappingOffset;
};

struct FGeometryClusterCutRequest
{
	UINT32_TYPE HierarchyOffset;
	UINT32_TYPE BaseAddressIndex;
	UINT32_TYPE BLASDataIndex;
	UINT32_TYPE BaseBLASDataIndex;
	UINT32_TYPE RuntimeResourceID;
	UINT32_TYPE MaxClusters;
	UINT32_TYPE NumBLAS;
	UINT32_TYPE AssemblyTransformOffset;
};

struct FAllocateClustersRequest
{
	UINT32_TYPE BaseCLASIndex;
	UINT32_TYPE NumClusters;
	UINT32_TYPE GPUPageIndex;
	UINT32_TYPE Version;
};

struct FFreeClustersRequest
{
	UINT32_TYPE GPUPageIndex;
};

#define NANITE_RAYTRACING_PAGE_ALLOC_FLAG_NONE 0x0
#define NANITE_RAYTRACING_PAGE_ALLOC_FLAG_ALLOCATED 0x1

struct FNaniteRayTracingPageAllocationResult
{
	UINT32_TYPE GPUPageIndex;
	UINT32_TYPE Version;
	UINT32_TYPE NumRequiredBlocks;
	UINT32_TYPE Flags; // NANITE_RAYTRACING_PAGE_ALLOC_FLAG_*
};

struct FStreamingTraversalRequest
{
	UINT32_TYPE HierarchyOffset;
	UINT32_TYPE RuntimeResourceID;
	UINT32_TYPE AssemblyTransformOffset;
};

struct FNaniteRayTracingASCacheRequest
{
	UINT32_TYPE Size;
};

struct FNaniteRayTracingASCacheEntry
{
	UINT32_TYPE ByteSize;            // (0 = empty slot)
	UINT32_TYPE ByteOffset;
	UINT32_TYPE UpdateSequenceId; 	 // Incremented by CPU to force invalidation
};

struct FNaniteRayTracingASCacheMetadata
{
	UINT32_TYPE Key;
	UINT32_TYPE UpdateSequenceId;
};

