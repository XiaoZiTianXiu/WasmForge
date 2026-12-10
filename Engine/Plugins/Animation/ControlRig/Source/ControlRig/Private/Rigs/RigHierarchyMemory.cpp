// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Rigs/RigHierarchyMemory.h"
#include "HAL/UnrealMemory.h"
#include "HAL/IConsoleManager.h"


static TAutoConsoleVariable<int32> CVarRigMinBlockSize(
	TEXT("Rig.Allocator.MinBlockSize"),
	FLocalBlockAllocator::MIN_ALLOWED_BLOCK_SIZE,
	TEXT("Minimum initial block size for the ControlRig hierarchy slab allocator (bytes)."),
	ECVF_Default);

static TAutoConsoleVariable<int32> CVarRigMaxGrowBlockSize(
	TEXT("Rig.Allocator.MaxGrowBlockSize"),
	FLocalBlockAllocator::MAX_GROW_BLOCK_SIZE,
	TEXT("Per-grow block size cap for the ControlRig hierarchy slab allocator (bytes)."),
	ECVF_Default);

// ---------------------------------------------------------------------------
// FBlockHeader
// ---------------------------------------------------------------------------

FLocalBlockAllocator::FBlockHeader::~FBlockHeader()
{
	if (MemoryBlock != nullptr)
	{
#if ENABLE_RIG_ALLOCATION_LOGS
		FPlatformMisc::LowLevelOutputDebugStringf(TEXT("****** FreeBlock : %08x - Size : %d ******\n"), (uintptr_t)MemoryBlock, BlockSize);
#endif
		FMemory::Free(MemoryBlock);
	}
}

// ---------------------------------------------------------------------------
// FLocalBlockAllocator - Public API
// ---------------------------------------------------------------------------

FLocalBlockAllocator::FLocalBlockAllocator()
{
}

FLocalBlockAllocator::FLocalBlockAllocator(uint32 InitialBlockSize)
{
	InitialBlockSize = FMath::Max(InitialBlockSize, (uint32)CVarRigMinBlockSize.GetValueOnAnyThread());

	AllocateBlock(InitialBlockSize);
}

FLocalBlockAllocator::~FLocalBlockAllocator()
{
}

void FLocalBlockAllocator::Reset(uint32 BlockSize)
{
	if (BlockSize == 0)
	{
		return;
	}

	// Large hierarchies span multiple blocks; cap the single-block hint so Reset() never
	// requests an oversized block. Subsequent Resets reuse all existing blocks via the else branch.
	static constexpr uint32 MaxSingleBlock = (PREV_OFFSET_SENTINEL - 1) * ALLOC_MIN_ALIGNMENT;
	if (AllocatedSize < FMath::Min(BlockSize, MaxSingleBlock))
	{
		FreeMemory();
		AllocateBlock(FMath::Min(BlockSize, MaxSingleBlock), ALLOC_MIN_ALIGNMENT);
	}
	else
	{
		FreeList.Empty();
		bHasUncoalescedFreeSlices = false;

		for (int32 MemoryBlockIndex = 0; MemoryBlockIndex < MemoryBlocks.Num(); MemoryBlockIndex++)
		{
			FBlockHeader& BlockHeader = MemoryBlocks[MemoryBlockIndex];

			if (BlockHeader.MemoryBlock == nullptr)
			{
				continue; // slot was freed by FreeBlock(); skip to avoid null dereference
			}

			BlockHeader.LiveAllocationCount = 0;

			FSliceHeader* FullBlockSlice = (FSliceHeader*)(BlockHeader.MemoryBlock);
			checkf(MemoryBlockIndex < (int32)MAX_BLOCK_COUNT, TEXT("FLocalBlockAllocator: MemoryBlocks exceeded 8-bit block index (%d)."), MemoryBlockIndex);
			// One write: size with all flags clear; AddSliceToFreeList sets IsFree.
			FullBlockSlice->SizeAndFlags = BlockHeader.BlockSize;
			// One write: prev sentinel + block index.
			FullBlockSlice->PrevOffsetAndBlock = (PREV_OFFSET_SENTINEL << PREV_OFFSET_SHIFT) | (uint32)MemoryBlockIndex;
			AddSliceToFreeList(FullBlockSlice);
		}
	}
}

void FLocalBlockAllocator::Empty(uint32 NewBlockSize)
{
	FreeMemory();
	if (NewBlockSize > 0)
	{
		AllocateBlock(NewBlockSize, ALLOC_MIN_ALIGNMENT);
	}
}

