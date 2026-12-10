// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "TestHarness.h"

#include "UAF/UAFStackAllocator.h"

#include <catch2/catch_test_macros.hpp>

// ---------------------------------------------------------------------------
// FUAFStackAllocator -- PushFrame / PopFrame
// ---------------------------------------------------------------------------

TEST_CASE("FUAFStackAllocator.PushPopEmptyFrame", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	FUAFStackAllocator Allocator;

	FUAFStackFrame Frame = Allocator.PushFrame();
	Allocator.PopFrame(Frame);
}

TEST_CASE("FUAFStackAllocator.NestedFramesLIFO", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	FUAFStackAllocator Allocator;

	FUAFStackFrame Outer = Allocator.PushFrame();
	{
		FUAFStackFrame Inner = Allocator.PushFrame();
		Allocator.PopFrame(Inner);
	}
	Allocator.PopFrame(Outer);
}

// ---------------------------------------------------------------------------
// FUAFStackAllocator -- Allocate basics
// ---------------------------------------------------------------------------

TEST_CASE("FUAFStackAllocator.AllocateReturnsNonNull", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	FUAFStackAllocator Allocator;
	FUAFStackFrame Frame = Allocator.PushFrame();

	uint8* Ptr = Allocator.Allocate(32, 4);

	CHECK(Ptr != nullptr);

	Allocator.PopFrame(Frame);
}

TEST_CASE("FUAFStackAllocator.AllocateRespectsAlignment", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	FUAFStackAllocator Allocator;
	FUAFStackFrame Frame = Allocator.PushFrame();

	// Burn a single byte to misalign the stack position, then request a 16-aligned allocation
	(void)Allocator.Allocate(1, 1);

	uint8* Ptr16 = Allocator.Allocate(32, 16);
	REQUIRE(Ptr16 != nullptr);
	CHECK(IsAligned(Ptr16, 16));

	uint8* Ptr64 = Allocator.Allocate(8, 64);
	REQUIRE(Ptr64 != nullptr);
	CHECK(IsAligned(Ptr64, 64));

	Allocator.PopFrame(Frame);
}

TEST_CASE("FUAFStackAllocator.SequentialAllocationsAreDistinct", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	FUAFStackAllocator Allocator;
	FUAFStackFrame Frame = Allocator.PushFrame();

	uint8* PtrA = Allocator.Allocate(32, 1);
	uint8* PtrB = Allocator.Allocate(32, 1);

	REQUIRE(PtrA != nullptr);
	REQUIRE(PtrB != nullptr);
	CHECK(PtrB >= PtrA + 32);

	Allocator.PopFrame(Frame);
}

TEST_CASE("FUAFStackAllocator.AllocationsAreWriteable", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	FUAFStackAllocator Allocator;
	FUAFStackFrame Frame = Allocator.PushFrame();

	constexpr int32 NumBytes = 128;
	uint8* Ptr = Allocator.Allocate(NumBytes, 1);
	REQUIRE(Ptr != nullptr);

	for (int32 Index = 0; Index < NumBytes; ++Index)
	{
		Ptr[Index] = static_cast<uint8>(Index & 0xFF);
	}
	for (int32 Index = 0; Index < NumBytes; ++Index)
	{
		CHECK_EQUAL(Ptr[Index], static_cast<uint8>(Index & 0xFF));
	}

	Allocator.PopFrame(Frame);
}

// ---------------------------------------------------------------------------
// FUAFStackAllocator -- Memory reclamation on pop
// ---------------------------------------------------------------------------

TEST_CASE("FUAFStackAllocator.PopReclaimsMemory", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	FUAFStackAllocator Allocator;

	uint8* FirstPtr = nullptr;
	{
		FUAFStackFrame Frame = Allocator.PushFrame();
		FirstPtr = Allocator.Allocate(64, 16);
		REQUIRE(FirstPtr != nullptr);
		Allocator.PopFrame(Frame);
	}

	// After popping, a fresh frame with the same allocation should reuse the same address
	FUAFStackFrame Frame = Allocator.PushFrame();
	uint8* SecondPtr = Allocator.Allocate(64, 16);
	REQUIRE(SecondPtr != nullptr);
	CHECK_EQUAL(SecondPtr, FirstPtr);
	Allocator.PopFrame(Frame);
}

