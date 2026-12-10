// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NaniteRayTracingASCache.h"

#if RHI_RAYTRACING

#include "RendererModule.h"

namespace Nanite
{

static constexpr int32 MaxReadbackBuffers = 4;

FNaniteRayTracingBLASCache::FNaniteRayTracingBLASCache(uint32 InMaxSizeBytes)
	: MaxSizeBytes(AlignArbitrary(InMaxSizeBytes, GRHIGlobals.RayTracing.AccelerationStructureAlignment))
{
	FRDGBufferDesc Desc;
	Desc.Usage = EBufferUsageFlags::AccelerationStructure;
	Desc.BytesPerElement = GRHIGlobals.RayTracing.AccelerationStructureAlignment;
	Desc.NumElements = FMath::DivideAndRoundUp<uint32>(MaxSizeBytes, Desc.BytesPerElement);
	AllocatePooledBuffer(Desc, Buffer, TEXT("NaniteRayTracing.BLASCacheBuffer"));

	AvailableReadbacks.Reserve(MaxReadbackBuffers);
	PendingReadbacks.Reserve(MaxReadbackBuffers);
	for (int32 Index = 0; Index < MaxReadbackBuffers; ++Index)
	{
		FReadbackInfo Readback;
		Readback.Buffer = MakeUnique<FRHIGPUBufferReadback>(TEXT("NaniteRayTracing.CacheReadbackBuffer"));
		AvailableReadbacks.Add(MoveTemp(Readback));
	}
}

FNaniteRayTracingBLASCache::~FNaniteRayTracingBLASCache() = default;

void FNaniteRayTracingBLASCache::GrowToNumSlots(uint32 NumSlots)
{
	// Growth is monotonic by design.
	// A readback submitted several frames ago recorded its element count at submit time and indexes CachedASes directly when it lands,
	// so shrinking would leave it reading past the end.
	// Nothing in the cache requires the slot space to track the caller's current allocation range.

	// Keep at least one slot so the allocation table and metadata buffers are never zero-sized.
	NumSlots = FMath::Max(NumSlots, 1u);

	// The GPU metadata buffer is zero-cleared and 0 is reserved for "never written by a build", so a fresh entry must not carry 0 either. 
	// Otherwise a never-allocated slot would compare equal to its own metadata and fall through to the error tolerance test.
	FNaniteRayTracingASCacheEntry NewEntry = {};
	NewEntry.UpdateSequenceId = 1;

	CachedASes.PadToNum((int32)NumSlots, NewEntry);
}

void FNaniteRayTracingBLASCache::InvalidateEntry(uint32 CacheIndex)
{
	InvalidateEntry(GetEntry(CacheIndex));
}

FNaniteRayTracingASCacheEntry& FNaniteRayTracingBLASCache::GetEntry(uint32 CacheIndex)
{
	check(CachedASes.IsValidIndex((int32)CacheIndex));
	return CachedASes[CacheIndex];
}

void FNaniteRayTracingBLASCache::InvalidateEntry(FNaniteRayTracingASCacheEntry& Entry)
{
	// Incrementing ensures the new value won't match stale GPU metadata, preventing false
	// cache hits on the first frame after reallocation.
	++Entry.UpdateSequenceId;

	// Avoid any potential issues on wraparound matching the cleared entry value
	if (Entry.UpdateSequenceId == 0U)
	{
		++Entry.UpdateSequenceId;
	}
}

void FNaniteRayTracingBLASCache::ProcessReadbacks()
{
	while (!PendingReadbacks.IsEmpty() && PendingReadbacks.First().Buffer->IsReady())
	{
		FReadbackInfo Readback = PendingReadbacks.PopFrontValue();

		check((Readback.Size % sizeof(FNaniteRayTracingASCacheRequest)) == 0);
		uint32 Count = Readback.Size / sizeof(FNaniteRayTracingASCacheRequest);

		auto ReadbackBufferPtr = (const FNaniteRayTracingASCacheRequest*)Readback.Buffer->Lock(Readback.Size);
		ProcessCacheRequests(MakeArrayView(ReadbackBufferPtr, Count));
		Readback.Buffer->Unlock();

		AvailableReadbacks.Add(MoveTemp(Readback));
	}
}

FRDGBufferRef FNaniteRayTracingBLASCache::CreateRequestBuffer(FRDGBuilder& GraphBuilder)
{
	// Drive the request/readback range from the cache's own slot count, which never shrinks.
	// Currently eviction from the cache is driven by requests so need to make sure every slot is included in the readback range,
	// otherwise we would hold those allocations forever.
	const uint32 NumSlots = GetNumSlots();

	// Round up to keep the buffer pool from churning as the slot count grows.
	const uint32 BufferElements = FMath::RoundUpToPowerOfTwo(FMath::Max(NumSlots, 1u));
	FRDGBufferDesc Desc = FRDGBufferDesc::CreateByteAddressDesc(sizeof(FNaniteRayTracingASCacheRequest) * BufferElements);
	Desc.Usage |= EBufferUsageFlags::SourceCopy;
	FRDGBufferRef RequestBuffer = GraphBuilder.CreateBuffer(Desc, TEXT("NaniteRayTracing.BLAS.CacheRequest"));
	AddClearUAVPass(GraphBuilder, GraphBuilder.CreateUAV(RequestBuffer), 0);
	return RequestBuffer;
}

void FNaniteRayTracingBLASCache::SubmitRequestBuffer(FRDGBuilder& GraphBuilder, FRDGBufferRef RequestBuffer)
{
	if (AvailableReadbacks.IsEmpty())
	{
		return;
	}

	const uint32 NumSlots = GetNumSlots();

	FReadbackInfo Readback = AvailableReadbacks.Pop();
	FRHIGPUBufferReadback* ReadbackBufferRaw = Readback.Buffer.Get();
	Readback.Size = sizeof(FNaniteRayTracingASCacheRequest) * NumSlots;

	check(RequestBuffer->Desc.GetSize() >= Readback.Size);

	AddReadbackBufferPass(GraphBuilder, RDG_EVENT_NAME("NaniteRayTracing::CacheReadback"), RequestBuffer,
		[ReadbackBufferRaw, RequestBuffer](FRDGAsyncTask, FRHICommandList& RHICmdList)
		{
			ReadbackBufferRaw->EnqueueCopy(RHICmdList, RequestBuffer->GetRHI(), 0u);
		});

	PendingReadbacks.Add(MoveTemp(Readback));
}

void FNaniteRayTracingBLASCache::ProcessCacheRequests(TConstArrayView<FNaniteRayTracingASCacheRequest> Requests)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FNaniteRayTracingBLASCache::ProcessCacheRequests);

	check(Requests.Num() <= CachedASes.Num());

	// Do all evictions first to reduce fragmentation
	for (int32 CacheIndex = 0; CacheIndex < Requests.Num(); ++CacheIndex)
	{
		const FNaniteRayTracingASCacheRequest Request = Requests[CacheIndex];
		FNaniteRayTracingASCacheEntry& Entry = CachedASes[CacheIndex];

		// NOTE: The CPU side is only concerned with allocation.
		if (Entry.ByteSize != 0)
		{
			if (Request.Size != Entry.ByteSize)
			{
				Allocator.Free(Entry.ByteOffset, Entry.ByteSize);

				// Preserve UpdateSequenceId across eviction, then bump it. 
				// The GPU tells a freed slot apart from a legitimately empty one by this id alone, 
				// so releasing the bytes has to invalidate any metadata that described them.
				uint32 PrevSequenceId = Entry.UpdateSequenceId;
				Entry = {};
				Entry.UpdateSequenceId = PrevSequenceId;
				InvalidateEntry(Entry);
			}
		}
	}

	// Now do any allocations
	for (int32 CacheIndex = 0; CacheIndex < Requests.Num(); ++CacheIndex)
	{
		const FNaniteRayTracingASCacheRequest Request = Requests[CacheIndex];
		FNaniteRayTracingASCacheEntry& Entry = CachedASes[CacheIndex];

		// Allocate if there is an active request and the slot is empty
		if (Entry.ByteSize == 0 && Request.Size != 0)
		{
			check((Request.Size % GRHIGlobals.RayTracing.AccelerationStructureAlignment) == 0);
			const int32 AllocOffset = Allocator.Allocate(Request.Size);
			if (Allocator.GetMaxSize() > (int32)MaxSizeBytes)
			{
				//UE_LOGF(LogRenderer, Warning, "FNaniteRayTracingBLASCache [%d] failed to allocate %d, %d/%d", CacheIndex, Request.Size, Allocator.GetSparselyAllocatedSize(), MaxSizeBytes);
				// If we went over the limit, undo that last one and bail
				Allocator.Free(AllocOffset, Request.Size);
			}
			else
			{
				Entry.ByteOffset = AllocOffset;
				Entry.ByteSize   = Request.Size;
				InvalidateEntry(Entry);
			}
		}
	}
}