void FLocalBlockAllocator::Free(void* Memory)
{
	if (Memory == nullptr)
	{
		return;
	}

	// Memory is 8-byte aligned; Memory-8 is too, making the uint32 read safe.
	// The value at Memory-8 is either the real FSliceHeader::SizeAndFlags (for a non-padded
	// allocation) or the 4-byte pad marker (for a padded 16-byte-aligned allocation). Real
	// headers have HAS_PAD_FLAG_BIT clear (bit 1 of Size, which is a multiple of 8 so bits
	// 0-2 are always free-to-use flags), so the bit unambiguously discriminates the two.
	const uint32 PossibleFlags = *reinterpret_cast<const uint32*>((const uint8*)Memory - sizeof(FSliceHeader));
	const uint32 HeaderOffset = (PossibleFlags & HAS_PAD_FLAG_BIT)
		? 2u * sizeof(FSliceHeader) : sizeof(FSliceHeader);
	FSliceHeader* Slice = (FSliceHeader*)((uint8*)Memory - HeaderOffset);

#if ENABLE_RIG_ALLOCATION_LOGS
	const uint32 FreedSliceSize = GetSize(Slice);
#endif

	FreeSlice(Slice);

#if ENABLE_RIG_ALLOCATION_LOGS
	FPlatformMisc::LowLevelOutputDebugStringf(TEXT("****** Free : %08x - Size : %d - Allocator: [%08x] - Blocks : %d - FreeSlices : %d - FreeSpace : %u ******\n"), (uintptr_t)Memory, FreedSliceSize, (uintptr_t)this, NumAllocatedBlocks, FreeList.Num(), TailFreeSize & SIZE_MASK);
#endif
#if ENABLE_RIG_ALLOCATION_CHECKS
	CheckMemory();
#endif
}

#if !UE_BUILD_SHIPPING
void FLocalBlockAllocator::CheckMemory() const
{
	for (const FBlockHeader& BlockHeader : MemoryBlocks)
	{
		uint32 TotalMemory = 0;

		if (const FSliceHeader* InitialSlice = (const FSliceHeader*)BlockHeader.MemoryBlock)
		{
			const FSliceHeader* CurrentSlice = InitialSlice;
			check(GetPrevSliceOffset(CurrentSlice) == UINT32_MAX);

			while (CurrentSlice != nullptr)
			{
				TotalMemory += GetSize(CurrentSlice);

				const FSliceHeader* NextSlice = GetNextSlice(BlockHeader, CurrentSlice);
				if (NextSlice != nullptr)
				{
					check(GetPrevSliceOffset(NextSlice) == GetSliceOffset(CurrentSlice));
				}

				check(CurrentSlice == InitialSlice || GetPrevSliceOffset(CurrentSlice) != UINT32_MAX);
				if (GetPrevSliceOffset(CurrentSlice) != UINT32_MAX)
				{
					const FSliceHeader* PrevSlice = GetSlice(BlockHeader, GetPrevSliceOffset(CurrentSlice));
					check(GetNextSlice(BlockHeader, PrevSlice) == CurrentSlice);
				}

				CurrentSlice = NextSlice;
			}
		}
		check(TotalMemory == BlockHeader.BlockSize);
	}
}

FString FLocalBlockAllocator::DumpMemory() const
{
	TStringBuilder<32768> OutData;

	OutData.Appendf(TEXT("*** Num Blocks : [%d] - Total Allocated Memory[% d] ***\n")
		, GetNumAllocatedBlocks()
		, AllocatedSize);

	for (int32 BlockIndex = 0; BlockIndex < MemoryBlocks.Num(); BlockIndex++)
	{
		const FBlockHeader& BlockHeader = MemoryBlocks[BlockIndex];
		if (BlockHeader.MemoryBlock != nullptr)
		{
			OutData.Appendf(TEXT("Block [%d] - Size [%d] \n")
				, BlockIndex
				, BlockHeader.BlockSize);

			const FSliceHeader* CurrentSlice = (const FSliceHeader*)BlockHeader.MemoryBlock;
			check(GetPrevSliceOffset(CurrentSlice) == UINT32_MAX);

			uint32 SliceIndex = 0;
			while (CurrentSlice != nullptr)
			{
				const uint32 CurrentSliceOffset = GetSliceOffset(CurrentSlice);
				OutData.Appendf(TEXT("%d \t\t\t - Offset [%08x] - Prev [%08x] - State [%s] - Size [%d] \n")
					, SliceIndex
					, CurrentSliceOffset
					, GetPrevSliceOffset(CurrentSlice)
					, IsSliceFree(CurrentSlice) ? TEXT("FREE") : TEXT("----")
					, GetSize(CurrentSlice));

				CurrentSlice = GetNextSlice(BlockHeader, CurrentSlice);
				SliceIndex++;
			}
		}
	}

	return OutData.ToString();
}

