// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "HAL/LowLevelMemTracker.h"

#define UE_API CONTROLRIG_API

LLM_DECLARE_TAG_API(ControlRig_Hierarchy_Topology, CONTROLRIG_API);
LLM_DECLARE_TAG_API(ControlRig_Hierarchy_Elements, CONTROLRIG_API);

#ifndef ENABLE_RIG_ALLOCATION_LOGS
	#define ENABLE_RIG_ALLOCATION_LOGS 0
#endif
#ifndef ENABLE_RIG_ALLOCATION_CHECKS
	#define ENABLE_RIG_ALLOCATION_CHECKS 0
#endif

/**
 * Slab allocator for fixed-lifetime objects such as ControlRig hierarchy elements.
 * Designed use: call Reset(totalBytes) or the sized constructor to reserve the full
 * expected footprint upfront, then call Allocate() for each element. This eliminates
 * per-allocation FMemory::Malloc calls and keeps all objects in a single contiguous block.
 *
 * ALLOC_MIN_ALIGNMENT is 8; MAX_SUPPORTED_ALIGNMENT is 16. A single block is capped at
 * ~128 MiB by the 24-bit PrevSliceOffset encoding; up to 256 blocks are supported. Large
 * hierarchies transparently span multiple blocks via the grow mechanism.
 *
 * Memory is carved from one or more raw blocks obtained via FMemory::Malloc. Each user
 * allocation is preceded by an 8-byte FSliceHeader packed as two uint32s:
 *   SizeAndFlags       -- bits 3-31 hold the slice size (always a multiple of 8, so bits
 *                         0-2 are free). Bit 0 = IsFree, bit 1 = HasPad, bit 2 = reserved.
 *   PrevOffsetAndBlock -- bits 8-31 hold PrevSliceOffset/8 (0xFFFFFF sentinel = no prev),
 *                         bits 0-7 hold the block index (0-255).
 * When a slice is on the free list, the first 2 bytes of its body hold the FreeListIndex
 * for O(1) coalesce removal. The next-slice address is derived from Size rather than
 * stored explicitly.
 *
 * Over-aligned requests (Alignment > ALLOC_MIN_ALIGNMENT, up to MAX_SUPPORTED_ALIGNMENT)
 * reserve an extra sizeof(FSliceHeader) bytes between the header and user data. The first
 * 4 bytes of that gap hold a pad marker with HAS_PAD_FLAG_BIT set while the slice is in
 * use; Free() peeks at (userPtr - sizeof(FSliceHeader)) and tests that bit to decide
 * whether the header is 8 or 16 bytes behind the user pointer. Real headers never have
 * HAS_PAD_FLAG_BIT set (bit 1 of a size-multiple-of-8 is always 0), so there is no
 * ambiguity.
 *
 * Free() marks the slice free in O(1) -- sets IsFree, decrements LiveAllocationCount,
 * and does not read neighbor headers. Coalescing is deferred: CoalesceAll() merges
 * adjacent free slices and rebuilds FreeList only when AllocateSlice exhausts known
 * free space and bHasUncoalescedFreeSlices is set. When a block's LiveAllocationCount
 * reaches 0, FreeSlice scans FreeList for split-remainder entries belonging to that
 * block, removes them, and returns the block to the OS immediately.
 *
 * Allocation strategy: Allocate() is FORCEINLINE; sizeof(T)/alignof(T) arguments fold
 * RequiredSize to a compile-time constant, eliminating the Align() call and forwarding
 * stalls. Five tail caches mirror FreeList.Last() so the hot-path size check and split
 * need no pointer indirection. On a miss the list is lazily sorted; if still no fit,
 * CoalesceAll() merges deferred frees and retries before growing a new block -- each grow
 * adds the larger of MAX_GROW_BLOCK_SIZE and an eighth of the allocation.
 *
 * Reset(BlockSize) reuses all existing blocks when AllocatedSize >= min(BlockSize, ~128 MiB),
 * avoiding FMemory::Malloc calls on the hot CopyFrom path. If BlockSize exceeds the single-
 * block cap a warning is logged and the allocator starts with one capped block, then grows.
 */
class FLocalBlockAllocator
{
private:
	struct FSliceHeader
	{
		FSliceHeader() = default;