TEST_CASE("FUAFStackAllocator.InnerPopRestoresOuterFrame", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	FUAFStackAllocator Allocator;

	FUAFStackFrame Outer = Allocator.PushFrame();

	uint8* OuterPtr = Allocator.Allocate(32, 16);
	REQUIRE(OuterPtr != nullptr);

	uint8* InnerPtrFirst = nullptr;
	{
		FUAFStackFrame Inner = Allocator.PushFrame();
		InnerPtrFirst = Allocator.Allocate(32, 16);
		REQUIRE(InnerPtrFirst != nullptr);
		CHECK(InnerPtrFirst >= OuterPtr + 32);
		Allocator.PopFrame(Inner);
	}

	// After popping the inner frame, the next allocation should reuse the same slot
	FUAFStackFrame Inner2 = Allocator.PushFrame();
	uint8* InnerPtrSecond = Allocator.Allocate(32, 16);
	REQUIRE(InnerPtrSecond != nullptr);
	CHECK_EQUAL(InnerPtrSecond, InnerPtrFirst);
	Allocator.PopFrame(Inner2);

	Allocator.PopFrame(Outer);
}

// ---------------------------------------------------------------------------
// FUAFStackAllocator -- Scratch blocks
// ---------------------------------------------------------------------------

TEST_CASE("FUAFStackAllocator.AllocatesFromScratchBlock", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	uint8 ScratchBlock[1024];

	FUAFStackAllocator Allocator;
	Allocator.AddScratchBlock(ScratchBlock, sizeof(ScratchBlock));

	FUAFStackFrame Frame = Allocator.PushFrame();

	uint8* Ptr = Allocator.Allocate(64, 16);
	REQUIRE(Ptr != nullptr);

	// The allocation should live inside our scratch block
	CHECK(Ptr >= ScratchBlock);
	CHECK(Ptr + 64 <= ScratchBlock + sizeof(ScratchBlock));

	Allocator.PopFrame(Frame);
}

TEST_CASE("FUAFStackAllocator.OverflowsScratchBlockToHeapBlock", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	// Small scratch block so we can easily overflow it
	uint8 ScratchBlock[256];

	FUAFStackAllocator Allocator;
	Allocator.AddScratchBlock(ScratchBlock, sizeof(ScratchBlock));

	FUAFStackFrame Frame = Allocator.PushFrame();

	// First allocation fits in the scratch block
	uint8* ScratchPtr = Allocator.Allocate(64, 16);
	REQUIRE(ScratchPtr != nullptr);
	CHECK(ScratchPtr >= ScratchBlock);
	CHECK(ScratchPtr < ScratchBlock + sizeof(ScratchBlock));

	// Second allocation is larger than the remaining scratch space and must come from a fresh block
	uint8* HeapPtr = Allocator.Allocate(1024, 16);
	REQUIRE(HeapPtr != nullptr);
	const bool bIsOutsideScratch = (HeapPtr + 1024 <= ScratchBlock) || (HeapPtr >= ScratchBlock + sizeof(ScratchBlock));
	CHECK(bIsOutsideScratch);

	Allocator.PopFrame(Frame);
}

TEST_CASE("FUAFStackAllocator.LargeAllocationSpansMultipleBlocks", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	FUAFStackAllocator Allocator;
	FUAFStackFrame Frame = Allocator.PushFrame();

	// An allocation larger than the default block size must still succeed
	constexpr size_t LargeSize = 128 * 1024;
	uint8* Ptr = Allocator.Allocate(LargeSize, 16);
	REQUIRE(Ptr != nullptr);

	// Touch the first and last byte to confirm the full region is valid
	Ptr[0] = 0xAB;
	Ptr[LargeSize - 1] = 0xCD;
	CHECK_EQUAL(Ptr[0], static_cast<uint8>(0xAB));
	CHECK_EQUAL(Ptr[LargeSize - 1], static_cast<uint8>(0xCD));

	Allocator.PopFrame(Frame);
}

// ---------------------------------------------------------------------------
// FUAFStackAllocator -- Pop across blocks
// ---------------------------------------------------------------------------

TEST_CASE("FUAFStackAllocator.PopAcrossBlocks", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	// Tiny scratch block ensures the inner frame's allocation forces a new block
	alignas(16) uint8 ScratchBlock[256];

	FUAFStackAllocator Allocator;
	Allocator.AddScratchBlock(ScratchBlock, sizeof(ScratchBlock));

	FUAFStackFrame Outer = Allocator.PushFrame();
	uint8* OuterPtr = Allocator.Allocate(64, 16);
	REQUIRE(OuterPtr != nullptr);

	{
		FUAFStackFrame Inner = Allocator.PushFrame();
		// Force a block transition
		uint8* InnerPtr = Allocator.Allocate(1024, 16);
		REQUIRE(InnerPtr != nullptr);
		Allocator.PopFrame(Inner);
	}

	// After popping the inner frame, the outer frame should still be usable and its
	// next allocation should land contiguously after the original outer allocation
	uint8* OuterPtr2 = Allocator.Allocate(32, 1);
	REQUIRE(OuterPtr2 != nullptr);
	CHECK(OuterPtr2 >= OuterPtr + 64);

	Allocator.PopFrame(Outer);
}