int32 FLocalBlockAllocator::CountLiveAllocations() const
{
	int32 Count = 0;
	for (const FBlockHeader& BlockHeader : MemoryBlocks)
	{
		if (BlockHeader.MemoryBlock == nullptr)
		{
			continue;
		}
		const FSliceHeader* CurrentSlice = (const FSliceHeader*)BlockHeader.MemoryBlock;
		while (CurrentSlice != nullptr)
		{
			if (!IsSliceFree(CurrentSlice))
			{
				++Count;
			}
			CurrentSlice = GetNextSlice(BlockHeader, CurrentSlice);
		}
	}
	return Count;
}

bool FLocalBlockAllocator::ContainsLiveAllocation(const void* Ptr) const
{
	if (Ptr == nullptr)
	{
		return false;
	}
	const uint32 PossibleFlags = *reinterpret_cast<const uint32*>((const uint8*)Ptr - sizeof(FSliceHeader));
	const uint32 HeaderOffset = (PossibleFlags & HAS_PAD_FLAG_BIT)
		? 2u * sizeof(FSliceHeader) : sizeof(FSliceHeader);
	const FSliceHeader* Slice = (const FSliceHeader*)((const uint8*)Ptr - HeaderOffset);
	const int16 BlockIndex = GetBlockIndex(Slice);
	if (!MemoryBlocks.IsValidIndex(BlockIndex))
	{
		return false;
	}
	const FBlockHeader& BlockHeader = MemoryBlocks[BlockIndex];
	const uint8* SliceAddr = (const uint8*)Slice;
	if (SliceAddr < BlockHeader.MemoryBlock || SliceAddr >= BlockHeader.MemoryBlock + BlockHeader.BlockSize)
	{
		return false;
	}
	return !IsSliceFree(Slice);
}
#endif // !UE_BUILD_SHIPPING

// ---------------------------------------------------------------------------
// FLocalBlockAllocator - Private
// ---------------------------------------------------------------------------

