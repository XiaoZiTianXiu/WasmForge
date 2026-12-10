// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/UAFStackAllocator.h"

#include "Misc/MemStack.h"

namespace UE::UAF
{
	FUAFStackAllocator::~FUAFStackAllocator()
	{
#if DO_CHECK
		checkf(LiveStackFrames.IsEmpty(), TEXT("Destroying allocator with live stack frames."));
#endif

		if (CurrentBlock != nullptr)
		{
			checkf(CurrentBlock->PrevBlock == nullptr, TEXT("Multiple blocks remain allocated and in use, there should be at most one."));

			if (!CurrentBlock->bIsExternal)
			{
				if (CurrentBlock->Size == DEFAULT_BLOCK_SIZE)
				{
					FPageAllocator::Get().Free(CurrentBlock);
				}
				else
				{
					FMemory::Free(CurrentBlock);
				}
			}
		}

		FBlockHeader* FreeBlock = FreeBlocks;
		while (FreeBlock != nullptr)
		{
			FBlockHeader* NextFreeBlock = FreeBlock->PrevBlock;

			if (!FreeBlock->bIsExternal)
			{
				if (FreeBlock->Size == DEFAULT_BLOCK_SIZE)
				{
					FPageAllocator::Get().Free(FreeBlock);
				}
				else
				{
					FMemory::Free(FreeBlock);
				}
			}

			FreeBlock = NextFreeBlock;
		}
	}

	void FUAFStackAllocator::AddScratchBlock(uint8* BlockBase, size_t BlockSize)
	{
		checkf(BlockBase != nullptr, TEXT("Cannot add a null scratch block."));
		checkf(BlockSize >= sizeof(FBlockHeader) + alignof(FBlockHeader) + 4, TEXT("Scratch block is too small to be useful."));

		// Make sure the block header is aligned, we might waste a few bytes if that isn't the case but its fine
		uint8* AlignedBlockBase = Align(BlockBase, alignof(FBlockHeader));
		BlockSize -= AlignedBlockBase - BlockBase;

		FBlockHeader* Block = reinterpret_cast<FBlockHeader*>(AlignedBlockBase);
		Block->Size = BlockSize;
		Block->bIsExternal = true;

		if (CurrentBlock == nullptr)
		{
			// If we don't have a current block already, use this one
			Block->PrevBlock = nullptr;
			CurrentBlock = Block;

			StackBlockStart = AlignedBlockBase + sizeof(FBlockHeader);
			StackBlockEnd = AlignedBlockBase + BlockSize;
			StackPosition = StackBlockStart;
		}
		else
		{
			// Add it to the free list
			Block->PrevBlock = FreeBlocks;
			FreeBlocks = Block;
		}
	}