		// Bits 3-31: actual slice size in bytes (always a multiple of 8, so bits 0-2 are free).
		// Bit 2: reserved.
		// Bit 1: HasPad (1 = a sentinel marker in the 8-byte gap between header and user data;
		//        used only in the pad region of an over-aligned alloc, never in a real header).
		// Bit 0: IsFree (1 = on free list).
		uint32 SizeAndFlags = 0;
		// Bits 8-31: PrevSliceOffset / 8 (24-bit, scaled: up to ~128 MiB per block).
		// Bits 0-7: BlockIndex (0-255).
		// Sentinel 0xFFFFFF in the high 24 bits = "no prev slice".
		uint32 PrevOffsetAndBlock = 0;
	};
	static_assert(sizeof(FSliceHeader) == 8,                                "FSliceHeader size changed");
	static_assert(offsetof(FSliceHeader, SizeAndFlags)       == 0,          "FSliceHeader layout changed");
	static_assert(offsetof(FSliceHeader, PrevOffsetAndBlock) == 4,          "FSliceHeader layout changed");

public:
	// Minimum initial block size; requests below this are rounded up to avoid per-alloc overhead.
	// Runtime override: Rig.Allocator.MinBlockSize CVar.
	static constexpr uint32 MIN_ALLOWED_BLOCK_SIZE = 1024 * 2;
	// Floor on a grow step; a grow adds this much, or an eighth of the allocation when that is larger.
	// Runtime override: Rig.Allocator.MaxGrowBlockSize CVar.
	static constexpr uint32 MAX_GROW_BLOCK_SIZE    = 1024 * 16;
	// Base alignment guaranteed for all allocations and the granularity of every slice size.
	static const uint32 ALLOC_MIN_ALIGNMENT = 8;
	// Allocations requiring more than ALLOC_MIN_ALIGNMENT get an 8-byte pad block with
	// HAS_PAD_FLAG_BIT set so Free() can locate the header. Add another pad tier (and a
	// wider flag set) in Allocate/Free before raising this limit beyond 16.
	static const uint32 MAX_SUPPORTED_ALIGNMENT = 2 * ALLOC_MIN_ALIGNMENT;
	// Byte size of the per-slice header prepended to every allocation.
	static constexpr uint32 SLICE_HEADER_SIZE = sizeof(FSliceHeader);
	// Minimum remainder bytes to justify a split; a smaller leftover is consumed whole.
	static constexpr uint32 MIN_EXTRA_SPACE_TO_SPLIT = SLICE_HEADER_SIZE + ALLOC_MIN_ALIGNMENT;

	// Creates an empty allocator; no block is reserved until the first Allocate() call.
	UE_API FLocalBlockAllocator();
	// Pre-reserves a block of InitialBlockSize bytes to avoid a FMemory::Malloc on the first alloc.
	UE_API explicit FLocalBlockAllocator(uint32 InitialBlockSize);
	// Releases all blocks.
	UE_API ~FLocalBlockAllocator();

	// Recycles existing blocks if they cover BlockSize (avoiding FMemory::Malloc); otherwise
	// releases all blocks and starts fresh. Primary entry point for the hot CopyFrom path.
	UE_API void Reset(uint32 BlockSize);

	// Releases all blocks to the OS and reinitialises with a single block of NewBlockSize bytes.
	UE_API void Empty(uint32 NewBlockSize = MIN_ALLOWED_BLOCK_SIZE);