// Repeated push/pop cycles should not leak or corrupt the allocator state.
TEST_CASE("FUAFStackAllocator.RepeatedCyclesAreStable", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	FUAFStackAllocator Allocator;

	uint8* FirstPtr = nullptr;
	for (int32 Iteration = 0; Iteration < 64; ++Iteration)
	{
		FUAFStackFrame Frame = Allocator.PushFrame();
		uint8* Ptr = Allocator.Allocate(256, 16);
		REQUIRE(Ptr != nullptr);

		if (Iteration == 0)
		{
			FirstPtr = Ptr;
		}
		else
		{
			// Each cycle should reuse the same base address since the previous frame was fully popped
			CHECK_EQUAL(Ptr, FirstPtr);
		}

		Allocator.PopFrame(Frame);
	}
}

// ---------------------------------------------------------------------------
// FUAFStackAllocator -- Exact block boundary
// ---------------------------------------------------------------------------

// Push and pop a frame whose StackBase lands exactly on StackBlockEnd, with
// no intervening block transition. Exercises the inclusive upper-bound check
// in the PopFrame fast path: a regression from <= to < would route through
// PopBlocks unnecessarily (or fail to find the frame at all).
TEST_CASE("FUAFStackAllocator.PushPopFrameAtBlockEnd", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	alignas(16) uint8 ScratchBlock[256];

	FUAFStackAllocator Allocator;
	Allocator.AddScratchBlock(ScratchBlock, sizeof(ScratchBlock));

	FUAFStackFrame Outer = Allocator.PushFrame();

	// Anchor one byte inside the scratch block, then fill the rest exactly so
	// the next PushFrame captures a StackBase equal to StackBlockEnd.
	uint8* Anchor = Allocator.Allocate(1, 1);
	REQUIRE(Anchor != nullptr);
	const ptrdiff_t Remaining = (ScratchBlock + sizeof(ScratchBlock)) - (Anchor + 1);
	REQUIRE(Remaining > 0);
	uint8* Filler = Allocator.Allocate(static_cast<size_t>(Remaining), 1);
	REQUIRE(Filler != nullptr);
	REQUIRE(Filler + Remaining == ScratchBlock + sizeof(ScratchBlock));

	FUAFStackFrame Boundary = Allocator.PushFrame();
	Allocator.PopFrame(Boundary);

	Allocator.PopFrame(Outer);
}

// After an allocation lands StackPosition exactly on StackBlockEnd, the next
// allocation must succeed and come from a different block.
TEST_CASE("FUAFStackAllocator.AllocateAfterExactFillTriggersNewBlock", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	alignas(16) uint8 ScratchBlock[256];

	FUAFStackAllocator Allocator;
	Allocator.AddScratchBlock(ScratchBlock, sizeof(ScratchBlock));

	FUAFStackFrame Frame = Allocator.PushFrame();

	uint8* Anchor = Allocator.Allocate(1, 1);
	REQUIRE(Anchor != nullptr);
	const ptrdiff_t Remaining = (ScratchBlock + sizeof(ScratchBlock)) - (Anchor + 1);
	REQUIRE(Remaining > 0);
	REQUIRE(Allocator.Allocate(static_cast<size_t>(Remaining), 1) != nullptr);

	// Scratch block is exactly full; the next allocation must come from a
	// freshly acquired block.
	uint8* Overflow = Allocator.Allocate(32, 1);
	REQUIRE(Overflow != nullptr);
	const bool bIsOutsideScratch = (Overflow + 32 <= ScratchBlock) || (Overflow >= ScratchBlock + sizeof(ScratchBlock));
	CHECK(bIsOutsideScratch);

	Allocator.PopFrame(Frame);
}