FLocalBlockAllocator::FSliceHeader* FLocalBlockAllocator::AllocateSlice(uint32 RequiredSize)
{
	FSliceHeader* FreeSlice = nullptr;

	check(RequiredSize > 0);

	// Fast path: TailFreeSize mirrors FreeList.Last()->SizeAndFlags, eliminating the
	// pointer chain (FreeList array -> FSliceHeader -> SizeAndFlags) on every alloc.
	if (TailFreeSize >= RequiredSize)
	{
		FreeSlice = TailFreeSlice;
	}
	else if (FreeList.Num() > 0)
	{
		// The last entry is the split remainder, which shrinks with each sequential alloc
		// and may fall below the preceding entries (which remain sorted ascending).
		// Relocate it to its correct position to reveal the largest available entry.
		// Sync the lazily-deferred tail pointer before popping it for sorting.
		FreeList[FreeList.Num() - 1] = TailFreeSlice;
		FSliceHeader* LastSlice = FreeList.Pop(EAllowShrinking::No);
		int32 InsertIdx = FreeList.Num();
		while (InsertIdx > 0 && FreeList[InsertIdx - 1]->SizeAndFlags > LastSlice->SizeAndFlags)
		{
			--InsertIdx;
		}
		// Shift FreeListIndex for entries displaced right by the insertion.
		for (int32 i = InsertIdx; i < FreeList.Num(); ++i)
		{
			SetFreeListIndex(FreeList[i], (int16)(i + 1));
		}
		FreeList.Insert(LastSlice, InsertIdx);
		SetFreeListIndex(LastSlice, (int16)InsertIdx);
		// Always sync tail caches to the new sorted tail, even if no fit was found.
		// Keeps TailFreeSlice == FreeList.Last() so AddSliceToFreeList's lazy-sync
		// write is correct when AllocateBlock is called immediately after.
		TailFreeSlice  = FreeList.Last();
		TailFreeSize   = TailFreeSlice->SizeAndFlags;
		TailBlockIndex = GetBlockIndex(TailFreeSlice);
		TailBlockBase  = MemoryBlocks[TailBlockIndex].MemoryBlock;
		TailBlockSize  = MemoryBlocks[TailBlockIndex].BlockSize;
		if (TailFreeSize >= RequiredSize)
		{
			FreeSlice = TailFreeSlice;
		}
	}

	if (FreeSlice == nullptr)
	{
		// CoalesceAll finds free slices (IsFree=true) not yet in FreeList and merges
		// adjacent ones. Guarded by bHasUncoalescedFreeSlices to skip scanning when
		// nothing has been freed since the last coalesce or reset.
		if (bHasUncoalescedFreeSlices)
		{
			CoalesceAll();
		}
		if (FreeList.Num() > 0)
		{
			// CoalesceAll rebuilds FreeList in block-walk order; find the largest entry.
			int32 LargestIdx = 0;
			for (int32 Idx = 1; Idx < FreeList.Num(); ++Idx)
			{
				if ((FreeList[Idx]->SizeAndFlags & SIZE_MASK) > (FreeList[LargestIdx]->SizeAndFlags & SIZE_MASK))
				{
					LargestIdx = Idx;
				}
			}
			if ((FreeList[LargestIdx]->SizeAndFlags & SIZE_MASK) >= RequiredSize)
			{
				if (LargestIdx != FreeList.Num() - 1)
				{
					Swap(FreeList[LargestIdx], FreeList[FreeList.Num() - 1]);
					SetFreeListIndex(FreeList[LargestIdx], (int16)LargestIdx);
					SetFreeListIndex(FreeList[FreeList.Num() - 1], (int16)(FreeList.Num() - 1));
				}
				TailFreeSlice  = FreeList.Last();
				TailFreeSize   = TailFreeSlice->SizeAndFlags;
				TailBlockIndex = GetBlockIndex(TailFreeSlice);
				TailBlockBase  = MemoryBlocks[TailBlockIndex].MemoryBlock;
				TailBlockSize  = MemoryBlocks[TailBlockIndex].BlockSize;
				FreeSlice      = TailFreeSlice;
			}
		}
		if (FreeSlice == nullptr)
		{
			AllocateBlock(RequiredSize);
			// AddSliceToFreeList (called inside AllocateBlock) already updated all tail caches.
			FreeSlice = TailFreeSlice;
		}
	}

	// Only fragment if the size is big enough to have some extra space.
	// Safe to compare SizeAndFlags directly: flag bits (0-2) <= 7 and the RHS is a multiple of 8,
	// so the comparison result matches GetSize(FreeSlice) >= RequiredSize + MIN_EXTRA_SPACE_TO_SPLIT.
	if (TailFreeSize >= RequiredSize + MIN_EXTRA_SPACE_TO_SPLIT)
	{
		// Use cached TailBlockBase/TailBlockIndex/TailBlockSize to avoid any load through
		// FreeSlice's packed header or MemoryBlocks[].
		FSliceHeader* NewFreeSlice     = (FSliceHeader*)((uint8*)FreeSlice + RequiredSize);
		const uint32  NewFreeSize      = TailFreeSize - RequiredSize;  // IS_FREE in bit 0 preserved
		const uint32  FreeSliceOffsetDiv8 = (uint32)((const uint8*)FreeSlice - TailBlockBase) / ALLOC_MIN_ALIGNMENT;
		check(FreeSliceOffsetDiv8 < PREV_OFFSET_SENTINEL);

		NewFreeSlice->SizeAndFlags       = NewFreeSize;
		NewFreeSlice->PrevOffsetAndBlock = (FreeSliceOffsetDiv8 << PREV_OFFSET_SHIFT) | (uint32)(uint8)TailBlockIndex;

		// Patch the next-next slice's PrevSliceOffset when present (rare: only when NewFreeSlice
		// is not the last slice in the block). Uses TailBlockBase/TailBlockSize -- no MemoryBlocks load.
		const uint32 NewFreeSliceOffset = (uint32)((const uint8*)NewFreeSlice - TailBlockBase);
		const uint32 NextNextOffset     = NewFreeSliceOffset + (NewFreeSize & SIZE_MASK);
		if (UNLIKELY(NextNextOffset < TailBlockSize))
		{
			FSliceHeader* NextNextSlice = (FSliceHeader*)(TailBlockBase + NextNextOffset);
			// Write prev+block directly; NextNextSlice is in the same block (TailBlockIndex).
			NextNextSlice->PrevOffsetAndBlock =
				((NewFreeSliceOffset / ALLOC_MIN_ALIGNMENT) << PREV_OFFSET_SHIFT) | (uint32)(uint8)TailBlockIndex;
		}

		// One write: new size with all flags cleared (was IsFree). BlockIndex stays in PrevOffsetAndBlock.
		FreeSlice->SizeAndFlags = RequiredSize;

		// NewFreeSlice takes FreeSlice's slot in the FreeList (same position, different pointer).
		// Avoids Pop + Add which would just shrink then grow the array by one.
		// On the common single-entry path all consumers (RemoveFromFreeList, sort path, exact-fit
		// path) sync TailFreeSlice into FreeList[LastIdx] before reading it, so the backing-store
		// write can be skipped -- only the in-slice index needs updating.
		if (LIKELY(FreeList.Num() == 1))
		{
			SetFreeListIndex(NewFreeSlice, 0);
		}
		else
		{
			const int32 TailIdx = FreeList.Num() - 1;
			FreeList[TailIdx] = NewFreeSlice;
			SetFreeListIndex(NewFreeSlice, (int16)TailIdx);
		}

		// Update tail caches; block is unchanged so TailBlockBase/TailBlockIndex/TailBlockSize stay.
		TailFreeSlice = NewFreeSlice;
		TailFreeSize  = NewFreeSize;
	}
	else
	{
		// Exact fit: sync the lazily-deferred tail entry before popping it.
		FreeList[FreeList.Num() - 1] = TailFreeSlice;
		FreeList.Pop(EAllowShrinking::No);
		FreeSlice->SizeAndFlags &= ~IS_FREE_FLAG_BIT;

		// Update tail caches to reflect the new tail after the pop.
		if (FreeList.Num() > 0)
		{
			TailFreeSlice  = FreeList.Last();
			TailFreeSize   = TailFreeSlice->SizeAndFlags;
			TailBlockIndex = GetBlockIndex(TailFreeSlice);
			TailBlockBase  = MemoryBlocks[TailBlockIndex].MemoryBlock;
			TailBlockSize  = MemoryBlocks[TailBlockIndex].BlockSize;
		}
		else
		{
			TailFreeSlice  = nullptr;
			TailFreeSize   = 0;
			TailBlockBase  = nullptr;
			TailBlockSize  = 0;
			TailBlockIndex = INDEX_NONE;
		}
	}

	MemoryBlocks[GetBlockIndex(FreeSlice)].LiveAllocationCount++;
	return FreeSlice;
}