FRDGBufferSRV* FNaniteRayTracingBLASCache::UploadAllocationTable(FRDGBuilder& GraphBuilder) const
{
	FRDGBufferRef TableBuffer = CreateStructuredBuffer(
		GraphBuilder, TEXT("NaniteRayTracing.BLASCache.AllocationTable"),
		MakeConstArrayView(CachedASes));
	return GraphBuilder.CreateSRV(TableBuffer);
}

FRDGBufferRef FNaniteRayTracingBLASCache::GetMetadataBuffer(FRDGBuilder& GraphBuilder)
{
	const uint32 NumSlots = GetNumSlots();
	check(NumSlots > 0);
	const uint32 RequiredSizeBytes = sizeof(FNaniteRayTracingASCacheMetadata) * NumSlots;

	if (BLASCacheMetadataBuffer && BLASCacheMetadataBuffer->GetSize() >= RequiredSizeBytes)
	{
		return GraphBuilder.RegisterExternalBuffer(BLASCacheMetadataBuffer);
	}

	FRDGBufferDesc Desc = FRDGBufferDesc::CreateStructuredDesc(sizeof(FNaniteRayTracingASCacheMetadata), NumSlots);
	FRDGBufferRef MetadataBuffer = GraphBuilder.CreateBuffer(Desc, TEXT("NaniteRayTracing.BLASCache.Metadata"));

	// Need to keep existing entries and clear new entries to zero.
	// For now we clear the whole buffer, then copy the previous contents back over the head so only the newly added tail is left zeroed.
	// TODO: Optimize this
	AddClearUAVPass(GraphBuilder, GraphBuilder.CreateUAV(MetadataBuffer), 0u);

	if (BLASCacheMetadataBuffer)
	{
		const uint32 PrevSizeBytes = BLASCacheMetadataBuffer->GetSize();
		FRDGBufferRef PrevMetadataBuffer = GraphBuilder.RegisterExternalBuffer(BLASCacheMetadataBuffer);
		AddCopyBufferPass(GraphBuilder, MetadataBuffer, 0, PrevMetadataBuffer, 0, PrevSizeBytes);
	}

	GraphBuilder.QueueBufferExtraction(MetadataBuffer, &BLASCacheMetadataBuffer);
	return MetadataBuffer;
}

} // namespace Nanite

#endif // RHI_RAYTRACING