	// Hot path: 8-byte aligned only. RequiredSize folds to a constant when NumBytes is
	// sizeof(T) at the call site, eliminating the Align() computation and forwarding stall.
	// Over-aligned types (Alignment > ALLOC_MIN_ALIGNMENT) go through AllocateOverAligned.
	FORCEINLINE void* Allocate(uint32 NumBytes, uint32 Alignment = ALLOC_MIN_ALIGNMENT)
	{
		void* Memory;
		if (LIKELY(Alignment <= ALLOC_MIN_ALIGNMENT))
		{
			const uint32 RequiredSize = Align(sizeof(FSliceHeader) + NumBytes, ALLOC_MIN_ALIGNMENT);
			Memory = (uint8*)AllocateSlice(RequiredSize) + sizeof(FSliceHeader);
		}
		else
		{
			Memory = AllocateOverAligned(NumBytes, Alignment);
		}
#if ENABLE_RIG_ALLOCATION_LOGS
		FPlatformMisc::LowLevelOutputDebugStringf(TEXT("****** Alloc : %08x - Size : %d - Offset : %u - Allocator: [%08x] - Blocks : %d - FreeSlices : %d - FreeSpace : %u ******\n"), (uintptr_t)Memory, NumBytes, (uint32)((uint8*)Memory - sizeof(FSliceHeader) - TailBlockBase), (uintptr_t)this, NumAllocatedBlocks, FreeList.Num(), TailFreeSize & SIZE_MASK);
#endif
#if ENABLE_RIG_ALLOCATION_CHECKS
		CheckMemory();
#endif
		return Memory;
	}

	// Frees Memory and immediately coalesces with adjacent free neighbors. nullptr is a no-op.
	UE_API void Free(void* Memory);

	// Total bytes reserved across all blocks, including free space. Not bytes currently in use.
	uint32 GetAllocatedSize() const
	{
		return AllocatedSize;
	}

	// Number of memory blocks currently held (including any recycled null slots).
	// Returns > 1 when the allocator grew beyond its initial block.
	int32 GetBlockCount() const { return MemoryBlocks.Num(); }

#if !UE_BUILD_SHIPPING
	// Walks every block and slice and asserts that all invariants hold.
	UE_API void CheckMemory() const;
	// Returns a human-readable dump of all blocks and slices for debugging.
	UE_API FString DumpMemory() const;
	// Count of slices currently in use (not free) across all blocks.
	UE_API int32 CountLiveAllocations() const;
	// True if Ptr is a live (non-free) allocation belonging to this allocator.
	// Only call with pointers returned by Allocate(); result is undefined for foreign pointers.
	UE_API bool ContainsLiveAllocation(const void* Ptr) const;
#endif

	UE_NONCOPYABLE(FLocalBlockAllocator);

private:
	// Owns a raw memory block obtained via FMemory::Malloc and tracks its size.
	struct FBlockHeader
	{
		FBlockHeader() = default;

		// Move constructor and assignment null out the source to prevent double-free when
		// TInlineAllocator<16> grows past capacity: the compiler-generated copy constructor
		// would copy the raw MemoryBlock pointer to the new slot, then the destructor on
		// the old slot would free it, leaving the new slot with a dangling pointer.
		FBlockHeader(FBlockHeader&& Other) noexcept
			: MemoryBlock(Other.MemoryBlock)
			, BlockSize(Other.BlockSize)
			, LiveAllocationCount(Other.LiveAllocationCount)
		{
			Other.MemoryBlock = nullptr;
			Other.LiveAllocationCount = 0;
		}
		FBlockHeader& operator=(FBlockHeader&& Other) noexcept
		{
			if (this != &Other)
			{
				if (MemoryBlock != nullptr)
				{
					FMemory::Free(MemoryBlock);
				}
				MemoryBlock = Other.MemoryBlock;
				BlockSize = Other.BlockSize;
				LiveAllocationCount = Other.LiveAllocationCount;
				Other.MemoryBlock = nullptr;
				Other.LiveAllocationCount = 0;
			}
			return *this;
		}

		UE_API ~FBlockHeader();

		uint8* MemoryBlock = nullptr;
		uint32 BlockSize = 0;
		// Live (non-free) slice count. AllocateSlice increments; FreeSlice decrements.
		// When this reaches 0 the block is fully free and can be returned.
		int32 LiveAllocationCount = 0;
	};

	using FMemoryBlocksArray = TArray<FBlockHeader, TInlineAllocator<16>>;
	using FreeListArray = TArray<FSliceHeader*, TInlineAllocator<64>>;


	// Core allocator. Handles the fast-path tail check, lazy sort on a miss, and block grow.
	// Returns the FSliceHeader*; caller adds sizeof(FSliceHeader) to reach user data.
	UE_API FLocalBlockAllocator::FSliceHeader* AllocateSlice(uint32 RequiredSize);
	// Cold path for Alignment > ALLOC_MIN_ALIGNMENT. Writes a pad marker so Free() can find
	// the real header regardless of whether the natural pointer is already aligned.
	UE_API void* AllocateOverAligned(uint32 NumBytes, uint32 Alignment);