void* FLocalBlockAllocator::AllocateOverAligned(uint32 NumBytes, uint32 Alignment)
{
	// Alignment > ALLOC_MIN_ALIGNMENT: reserve an extra sizeof(FSliceHeader) bytes between
	// the header and user data, marked with HAS_PAD_FLAG_BIT, so Free() can find the header.
	const uint32 RequiredSize = Align(2u * sizeof(FSliceHeader) + NumBytes, Alignment);
	FSliceHeader* Slice = AllocateSlice(RequiredSize);
	uint8* const NaturalPtr = (uint8*)Slice + sizeof(FSliceHeader);
	if (IsAligned(NaturalPtr, Alignment))
	{
		// Slice+8 already satisfies the alignment; no pad or marker needed.
		return NaturalPtr;
	}
	// Slice+8 falls on the wrong boundary; write pad marker and step to Slice+16.
	// The marker has HAS_PAD_FLAG_BIT set so Free() can detect it.
	*reinterpret_cast<uint32*>(NaturalPtr) = HAS_PAD_FLAG_BIT;
	return NaturalPtr + sizeof(FSliceHeader);
}

void FLocalBlockAllocator::FreeSlice(FSliceHeader* Slice)
{
	check(Slice && !IsSliceFree(Slice));

	const int16 BlockIndex = GetBlockIndex(Slice);
	check(MemoryBlocks.IsValidIndex(BlockIndex));
	FBlockHeader& BlockHeader = MemoryBlocks[BlockIndex];

	--BlockHeader.LiveAllocationCount;

	// If the block is now fully free and is not the only block, reclaim it.
	// Scan FreeList for split-remainder entries from this block and remove them.
	if (BlockHeader.LiveAllocationCount == 0 && GetNumAllocatedBlocks() > 1)
	{
		// AllocateSlice's single-entry fast path skips the FreeList[0] backing-store
		// write, leaving FreeList[LastIdx] stale. Sync before iterating, same as every
		// other consumer (RemoveFromFreeList, sort path, exact-fit path) does.
		if (FreeList.Num() > 0)
		{
			FreeList[FreeList.Num() - 1] = TailFreeSlice;
		}
		for (int32 Idx = FreeList.Num() - 1; Idx >= 0; --Idx)
		{
			if (GetBlockIndex(FreeList[Idx]) == BlockIndex)
			{
				RemoveFromFreeList(FreeList[Idx]);
			}
		}
		FreeBlock(BlockIndex);
		return;
	}

	// Mark free without adding to FreeList. CoalesceAll (triggered from AllocateSlice
	// on a full miss) finds this slice via the IsFree flag and adds it to FreeList.
	bHasUncoalescedFreeSlices = true;
	SetSliceFree(Slice, true);
	SetFreeListIndex(Slice, (int16)INDEX_NONE);
}