	uint8* FUAFStackAllocator::AllocateWithNextBlock(size_t Size, size_t Alignment)
	{
		checkf(Alignment < DEFAULT_BLOCK_SIZE, TEXT("Alignment requested is too large."));

		FBlockHeader** PrevFreeBlockPtr = &FreeBlocks;
		FBlockHeader* FreeBlock = FreeBlocks;
		while (FreeBlock != nullptr)
		{
			uint8* BlockBase = reinterpret_cast<uint8*>(FreeBlock);
			uint8* BlockStart = BlockBase + sizeof(FBlockHeader);
			uint8* BlockEnd = BlockBase + FreeBlock->Size;

			uint8* Result = Align(BlockStart, Alignment);
			uint8* NewStackPosition = Result + Size;
			if (NewStackPosition <= BlockEnd) [[likely]]
			{
				// Our allocation fits within this block, use it
				*PrevFreeBlockPtr = FreeBlock->PrevBlock;
				FreeBlock->PrevBlock = CurrentBlock;

				CurrentBlock = FreeBlock;

				StackBlockStart = BlockStart;
				StackBlockEnd = BlockEnd;
				StackPosition = NewStackPosition;

				return Result;
			}

			// Our allocation didn't fit within the block, check the next one
			PrevFreeBlockPtr = &FreeBlock->PrevBlock;
			FreeBlock = FreeBlock->PrevBlock;
		}

		// We failed to find a free block to accommodate our allocation, allocate a new one
		const size_t MinBlockSize = Size + sizeof(FBlockHeader) + Alignment;

		uint8* BlockBase;
		size_t BlockSize;

		if (MinBlockSize <= DEFAULT_BLOCK_SIZE) [[likely]]
		{
			static_assert(DEFAULT_BLOCK_SIZE == FPageAllocator::PageSize, "Default block size must match the MemStack page size to be able to share blocks.");

			// Our block size matches the MemStack pool size, use it to minimize waste (we share blocks)
			BlockSize = DEFAULT_BLOCK_SIZE;
			BlockBase = (uint8*)FPageAllocator::Get().Alloc();
		}
		else
		{
			// Our requested allocation is larger than our default block size, allocate a whole block just for it and add a whole extra block worth of space
			// to ensure the next allocation doesn't also cause a new block to be allocated
			BlockSize = Size + DEFAULT_BLOCK_SIZE;
			BlockBase = (uint8*)FMemory::Malloc(BlockSize);
		}

		FBlockHeader* Block = reinterpret_cast<FBlockHeader*>(BlockBase);
		Block->PrevBlock = CurrentBlock;
		Block->Size = BlockSize;
		Block->bIsExternal = false;

		CurrentBlock = Block;

		StackBlockStart = BlockBase + sizeof(FBlockHeader);
		StackBlockEnd = BlockBase + BlockSize;

		uint8* Result = Align(StackBlockStart, Alignment);
		uint8* NewStackPosition = Result + Size;
		checkf(NewStackPosition <= StackBlockEnd, TEXT("Allocation should fit within our block."));

		StackPosition = NewStackPosition;

		return Result;
	}

	void FUAFStackAllocator::PopBlocks(const FUAFStackFrame& Frame)
	{
		// Our stack frame doesn't belong to the current block, pop as many as we need to until we can restore our stack pointer
		FBlockHeader* Block = CurrentBlock;

		// If we push and pop a frame before any blocks are allocated, we have nothing to fixup
		if (Block == nullptr) [[unlikely]]
		{
			return;
		}

		// Return our block to the free list, we know it doesn't contain our stack frame
		{
			FBlockHeader* NextBlock = Block->PrevBlock;
			Block->PrevBlock = FreeBlocks;
			FreeBlocks = Block;

			Block = NextBlock;
		}

		// Iterate over the remaining blocks
		// If we push a frame before any blocks are allocated, then when we pop it we'll reach a null block
		while (Block != nullptr)
		{
			// Check if the previous block contained our stack frame
			uint8* BlockBase = reinterpret_cast<uint8*>(Block);
			uint8* BlockStart = BlockBase + sizeof(FBlockHeader);
			uint8* BlockEnd = BlockBase + Block->Size;

			if (Frame.StackBase >= BlockStart && Frame.StackBase <= BlockEnd) [[likely]]
			{
				// Our frame is within the current block, restore the stack position
				CurrentBlock = Block;

				StackBlockStart = BlockStart;
				StackBlockEnd = BlockEnd;
				StackPosition = Frame.StackBase;
				return;
			}

			// Return our block to the free list
			{
				FBlockHeader* NextBlock = Block->PrevBlock;
				Block->PrevBlock = FreeBlocks;
				FreeBlocks = Block;

				Block = NextBlock;
			}
		}

		// We failed to find a block that contains our frame, it must have been pushed before a block was allocated
		checkf(Frame.StackBase == nullptr, TEXT("Failed to find the block that allocated the given frame."));

		CurrentBlock = nullptr;

		StackBlockStart = nullptr;
		StackBlockEnd = nullptr;
		StackPosition = nullptr;
	}
}
