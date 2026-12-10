// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Containers/RingBuffer.h"
#include "SpanAllocator.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphResources.h"
#include "RenderGraphUtils.h"
#include "RHIGPUReadback.h"
#include "NaniteRayTracingDefinitions.h"
#include "NaniteDefinitions.h"

#if RHI_RAYTRACING

namespace Nanite
{

class FNaniteRayTracingBLASCache
{
public:
	FNaniteRayTracingBLASCache(uint32 InMaxSizeBytes);
	~FNaniteRayTracingBLASCache();

	// Process any ready readback buffers, updating the cache's CPU-side allocation state.
	// Call before UploadAllocationTable to ensure consistent state.
	void ProcessReadbacks();

	// Uploads CachedASes to a transient GPU structured buffer and returns an SRV.
	FRDGBufferSRV* UploadAllocationTable(FRDGBuilder& GraphBuilder) const;

	// Returns the metadata buffer, growing it to cover GetNumSlots() while preserving existing contents.
	FRDGBufferRef GetMetadataBuffer(FRDGBuilder& GraphBuilder);

	// Creates and clears the per-frame cache request buffer for GPU to write into
	FRDGBufferRef CreateRequestBuffer(FRDGBuilder& GraphBuilder);

	// Submits the request buffer for readback after GPU has written to it
	void SubmitRequestBuffer(FRDGBuilder& GraphBuilder, FRDGBufferRef RequestBuffer);

	void GrowToNumSlots(uint32 NumSlots);

	uint32 GetNumSlots() const { return (uint32)CachedASes.Num(); }

	uint32 GetMaxSizeBytes() const { return MaxSizeBytes; }

	TRefCountPtr<FRDGPooledBuffer>& GetBuffer() { return Buffer; }

	// CacheIndex is the BLAS data index of the entry.
	void InvalidateEntry(uint32 CacheIndex);

private:
	// Process GPU readback for one frame.
	// Evicts entries that are no longer requested or whose key/size no longer matches.
	// Allocates space for any new requests.
	void ProcessCacheRequests(TConstArrayView<FNaniteRayTracingASCacheRequest> Requests);

	FNaniteRayTracingASCacheEntry& GetEntry(uint32 CacheIndex);

	static void InvalidateEntry(FNaniteRayTracingASCacheEntry& Entry);

	// Indexed by BLAS data index. Empty entries have ByteSize == 0.
	TArray<FNaniteRayTracingASCacheEntry> 	CachedASes;

	FSpanAllocator                          Allocator;
	uint32 									MaxSizeBytes = 0;

	TRefCountPtr<FRDGPooledBuffer>          Buffer;
	TRefCountPtr<FRDGPooledBuffer>          BLASCacheMetadataBuffer;

	struct FReadbackInfo
	{
		TUniquePtr<FRHIGPUBufferReadback> Buffer;
		uint32 Size = 0;
	};

	TRingBuffer<FReadbackInfo> PendingReadbacks;
	TArray<FReadbackInfo> AvailableReadbacks;
};

} // namespace Nanite

#endif // RHI_RAYTRACING