int32 FLocalBlockAllocator::AllocateBlock(uint32 InNewMemorySize, uint32 Alignment)
{
	LLM_SCOPE_BYTAG(ControlRig_Hierarchy_Elements);
	// Each grow adds the larger of MAX_GROW_BLOCK_SIZE and an eighth of the allocation, and never more
	// than the allocation itself, keeping the block count O(log N). The request wins if it exceeds that.
	// For the initial block, honour the requested size with a 2 K floor.
	const uint32 MinBlockSize = (NumAllocatedBlocks > 0)
		? FMath::Min(AllocatedSize, FMath::Max((uint32)CVarRigMaxGrowBlockSize.GetValueOnAnyThread(), AllocatedSize / 8))
		: (uint32)CVarRigMinBlockSize.GetValueOnAnyThread();
	// The whole-block free slice takes the block size as its own size, so it carries the slice alignment.
	InNewMemorySize = Align(FMath::Max(InNewMemorySize, MinBlockSize), ALLOC_MIN_ALIGNMENT);

	// PrevOffsetAndBlock stores the prev offset in 24 bits scaled by ALLOC_MIN_ALIGNMENT,
	// capping a single block at (PREV_OFFSET_SENTINEL - 1) * 8 = ~128 MiB. No single rig
	// element approaches this limit; Reset() already clamps its hint before calling here.
	static constexpr uint32 MaxBlockBytes = (PREV_OFFSET_SENTINEL - 1) * ALLOC_MIN_ALIGNMENT;
	checkf(InNewMemorySize <= MaxBlockBytes,
		TEXT("FLocalBlockAllocator: single slot %u B exceeds the 128 MiB block encoding limit."), InNewMemorySize);

	FBlockHeader* BlockHeader = nullptr;

	int32 FreeBlockIndex = FindFreeBlockIndex();
	if (FreeBlockIndex != INDEX_NONE)
	{
		BlockHeader = &MemoryBlocks[FreeBlockIndex];
	}
	else
	{
		// Verify capacity BEFORE growing so the 257th block can never wrap to block index 0.
		// In Shipping, check() is compiled out; without this guard, MemoryBlocks.Num() == 256 would
		// store (uint8)256 = 0 in PrevOffsetAndBlock, silently aliasing every slice to block 0.
		checkf(MemoryBlocks.Num() < (int32)MAX_BLOCK_COUNT,
			TEXT("FLocalBlockAllocator: MemoryBlocks would exceed 8-bit block index (%d)."), MemoryBlocks.Num());
		BlockHeader = &MemoryBlocks.AddDefaulted_GetRef();
		FreeBlockIndex = MemoryBlocks.Num() - 1;
	}

	BlockHeader->MemoryBlock = (uint8*)(FMemory::Malloc(InNewMemorySize, Alignment));
	BlockHeader->BlockSize = InNewMemorySize;

	FSliceHeader* FreeSpaceSlice = (FSliceHeader*)(BlockHeader->MemoryBlock);
	checkf(FreeBlockIndex < (int32)MAX_BLOCK_COUNT, TEXT("FLocalBlockAllocator: MemoryBlocks exceeded 8-bit block index (%d)."), FreeBlockIndex);
	// Two writes to initialise the whole-block free slice: size-with-no-flags, prev-sentinel+block-index.
	FreeSpaceSlice->SizeAndFlags = InNewMemorySize;
	FreeSpaceSlice->PrevOffsetAndBlock = (PREV_OFFSET_SENTINEL << PREV_OFFSET_SHIFT) | (uint32)FreeBlockIndex;
	AddSliceToFreeList(FreeSpaceSlice);

	AllocatedSize += InNewMemorySize;
	NumAllocatedBlocks++;

#if ENABLE_RIG_ALLOCATION_LOGS
	FPlatformMisc::LowLevelOutputDebugStringf(TEXT("****** AllocBlock : %d - Size : %d - Allocator: [%08x] - Blocks : %d - FreeSlices : %d - FreeSpace : %u ******\n"), FreeBlockIndex, InNewMemorySize, (uintptr_t)this, NumAllocatedBlocks, FreeList.Num(), TailFreeSize & SIZE_MASK);
#endif
#if ENABLE_RIG_ALLOCATION_CHECKS
	CheckMemory();
#endif

	return FreeBlockIndex;
}