	// Coalesces Slice with both neighbors immediately, then either returns the block to the OS
	// (if fully free and NumAllocatedBlocks > 1) or adds it to the free list.
	void FreeSlice(FSliceHeader* Slice);

	// Allocates a raw block, initialises its single whole-block free slice, and calls
	// AddSliceToFreeList. Returns the index into MemoryBlocks.
	int32 AllocateBlock(uint32 NewMemorySize, uint32 Alignment = ALLOC_MIN_ALIGNMENT);
	// Returns a fully-free block to the OS and marks its MemoryBlocks slot for reuse.
	void FreeBlock(int32 InBlockIndex);
	// Returns the index of a recycled (MemoryBlock == nullptr) slot in MemoryBlocks,
	// or INDEX_NONE if none is available.
	int32 FindFreeBlockIndex() const;

	// Releases all raw blocks to the OS. Called by the destructor and Empty().
	void FreeMemory();

	// Appends InSlice to FreeList and updates all tail caches.
	void AddSliceToFreeList(FSliceHeader* InSlice);
	// O(1) removal: syncs the lazily-deferred tail, swaps InSlice with the tail, pops
	// the last slot, and refreshes all tail caches.
	void RemoveFromFreeList(FSliceHeader* InSlice);

	// Merges all adjacent free slices across all blocks. Clears and rebuilds FreeList.
	// Called from AllocateSlice when no free entry is large enough after sorting.
	void CoalesceAll();

	// Returns a pointer to the slice at SliceOffset bytes from InBlockHeader.MemoryBlock.
	FSliceHeader* GetSlice(const FBlockHeader& InBlockHeader, uint32 SliceOffset) const;
	// Returns the byte offset of Slice within its block. Walks MemoryBlocks to find the
	// owner -- call only on cold paths.
	uint32 GetSliceOffset(const FSliceHeader* Slice) const;

	int32 GetNumAllocatedBlocks() const;

	// Packed encoding constants for FSliceHeader.
	// SizeAndFlags layout:
	static constexpr uint32 IS_FREE_FLAG_BIT    = 0x1u;  // bit 0
	static constexpr uint32 HAS_PAD_FLAG_BIT    = 0x2u;  // bit 1 (also the pad-region marker value)
	static constexpr uint32 FLAGS_MASK          = 0x7u;  // bits 0-2 (bit 2 reserved)
	static constexpr uint32 SIZE_MASK           = ~FLAGS_MASK;
	// PrevOffsetAndBlock layout:
	static constexpr uint32 BLOCK_INDEX_MASK    = 0xFFu;   // bits 0-7 (256 blocks)
	static constexpr uint32 PREV_OFFSET_SHIFT   = 8;
	static constexpr uint32 PREV_OFFSET_SENTINEL = 0xFFFFFFu;  // high 24 bits all-ones = no prev
	static constexpr uint32 MAX_BLOCK_COUNT     = 256;