// Push a frame whose StackBase is exactly StackBlockEnd, allocate enough to
// force a new block, then pop the boundary frame. PopBlocks must walk back
// and match Frame.StackBase against the previous block's BlockEnd via the
// inclusive <= check.
TEST_CASE("FUAFStackAllocator.PopFrameAtBlockEndAcrossBlocks", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	alignas(16) uint8 ScratchBlock[256];

	FUAFStackAllocator Allocator;
	Allocator.AddScratchBlock(ScratchBlock, sizeof(ScratchBlock));

	FUAFStackFrame Outer = Allocator.PushFrame();
	uint8* OuterAnchor = Allocator.Allocate(1, 1);
	REQUIRE(OuterAnchor != nullptr);
	const ptrdiff_t Remaining = (ScratchBlock + sizeof(ScratchBlock)) - (OuterAnchor + 1);
	REQUIRE(Remaining > 0);
	REQUIRE(Allocator.Allocate(static_cast<size_t>(Remaining), 1) != nullptr);

	// StackPosition is now exactly at StackBlockEnd
	FUAFStackFrame Boundary = Allocator.PushFrame();
	{
		// Forces a fresh block to be acquired
		uint8* InNewBlock = Allocator.Allocate(64, 16);
		REQUIRE(InNewBlock != nullptr);
		const bool bIsOutsideScratch = (InNewBlock + 64 <= ScratchBlock) || (InNewBlock >= ScratchBlock + sizeof(ScratchBlock));
		CHECK(bIsOutsideScratch);
	}
	Allocator.PopFrame(Boundary);

	// The outer frame is still live. The scratch block is full, so the next
	// outer allocation must itself come from another block.
	uint8* PostBoundary = Allocator.Allocate(32, 1);
	REQUIRE(PostBoundary != nullptr);
	const bool bIsOutsideScratch = (PostBoundary + 32 <= ScratchBlock) || (PostBoundary >= ScratchBlock + sizeof(ScratchBlock));
	CHECK(bIsOutsideScratch);

	Allocator.PopFrame(Outer);
}

// ---------------------------------------------------------------------------
// FUAFStackAllocator -- Additional scratch block scenarios
// ---------------------------------------------------------------------------

// A second AddScratchBlock call lands on the free list. When the current
// block runs out of space, AllocateWithNextBlock must consume that scratch
// block from the free list before falling back to a heap allocation.
TEST_CASE("FUAFStackAllocator.SecondScratchBlockConsumedFromFreeList", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	alignas(16) uint8 ScratchBlockA[256];
	alignas(16) uint8 ScratchBlockB[1024];

	FUAFStackAllocator Allocator;
	Allocator.AddScratchBlock(ScratchBlockA, sizeof(ScratchBlockA));
	Allocator.AddScratchBlock(ScratchBlockB, sizeof(ScratchBlockB));

	FUAFStackFrame Frame = Allocator.PushFrame();

	// First allocation should fit in ScratchBlockA
	uint8* PtrA = Allocator.Allocate(64, 16);
	REQUIRE(PtrA != nullptr);
	CHECK(PtrA >= ScratchBlockA);
	CHECK(PtrA < ScratchBlockA + sizeof(ScratchBlockA));

	// Second allocation overflows A; it must be served from the free list,
	// i.e. from ScratchBlockB, not from a heap-allocated block.
	uint8* PtrB = Allocator.Allocate(512, 16);
	REQUIRE(PtrB != nullptr);
	CHECK(PtrB >= ScratchBlockB);
	CHECK(PtrB + 512 <= ScratchBlockB + sizeof(ScratchBlockB));

	Allocator.PopFrame(Frame);
}

// AddScratchBlock must tolerate a base pointer that is not aligned to
// alignof(FBlockHeader): the header is internally re-aligned and allocations
// must still land inside the provided buffer.
TEST_CASE("FUAFStackAllocator.ScratchBlockToleratesMisalignedBase", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	// Over-size the backing buffer so we can offset the base and still leave
	// enough room after the internal alignment fixup. Only a small allocation
	// is requested to stay well clear of the buffer end.
	alignas(16) uint8 Backing[512];
	uint8* MisalignedBase = Backing + 1;
	const size_t MisalignedSize = sizeof(Backing) - 1;

	FUAFStackAllocator Allocator;
	Allocator.AddScratchBlock(MisalignedBase, MisalignedSize);

	FUAFStackFrame Frame = Allocator.PushFrame();

	uint8* Ptr = Allocator.Allocate(64, 16);
	REQUIRE(Ptr != nullptr);
	CHECK(IsAligned(Ptr, 16));
	CHECK(Ptr >= Backing);
	CHECK(Ptr + 64 <= Backing + sizeof(Backing));

	Allocator.PopFrame(Frame);
}