void FLocalBlockAllocator::FreeBlock(int32 InBlockIndex)
{
	check(MemoryBlocks.IsValidIndex(InBlockIndex));

	const FBlockHeader& BlockHeader = MemoryBlocks[InBlockIndex];
#if ENABLE_RIG_ALLOCATION_CHECKS
	const FSliceHeader* FreeSpaceSlice = (const FSliceHeader*)(BlockHeader.MemoryBlock);
	check(FreeSpaceSlice != nullptr
		&& GetBlockIndex(FreeSpaceSlice) == (int16)InBlockIndex);
#endif // ENABLE_RIG_ALLOCATION_CHECKS

#if ENABLE_RIG_ALLOCATION_LOGS
	FPlatformMisc::LowLevelOutputDebugStringf(TEXT("****** FreeBlock : %d - Size : %d - Allocator: [%08x] - Blocks : %d - FreeSlices : %d - FreeSpace : %u ******\n"), InBlockIndex, BlockHeader.BlockSize, (uintptr_t)this, NumAllocatedBlocks - 1, FreeList.Num(), TailFreeSize & SIZE_MASK);
#endif
#if ENABLE_RIG_ALLOCATION_CHECKS
	CheckMemory();
#endif

	AllocatedSize -= BlockHeader.BlockSize;
	MemoryBlocks[InBlockIndex] = FBlockHeader();
	NumAllocatedBlocks--;
}

int32 FLocalBlockAllocator::FindFreeBlockIndex() const
{
	const int32 NumBlocks = MemoryBlocks.Num();
	for (int32 BlockIndex = 0; BlockIndex < NumBlocks; BlockIndex++)
	{
		const FBlockHeader& BlockHeader = MemoryBlocks[BlockIndex];
		if (BlockHeader.MemoryBlock == nullptr)
		{
			return BlockIndex;
		}
	}
	return INDEX_NONE;
}

void FLocalBlockAllocator::FreeMemory()
{
	FreeList.Reset();
	MemoryBlocks.Reset();  // Destructors handle logging
	AllocatedSize      = 0;
	NumAllocatedBlocks = 0;
	TailFreeSlice  = nullptr;
	TailFreeSize   = 0;
	TailBlockBase  = nullptr;
	TailBlockSize  = 0;
	TailBlockIndex = INDEX_NONE;
	bHasUncoalescedFreeSlices = false;
}

void FLocalBlockAllocator::AddSliceToFreeList(FSliceHeader* InSlice)
{
	check(InSlice != nullptr);
	check(GetSize(InSlice) > 0);
	checkf(FreeList.Num() <= MAX_int16, TEXT("FLocalBlockAllocator: FreeList exceeded int16 index capacity (%d)."), FreeList.Num());
	// Sync the lazily-deferred tail entry before appending so the sort path sees correct
	// SizeAndFlags for all existing entries if it is triggered after this add.
	if (FreeList.Num() > 0)
	{
		FreeList[FreeList.Num() - 1] = TailFreeSlice;
	}
	SetFreeListIndex(InSlice, (int16)FreeList.Num());
	SetSliceFree(InSlice, true);
	FreeList.Add(InSlice);
	TailFreeSlice  = InSlice;
	TailFreeSize   = InSlice->SizeAndFlags;
	TailBlockIndex = GetBlockIndex(InSlice);
	TailBlockBase  = MemoryBlocks[TailBlockIndex].MemoryBlock;
	TailBlockSize  = MemoryBlocks[TailBlockIndex].BlockSize;
}