	// Accessors for the packed FSliceHeader fields. Defined inline so the hot Allocate/Free
	// paths avoid function-call overhead in non-shipping builds.
	static FORCEINLINE uint32 GetSize(const FSliceHeader* InSlice)
	{
		return InSlice->SizeAndFlags & SIZE_MASK;
	}
	static FORCEINLINE bool IsSliceFree(const FSliceHeader* InSlice)
	{
		return (InSlice->SizeAndFlags & IS_FREE_FLAG_BIT) != 0;
	}
	static FORCEINLINE void SetSliceFree(FSliceHeader* InSlice, bool bFree)
	{
		if (bFree)
		{
			InSlice->SizeAndFlags |= IS_FREE_FLAG_BIT;
		}
		else
		{
			InSlice->SizeAndFlags &= ~IS_FREE_FLAG_BIT;
		}
	}
	static FORCEINLINE int16 GetBlockIndex(const FSliceHeader* InSlice)
	{
		return (int16)(InSlice->PrevOffsetAndBlock & BLOCK_INDEX_MASK);
	}
	static FORCEINLINE void SetBlockIndex(FSliceHeader* InSlice, int16 InIndex)
	{
		check(InIndex >= 0 && InIndex < (int16)MAX_BLOCK_COUNT);
		InSlice->PrevOffsetAndBlock = (InSlice->PrevOffsetAndBlock & ~BLOCK_INDEX_MASK) | (uint32)(uint8)InIndex;
	}
	static FORCEINLINE uint32 GetPrevSliceOffset(const FSliceHeader* InSlice)
	{
		const uint32 Div8 = InSlice->PrevOffsetAndBlock >> PREV_OFFSET_SHIFT;
		return (Div8 == PREV_OFFSET_SENTINEL) ? UINT32_MAX : (Div8 * ALLOC_MIN_ALIGNMENT);
	}
	static FORCEINLINE void SetPrevSliceOffset(FSliceHeader* InSlice, uint32 InOffset)
	{
		uint32 Div8;
		if (InOffset == UINT32_MAX)
		{
			Div8 = PREV_OFFSET_SENTINEL;
		}
		else
		{
			check(InOffset % ALLOC_MIN_ALIGNMENT == 0);
			check(InOffset / ALLOC_MIN_ALIGNMENT < PREV_OFFSET_SENTINEL);
			Div8 = InOffset / ALLOC_MIN_ALIGNMENT;
		}
		InSlice->PrevOffsetAndBlock = (Div8 << PREV_OFFSET_SHIFT) | (InSlice->PrevOffsetAndBlock & BLOCK_INDEX_MASK);
	}
	static FORCEINLINE FSliceHeader* GetNextSlice(const FBlockHeader& InBlockHeader, const FSliceHeader* InSlice)
	{
		const uint32 NextOffset = (uint32)((const uint8*)InSlice - InBlockHeader.MemoryBlock) + GetSize(InSlice);
		if (NextOffset >= InBlockHeader.BlockSize)
		{
			return nullptr;
		}
		return (FSliceHeader*)(InBlockHeader.MemoryBlock + NextOffset);
	}
	static FORCEINLINE int16 GetFreeListIndex(const FSliceHeader* InSlice)
	{
		// Body starts 8 bytes past the header; both are 8-byte aligned so int16 read is safe.
		return *reinterpret_cast<const int16*>((const uint8*)InSlice + sizeof(FSliceHeader));
	}
	static FORCEINLINE void SetFreeListIndex(FSliceHeader* InSlice, int16 InIndex)
	{
		*reinterpret_cast<int16*>((uint8*)InSlice + sizeof(FSliceHeader)) = InIndex;
	}

	// Raw memory blocks. Inline storage for 16 avoids heap allocation for typical hierarchies.
	FMemoryBlocksArray MemoryBlocks;
	// Free slice pointers sorted ascending by size, except the tail (split remainder) which
	// is lazily re-sorted on a miss. Inline storage for 64 entries covers typical hierarchies.
	FreeListArray FreeList;
	// Total bytes reserved across all blocks. Used by Reset() to decide whether to reuse.
	uint32 AllocatedSize = 0;
	// Active block count. Guards the block-return short-circuit in FreeSlice.
	int32 NumAllocatedBlocks = 0;

	// Hot-path caches for AllocateSlice. Kept in sync on every tail change so the
	// fast-path check and split avoid pointer indirection into FreeList or FSliceHeader.
	FSliceHeader* TailFreeSlice  = nullptr;    // mirrors FreeList.Last()
	uint32        TailFreeSize   = 0;          // mirrors TailFreeSlice->SizeAndFlags; 0 when empty
	uint8*        TailBlockBase  = nullptr;    // MemoryBlocks[TailBlockIndex].MemoryBlock
	uint32        TailBlockSize  = 0;          // MemoryBlocks[TailBlockIndex].BlockSize
	int16         TailBlockIndex = INDEX_NONE; // block that owns TailFreeSlice
	// True when FreeSlice has marked a slice free without adding it to FreeList.
	// Guards the CoalesceAll call in AllocateSlice to avoid scanning blocks unnecessarily.
	bool bHasUncoalescedFreeSlices = false;
};

#undef UE_API
