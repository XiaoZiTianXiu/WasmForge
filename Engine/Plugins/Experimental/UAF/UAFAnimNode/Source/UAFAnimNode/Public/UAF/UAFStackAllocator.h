// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#define UE_API UAFANIMNODE_API

namespace UE::UAF
{
	class FUAFStackAllocator;

	/**
	 * FUAFStackFrame
	 *
	 * Encapsulates a stack frame within an FUAFStackAllocator instance.
	 */
	class FUAFStackFrame
	{
	public:
		// Constructs an invalid stack frame
		FUAFStackFrame();

		// Returns whether or not this stack frame represents a valid value
		bool IsValid() const;

		// Equality testing
		bool operator==(FUAFStackFrame Other) const;
		bool operator!=(FUAFStackFrame Other) const;

	private:
		explicit FUAFStackFrame(uint8* StackBase);

		// Use a small non-zero constant to mark our invalid stack base as that leads to leaner assembly when loading a constant
		// Zero is a valid stack base because a stack frame can be pushed before any blocks are allocated
		// Popping a stack frame with a zero base will pop every block
		static constexpr intptr_t INVALID_STACK_BASE = static_cast<intptr_t>(1);

		// The start of the stack frame within the block where it was allocated from
		uint8* StackBase;

		// Stack frames are intentionally kept as lean as possible: a single pointer.

		friend FUAFStackAllocator;
	};

	/**
	 * FUAFStackAllocator
	 *
	 * A stack frame based allocator.
	 * Stack frames are pushed and popped manually in LIFO order.
	 * When a frame is popped, the memory is reclaimed but destructors are not called.
	 * 
	 * The allocator can be primed with external scratch memory. For example:
	 * 
	 * FUAFStackAllocator MyAllocator;
	 * 
	 * uint8 ScratchBlock[1024];
	 * MyAllocator.AddScratchBlock(ScratchBlock, 1024);
	 * 
	 * {
	 *    FUAFStackFrame Frame = MyAllocator.PushFrame();
	 * 
	 *    // Ptr1, Ptr2, and Ptr3 will use our scratch block if they can fit within
	 *    uint8* Ptr1 = MyAllocator.Allocate(32);
	 * 
	 *    // Placement new can be used to allocate
	 *    FMyType* Ptr2 = new(MyAllocator) FMyType();
	 *    int32 Ptr3 = new(MyAllocator) int32[4];
	 * 
	 *    MyAllocator.PopFrame(Frame);
	 * }
	 * 
	 * This allocator differs from other stack based allocators within UE.
	 * 
	 * Compared to FMemStack:
	 *  - Stack frames are popped manually (not scoped) to reduce mark/frame overhead.
	 *  - Stack frame popped does not return blocks to the system/pool, they are retained until the allocator is destroyed.
	 *  - The allocator can be primed with externally owned blocks to reduce allocation churn.
	 *  - The hot path is as lean as possible, leveraging branching hints and inlining where appropriate.
	 * 
	 * Compared to FVirtualStackAllocator:
	 *  - Stack frames are popped manually (not scoped) to reduce mark/frame overhead.
	 *  - The allocator can be primed with externally owned blocks to reduce allocation churn.
	 *  - The allocator maximum size does not need to be known ahead of time and avoids the need for specifying an
	 *    arbitrarily large size.
	 *  - The hot path is as lean as possible, leveraging branching hints and inlining where appropriate.
	 */
	class FUAFStackAllocator
	{
	public:
		UE_NONCOPYABLE(FUAFStackAllocator);	// We disallow copy/move semantics

		FUAFStackAllocator();
		UE_API ~FUAFStackAllocator();

		// Pushes a new stack frame
		// All future allocations will belong to this stack frame until a new one is pushed or until it is popped
		FUAFStackFrame PushFrame();

		// Pops a stack frame, restoring the previous one
		// This frees the memory used by all the allocations within this frame but it does not call destructors
		void PopFrame(const FUAFStackFrame& Frame);

		// Allocates the specified number of bytes with their desired alignment
		uint8* Allocate(size_t Size, size_t Alignment);

		// Adds a scratch block to this allocator
		// Scratch blocks can be used to prime the allocator with stack or heap memory that is allocated alongside
		// something else. This can be used to avoid always performing a heap allocation internally when the
		// allocator is first used.
		UE_API void AddScratchBlock(uint8* BlockBase, size_t BlockSize);

	private:
		// The size of each block we internally allocate by default
		// If a larger allocation is requested, a larger block will be used
		static constexpr int32 DEFAULT_BLOCK_SIZE = 64 * 1024;

		// A small header that lives at the base of the block, the rest of the block memory follows it
		struct FBlockHeader
		{
			// A pointer to our previous block
			// When a block is in use, this points to the block that was in use before us (or nullptr if we are the first)
			// When a block is free, this points to another free block
			FBlockHeader* PrevBlock = nullptr;

			// The size of our block in bytes
			size_t Size = 0;

			// Whether or not our block was given to us externally via AddScratchBlock(..)
			// External blocks are not owned by the allocator and cannot be freed
			bool bIsExternal = false;

			// Block memory follows this header
		};