// When AddScratchBlock receives a misaligned base, the allocator must not
// hand out memory past the end of the caller-supplied buffer. The current
// implementation realigns BlockBase up to alignof(FBlockHeader) but stores
// the original BlockSize, so StackBlockEnd lands up to alignof(FBlockHeader)-1
// bytes past the reported buffer end. This test exhausts the scratch block
// one byte at a time and verifies the last in-buffer allocation lies within
// the reported range.
TEST_CASE("FUAFStackAllocator.MisalignedScratchBlockDoesNotOvershoot", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	// Backing buffer is much larger than what we report, so any overshoot
	// writes still land inside Backing (no real UB) but past ReportedEnd.
	alignas(16) uint8 Backing[2048];
	uint8* MisalignedBase = Backing + 1;
	constexpr size_t ReportedSize = 256;
	uint8* const ReportedEnd = MisalignedBase + ReportedSize;

	FUAFStackAllocator Allocator;
	Allocator.AddScratchBlock(MisalignedBase, ReportedSize);

	FUAFStackFrame Frame = Allocator.PushFrame();

	// Allocate one byte at a time until the allocator transitions to a new
	// block (its base will be far away from Backing). Track the last pointer
	// that came from the scratch buffer.
	uint8* LastInScratch = nullptr;
	for (int32 Iteration = 0; Iteration < 4096; ++Iteration)
	{
		uint8* Ptr = Allocator.Allocate(1, 1);
		REQUIRE(Ptr != nullptr);

		const bool bIsInBacking = (Ptr >= Backing) && (Ptr < Backing + sizeof(Backing));
		if (bIsInBacking)
		{
			LastInScratch = Ptr;
		}
		else
		{
			// Allocator has moved on to a freshly acquired block
			break;
		}
	}

	REQUIRE(LastInScratch != nullptr);
	// The final byte handed out from the scratch block must lie strictly
	// inside the reported range [MisalignedBase, ReportedEnd).
	CHECK(LastInScratch < ReportedEnd);

	Allocator.PopFrame(Frame);
}

// ---------------------------------------------------------------------------
// FUAFStackAllocator -- Frame pushed before any block exists
// ---------------------------------------------------------------------------

// A frame can be pushed when StackPosition is still null (no scratch block,
// no prior allocations). Subsequent allocations acquire a block; popping
// back through that null-base frame exercises the terminal "frame predates
// all blocks" path in PopBlocks.
TEST_CASE("FUAFStackAllocator.PopFramePushedBeforeAnyBlock", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;

	FUAFStackAllocator Allocator;

	FUAFStackFrame Frame = Allocator.PushFrame();

	// Force a heap block to be acquired underneath the null-base frame
	uint8* Ptr = Allocator.Allocate(64, 16);
	REQUIRE(Ptr != nullptr);

	// Popping must walk past the acquired block and reset the allocator to
	// its initial empty state.
	Allocator.PopFrame(Frame);

	// A fresh cycle should still succeed and reuse the now-free block.
	FUAFStackFrame Frame2 = Allocator.PushFrame();
	uint8* Ptr2 = Allocator.Allocate(64, 16);
	REQUIRE(Ptr2 != nullptr);
	Allocator.PopFrame(Frame2);
}

// ---------------------------------------------------------------------------
// FUAFStackAllocator -- Placement new
// ---------------------------------------------------------------------------

namespace UE::UAF::Tests
{
	// A small POD type used to validate single-object placement new
	struct FPlacementNewPOD
	{
		int32 IntValue;
		float FloatValue;
	};

	// A type with a non-trivial constructor to verify the constructor actually ran
	struct FPlacementNewWithCtor
	{
		FPlacementNewWithCtor()
			: Sentinel(0xCAFEBABE)
			, Counter(7)
		{
		}

		FPlacementNewWithCtor(int32 InCounter)
			: Sentinel(0xCAFEBABE)
			, Counter(InCounter)
		{
		}

		uint32 Sentinel;
		int32 Counter;
	};

	// An over-aligned type used to test the aligned placement new overloads
	struct alignas(64) FPlacementNewAligned64
	{
		uint8 Bytes[128];
	};
}

TEST_CASE("FUAFStackAllocator.PlacementNewSingleObject", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::Tests;

	FUAFStackAllocator Allocator;
	FUAFStackFrame Frame = Allocator.PushFrame();

	FPlacementNewPOD* Object = new (Allocator) FPlacementNewPOD{ 42, 3.5f };
	REQUIRE(Object != nullptr);
	CHECK(IsAligned(Object, alignof(FPlacementNewPOD)));
	CHECK_EQUAL(Object->IntValue, 42);
	CHECK_EQUAL(Object->FloatValue, 3.5f);

	Allocator.PopFrame(Frame);
}