void FLocalBlockAllocator::RemoveFromFreeList(FSliceHeader* InSlice)
{
	check(InSlice != nullptr);
	check(IsSliceFree(InSlice));

	// Sync the lazily-deferred tail entry so FreeList[LastIdx] is correct before we use it.
	const int32 LastIdx = FreeList.Num() - 1;
	FreeList[LastIdx]   = TailFreeSlice;

	const int32 Idx = (int32)GetFreeListIndex(InSlice);

	if (Idx != LastIdx)
	{
		FreeList[Idx] = TailFreeSlice;  // == FreeList[LastIdx] after sync above
		SetFreeListIndex(FreeList[Idx], (int16)Idx);
	}
	SetSliceFree(InSlice, false);
	FreeList.Pop(EAllowShrinking::No);
	if (FreeList.Num() > 0)
	{
		TailFreeSlice  = FreeList.Last();
		TailFreeSize   = TailFreeSlice->SizeAndFlags;
		TailBlockIndex = GetBlockIndex(TailFreeSlice);
		TailBlockBase  = MemoryBlocks[TailBlockIndex].MemoryBlock;
		TailBlockSize  = MemoryBlocks[TailBlockIndex].BlockSize;
	}
	else
	{
		TailFreeSlice  = nullptr;
		TailFreeSize   = 0;
		TailBlockBase  = nullptr;
		TailBlockSize  = 0;
		TailBlockIndex = INDEX_NONE;
	}
}

void FLocalBlockAllocator::CoalesceAll()
{
	bHasUncoalescedFreeSlices = false;
	// Clear FreeList and all tail caches; rebuild after merging.
	FreeList.Reset();
	TailFreeSlice  = nullptr;
	TailFreeSize   = 0;
	TailBlockBase  = nullptr;
	TailBlockSize  = 0;
	TailBlockIndex = INDEX_NONE;

	for (int32 BlockIdx = 0; BlockIdx < MemoryBlocks.Num(); ++BlockIdx)
	{
		const FBlockHeader& BlockHeader = MemoryBlocks[BlockIdx];
		if (BlockHeader.MemoryBlock == nullptr)
		{
			continue;
		}

		FSliceHeader* Slice = (FSliceHeader*)BlockHeader.MemoryBlock;
		while (Slice != nullptr)
		{
			if (!IsSliceFree(Slice))
			{
				Slice = GetNextSlice(BlockHeader, Slice);
				continue;
			}

			// Absorb all consecutive free neighbors into Slice.
			FSliceHeader* Next = GetNextSlice(BlockHeader, Slice);
			while (Next != nullptr && IsSliceFree(Next))
			{
				// Hoist read while loop guard still proves Next != nullptr; silences MSVC C28182.
				const uint32 NextSize = Next->SizeAndFlags & SIZE_MASK;
				FSliceHeader* NextNext = GetNextSlice(BlockHeader, Next);
				if (NextNext != nullptr)
				{
					const uint32 SliceOffset = (uint32)((const uint8*)Slice - BlockHeader.MemoryBlock);
					SetPrevSliceOffset(NextNext, SliceOffset);
				}
				// Add only Next's size; preserves Slice's IsFree bit.
				Slice->SizeAndFlags += NextSize;
				Next = NextNext;
			}

			AddSliceToFreeList(Slice);
			Slice = Next;
		}
	}
}

FLocalBlockAllocator::FSliceHeader* FLocalBlockAllocator::GetSlice(const FBlockHeader& InBlockHeader, uint32 SliceOffset) const
{
	FSliceHeader* Slice = (FSliceHeader*)(InBlockHeader.MemoryBlock + SliceOffset);
	return Slice;
}

uint32 FLocalBlockAllocator::GetSliceOffset(const FSliceHeader* Slice) const
{
	const int16 BlockIndex = GetBlockIndex(Slice);
	check(MemoryBlocks.IsValidIndex(BlockIndex));
	const FBlockHeader& BlockHeader = MemoryBlocks[BlockIndex];
	const uint32 Offset = (uint32)((const uint8*)(Slice) - BlockHeader.MemoryBlock);
	check(Offset < BlockHeader.BlockSize);
	return Offset;
}

int32 FLocalBlockAllocator::GetNumAllocatedBlocks() const
{
	return NumAllocatedBlocks;
}