		// Allocates memory from a free block or a new one
		// Ensure we don't inline as this is a cold path that isn't commonly taken and we want the hot path as lean as possible
		UE_API FORCENOINLINE uint8* AllocateWithNextBlock(size_t Size, size_t Alignment);

		// Pops blocks until we can restore our stack frame
		// Ensure we don't inline as this is a cold path that isn't commonly taken and we want the hot path as lean as possible
		UE_API FORCENOINLINE void PopBlocks(const FUAFStackFrame& Frame);

		// Points at the start of our current block
		uint8* StackBlockStart = nullptr;

		// Points 1 past the end of the of the current block
		uint8* StackBlockEnd = nullptr;

		// The position of the stack within the current block
		uint8* StackPosition = nullptr;

		// The block currently in use
		FBlockHeader* CurrentBlock = nullptr;

		// The first free block
		FBlockHeader* FreeBlocks = nullptr;

#if DO_CHECK
		// The current live stack frames, must be popped in reverse order (LIFO)
		TArray<FUAFStackFrame> LiveStackFrames;
#endif
	};
}

// Placement new operators
void* operator new(size_t Size, UE::UAF::FUAFStackAllocator& Allocator);
void* operator new(size_t Size, std::align_val_t Alignment, UE::UAF::FUAFStackAllocator& Allocator);
void* operator new[](size_t Size, UE::UAF::FUAFStackAllocator& Allocator);
void* operator new[](size_t Size, std::align_val_t Alignment, UE::UAF::FUAFStackAllocator& Allocator);

//////////////////////////////////////////////////////////////////////////
// Inline implementation

namespace UE::UAF
{
	inline FUAFStackFrame::FUAFStackFrame()
		: StackBase(reinterpret_cast<uint8*>(INVALID_STACK_BASE))
	{
	}

	inline FUAFStackFrame::FUAFStackFrame(uint8* InStackBase)
		: StackBase(InStackBase)
	{
	}

	inline bool FUAFStackFrame::IsValid() const
	{
		return reinterpret_cast<intptr_t>(StackBase) != INVALID_STACK_BASE;
	}

	inline bool FUAFStackFrame::operator==(FUAFStackFrame Other) const
	{
		return StackBase == Other.StackBase;
	}

	inline bool FUAFStackFrame::operator!=(FUAFStackFrame Other) const
	{
		return StackBase != Other.StackBase;
	}

	inline FUAFStackAllocator::FUAFStackAllocator() = default;

	inline FUAFStackFrame FUAFStackAllocator::PushFrame()
	{
#if DO_CHECK
		LiveStackFrames.Push(FUAFStackFrame(StackPosition));
#endif

		return FUAFStackFrame(StackPosition);
	}

	inline void FUAFStackAllocator::PopFrame(const FUAFStackFrame& Frame)
	{
#if DO_CHECK
		checkf(Frame.IsValid(), TEXT("Cannot pop an invalid stack frame."));
		checkf(!LiveStackFrames.IsEmpty(), TEXT("Cannot pop a stack frame with an empty stack."));
		checkf(LiveStackFrames.Last() == Frame, TEXT("Stack frames must be pushed in reverse order (LIFO)."));
		LiveStackFrames.Pop();
#endif

		if (Frame.StackBase >= StackBlockStart && Frame.StackBase <= StackBlockEnd) [[likely]]
		{
			// Our frame is within the current block, just restore the stack position
			StackPosition = Frame.StackBase;
		}
		else
		{
			// We have to pop the current block (and maybe more), this is unlikely
			PopBlocks(Frame);
		}
	}

	inline uint8* FUAFStackAllocator::Allocate(size_t Size, size_t Alignment)
	{
#if DO_CHECK
	checkf(!LiveStackFrames.IsEmpty(), TEXT("Cannot allocate without a live stack frame."));
	checkf((Alignment > 0) && ((Alignment & (Alignment - 1)) == 0), TEXT("Invalid alignment specified: must be non-zero and a power of two."));
#endif

		uint8* Result = Align(StackPosition, Alignment);
		uint8* NewStackPosition = Result + Size;
		if (NewStackPosition <= StackBlockEnd) [[likely]]
		{
			// Our allocation fits within the current block, update our stack position and return it
			StackPosition = NewStackPosition;
		}
		else
		{
			// Our allocation is too large for the remaining space, fetch a new block
			Result = AllocateWithNextBlock(Size, Alignment);
		}

		return Result;
	}
}

inline void* operator new(size_t Size, UE::UAF::FUAFStackAllocator& Allocator)
{
	return Allocator.Allocate(Size, __STDCPP_DEFAULT_NEW_ALIGNMENT__);
}

inline void* operator new(size_t Size, std::align_val_t Alignment, UE::UAF::FUAFStackAllocator& Allocator)
{
	return Allocator.Allocate(Size, (size_t)Alignment);
}

inline void* operator new[](size_t Size, UE::UAF::FUAFStackAllocator& Allocator)
{
	return Allocator.Allocate(Size, __STDCPP_DEFAULT_NEW_ALIGNMENT__);
}

inline void* operator new[](size_t Size, std::align_val_t Alignment, UE::UAF::FUAFStackAllocator& Allocator)
{
	return Allocator.Allocate(Size, (size_t)Alignment);
}

#undef UE_API