TEST_CASE("FUAFStackAllocator.PlacementNewRunsConstructor", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::Tests;

	FUAFStackAllocator Allocator;
	FUAFStackFrame Frame = Allocator.PushFrame();

	FPlacementNewWithCtor* DefaultCtor = new (Allocator) FPlacementNewWithCtor();
	REQUIRE(DefaultCtor != nullptr);
	CHECK_EQUAL(DefaultCtor->Sentinel, static_cast<uint32>(0xCAFEBABE));
	CHECK_EQUAL(DefaultCtor->Counter, 7);

	FPlacementNewWithCtor* CustomCtor = new (Allocator) FPlacementNewWithCtor(123);
	REQUIRE(CustomCtor != nullptr);
	CHECK_EQUAL(CustomCtor->Sentinel, static_cast<uint32>(0xCAFEBABE));
	CHECK_EQUAL(CustomCtor->Counter, 123);

	// Each placement new must return a distinct address
	CHECK(static_cast<void*>(DefaultCtor) != static_cast<void*>(CustomCtor));

	Allocator.PopFrame(Frame);
}

TEST_CASE("FUAFStackAllocator.PlacementNewAlignedSingleObject", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::Tests;

	FUAFStackAllocator Allocator;
	FUAFStackFrame Frame = Allocator.PushFrame();

	// Burn a byte first so the next allocation has to honor the alignment explicitly
	(void)Allocator.Allocate(1, 1);

	FPlacementNewAligned64* Object = new (Allocator) FPlacementNewAligned64();
	REQUIRE(Object != nullptr);
	CHECK(IsAligned(Object, alignof(FPlacementNewAligned64)));

	Allocator.PopFrame(Frame);
}

TEST_CASE("FUAFStackAllocator.PlacementNewArray", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::Tests;

	FUAFStackAllocator Allocator;
	FUAFStackFrame Frame = Allocator.PushFrame();

	constexpr int32 NumElements = 8;
	FPlacementNewPOD* Array = new (Allocator) FPlacementNewPOD[NumElements];
	REQUIRE(Array != nullptr);
	CHECK(IsAligned(Array, alignof(FPlacementNewPOD)));

	// All elements must be writeable and distinct
	for (int32 Index = 0; Index < NumElements; ++Index)
	{
		Array[Index].IntValue = Index;
		Array[Index].FloatValue = static_cast<float>(Index) * 0.5f;
	}
	for (int32 Index = 0; Index < NumElements; ++Index)
	{
		CHECK_EQUAL(Array[Index].IntValue, Index);
		CHECK_EQUAL(Array[Index].FloatValue, static_cast<float>(Index) * 0.5f);
	}

	Allocator.PopFrame(Frame);
}

TEST_CASE("FUAFStackAllocator.PlacementNewArrayRunsConstructors", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::Tests;

	FUAFStackAllocator Allocator;
	FUAFStackFrame Frame = Allocator.PushFrame();

	constexpr int32 NumElements = 4;
	FPlacementNewWithCtor* Array = new (Allocator) FPlacementNewWithCtor[NumElements];
	REQUIRE(Array != nullptr);

	// Default constructor must have been invoked on every element
	for (int32 Index = 0; Index < NumElements; ++Index)
	{
		CHECK_EQUAL(Array[Index].Sentinel, static_cast<uint32>(0xCAFEBABE));
		CHECK_EQUAL(Array[Index].Counter, 7);
	}

	Allocator.PopFrame(Frame);
}

TEST_CASE("FUAFStackAllocator.PlacementNewAlignedArray", "[UAF][UAFAnimNode][unit][MustPass]")
{
	using namespace UE::UAF;
	using namespace UE::UAF::Tests;

	FUAFStackAllocator Allocator;
	FUAFStackFrame Frame = Allocator.PushFrame();

	// Burn a byte first so the next allocation has to honor the alignment explicitly
	(void)Allocator.Allocate(1, 1);

	constexpr int32 NumElements = 3;
	FPlacementNewAligned64* Array = new (Allocator) FPlacementNewAligned64[NumElements];
	REQUIRE(Array != nullptr);
	CHECK(IsAligned(Array, alignof(FPlacementNewAligned64)));

	Allocator.PopFrame(Frame);
}
