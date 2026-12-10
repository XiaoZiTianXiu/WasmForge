// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UObject/RemoteHeap.h"
#include "Templates/UnrealTemplate.h"
#include "AutoRTFM.h"

DECLARE_LOG_CATEGORY_EXTERN(LogRemoteHeap, Display, All);
DECLARE_LOG_CATEGORY_EXTERN(LogRemoteHeapDetail, Display, All);

DEFINE_LOG_CATEGORY(LogRemoteHeap);
DEFINE_LOG_CATEGORY(LogRemoteHeapDetail);

// reinterpreted as signed, the base address must be negative as 
// the compiler instrumentation branches on the comparison
const uint64 RemoteHeapBaseAddress   = 0xAA00000000000000ull;

const uint64 RemoteHeapReservedBitCount = 8;
const uint64 RemoteHeapServerIdBitCount = (REMOTE_OBJECT_SERVER_ID_BIT_SIZE + 3ull) & ~3ull;
const uint64 RemoteHeapServerIdMask = (1ull << RemoteHeapServerIdBitCount) - 1ull;

const uint64 RemoteHeapLineMask = ~(UE::RemoteHeapLineSize-1ull);

// Prevent us from having to match this definition to the declaration in the header just to initialize the delegate
#define DEFINE_REMOTE_HEAP_DELEGATE(x) decltype(x) x
	DEFINE_REMOTE_HEAP_DELEGATE(UE::RemoteHeapRequestLineDelegate);
	DEFINE_REMOTE_HEAP_DELEGATE(UE::RemoteHeapEvictLineDelegate);
	DEFINE_REMOTE_HEAP_DELEGATE(UE::RemoteHeapEvictAckSharedDelegate);
	DEFINE_REMOTE_HEAP_DELEGATE(UE::RemoteHeapEvictAckExclusiveDelegate);
	DEFINE_REMOTE_HEAP_DELEGATE(UE::RemoteHeapEvictAckDeallocatedDelegate);
	DEFINE_REMOTE_HEAP_DELEGATE(UE::RemoteHeapGrantLineDelegate);
	DEFINE_REMOTE_HEAP_DELEGATE(UE::RemoteHeapDeallocateDelegate);
	DEFINE_REMOTE_HEAP_DELEGATE(UE::RemoteHeapNotifyLineDeallocatedDelegate);
#undef DEFINE_REMOTE_HEAP_DELEGATE

#if WITH_DEV_AUTOMATION_TESTS

static uint64 GRemoteHeapCoverage = 0;

namespace UE
{
void FRemoteHeapCoverage::Reset()
{
	GRemoteHeapCoverage = 0;
}

void FRemoteHeapCoverage::RecordFlow(ERemoteHeapCoverageFlow Flow)
{
	GRemoteHeapCoverage |= 1ull << (uint32)Flow;
}

uint64 FRemoteHeapCoverage::GetCoveredFlows()
{
	return GRemoteHeapCoverage;
}

bool FRemoteHeapCoverage::IsFlowCovered(ERemoteHeapCoverageFlow Flow)
{
	return (GRemoteHeapCoverage & (1ull << (uint32)Flow)) != 0;
}

uint64 FRemoteHeapCoverage::GetFullCoverageMask()
{
	static_assert((uint32)ERemoteHeapCoverageFlow::Count <= 64,
		"ERemoteHeapCoverageFlow has more than 64 entries; switch to a wider type");
	return (1ull << (uint32)ERemoteHeapCoverageFlow::Count) - 1ull;
}
} // namespace UE

#endif // WITH_DEV_AUTOMATION_TESTS

static FRemoteServerId RemoteHeapGetOwnerServerId(uint64 Address)
{
	uint32 ServerIdNum = (uint32)((Address >> (64 - RemoteHeapReservedBitCount - RemoteHeapServerIdBitCount)) & RemoteHeapServerIdMask);
	return FRemoteServerId::FromIdNumber(ServerIdNum);
}

namespace UE
{

void FRemoteHeapSpeculativeLine::MarkBytesWritten(uint64 Offset, uint64 Count)
{
	// Exclusive end of the byte range (one past the last byte written).
	const uint64 End = Offset + Count;
	// Index into WrittenMask containing the first bit of the range.
	const uint64 FirstWord = Offset / 64;
	// Index into WrittenMask containing the last bit of the range (inclusive).
	const uint64 LastWord = (End - 1) / 64;
	// Bit position within FirstWord where the range starts.
	const uint64 FirstShift = Offset % 64;

	if (FirstWord == LastWord)
	{
		// Range fits entirely inside one mask word: build a contiguous bit-run of length Count
		// shifted up to FirstShift. The Count==64 branch avoids UB from (1ull << 64).
		const uint64 RangeMask = (Count == 64) ? ~0ull : (((1ull << Count) - 1) << FirstShift);
		WrittenMask[FirstWord] |= RangeMask;
	}
	else
	{
		// Range straddles word boundaries. Set the high bits of FirstWord, all bits of any
		// fully-covered middle words, then the low bits of LastWord.
		WrittenMask[FirstWord] |= (~0ull) << FirstShift;
		for (uint64 W = FirstWord + 1; W < LastWord; W++)
		{
			WrittenMask[W] = ~0ull;
		}
		// Number of bits to set in LastWord, counting from bit 0.
		const uint64 LastBits = ((End - 1) % 64) + 1;
		const uint64 LastMask = (LastBits == 64) ? ~0ull : ((1ull << LastBits) - 1);
		WrittenMask[LastWord] |= LastMask;
	}
}

bool FRemoteHeapSpeculativeLine::TestAllBytesWritten(uint64 Offset, uint64 Count) const
{
	// Exclusive end of the byte range to test.
	const uint64 End = Offset + Count;
	// Index into WrittenMask containing the first bit of the range.
	const uint64 FirstWord = Offset / 64;
	// Index into WrittenMask containing the last bit of the range (inclusive).
	const uint64 LastWord = (End - 1) / 64;
	// Bit position within FirstWord where the range starts.
	const uint64 FirstShift = Offset % 64;

	if (FirstWord == LastWord)
	{
		// Range fits in one word — the mask must equal the AND'd region.
		const uint64 RangeMask = (Count == 64) ? ~0ull : (((1ull << Count) - 1) << FirstShift);
		return (WrittenMask[FirstWord] & RangeMask) == RangeMask;
	}

	// Range straddles words: check the high bits of FirstWord, all bits of any middle
	// words, then the low bits of LastWord.
	const uint64 FirstMask = (~0ull) << FirstShift;
	if ((WrittenMask[FirstWord] & FirstMask) != FirstMask)
	{
		return false;
	}
	for (uint64 W = FirstWord + 1; W < LastWord; W++)
	{
		if (WrittenMask[W] != ~0ull)
		{
			return false;
		}
	}
	// Number of bits in LastWord that fall inside the range, counting from bit 0.
	const uint64 LastBits = ((End - 1) % 64) + 1;
	const uint64 LastMask = (LastBits == 64) ? ~0ull : ((1ull << LastBits) - 1);
	return (WrittenMask[LastWord] & LastMask) == LastMask;
}

uint64 FRemoteHeap::GetRemoteHeapBaseAddressForServerId(FRemoteServerId ServerId)
{
	uint64 ServerIdNum = ServerId.GetIdNumber();

	uint64 BaseAddress = RemoteHeapBaseAddress;
	BaseAddress |= (ServerIdNum << (64 - RemoteHeapReservedBitCount - RemoteHeapServerIdBitCount));

	return BaseAddress;
}

void FRemoteHeapBuddyAllocator::FOrderBitmap::Init(int32 BlockCount)
{
	check(BlockCount > 0);

	int32 WordCount = (BlockCount + 63) / 64;
	FreeBitmap.SetNumZeroed(WordCount);
	int32 SummaryWordCount = (WordCount + 63) / 64;
	Summary.SetNumZeroed(SummaryWordCount);
}

int32 FRemoteHeapBuddyAllocator::FOrderBitmap::FindFirstSet() const
{
	for (int32 SummaryIndex = 0; SummaryIndex < Summary.Num(); ++SummaryIndex)
	{
		uint64 SummaryWord = Summary[SummaryIndex];
		if (SummaryWord != 0)
		{
			int32 SummaryBit = (int32)FMath::CountTrailingZeros64(SummaryWord);
			int32 WordIndex = SummaryIndex * 64 + SummaryBit;
			uint64 Word = FreeBitmap[WordIndex];
			int32 BitIndex = (int32)FMath::CountTrailingZeros64(Word);
			return WordIndex * 64 + BitIndex;
		}
	}
	return -1;
}

bool FRemoteHeapBuddyAllocator::FOrderBitmap::TestBit(int32 BitIndex) const
{
	return (FreeBitmap[BitIndex / 64] & (1ull << (BitIndex % 64))) != 0;
}

void FRemoteHeapBuddyAllocator::FOrderBitmap::SetBit(int32 BitIndex)
{
	int32 WordIndex = BitIndex / 64;
	int32 BitInWord = BitIndex % 64;
	uint64& Word = FreeBitmap[WordIndex];
	bool bWasZero = (Word == 0);
	Word |= (1ull << BitInWord);
	if (bWasZero)
	{
		Summary[WordIndex / 64] |= (1ull << (WordIndex % 64));
	}
}

void FRemoteHeapBuddyAllocator::FOrderBitmap::ClearBit(int32 BitIndex)
{
	int32 WordIndex = BitIndex / 64;
	int32 BitInWord = BitIndex % 64;
	uint64& Word = FreeBitmap[WordIndex];
	Word &= ~(1ull << BitInWord);
	if (Word == 0)
	{
		Summary[WordIndex / 64] &= ~(1ull << (WordIndex % 64));
	}
}

void FRemoteHeapBuddyAllocator::SetBase(uint64 InBase)
{
	check(OrderCount > 0);

	Base = InBase;
	for (int32 Order = 0; Order < OrderCount; ++Order)
	{
		int32 BlockCount = (int32)(1ull << (OrderCount - 1 - Order));
		OrderBitmaps[Order].Init(BlockCount);
	}
	// Mark the single top-level block as free
	OrderBitmaps[OrderCount - 1].SetBit(0);
}

uint64 FRemoteHeapBuddyAllocator::Allocate(uint64 Size)
{
	// Round up to next power of two, minimum MinBlockSize
	if (Size <= (1ull << MinBlockSizeLog2))
	{
		Size = 1ull << MinBlockSizeLog2;
	}
	else
	{
		Size = FMath::RoundUpToPowerOfTwo64(Size);
	}

	int32 TargetOrder = (int32)FMath::FloorLog2_64(Size) - MinBlockSizeLog2;

	// Search for a free block starting at target order
	for (int32 Order = TargetOrder; Order < OrderCount; ++Order)
	{
		int32 BlockIndex = OrderBitmaps[Order].FindFirstSet();
		if (BlockIndex < 0)
		{
			continue;
		}

		OrderBitmaps[Order].ClearBit(BlockIndex);

		// Split down to target order
		int32 CurrentBlockIndex = BlockIndex;
		for (int32 SplitOrder = Order - 1; SplitOrder >= TargetOrder; --SplitOrder)
		{
			int32 LeftChild = CurrentBlockIndex * 2;
			int32 RightChild = LeftChild + 1;

			// Mark the right child (buddy) as free
			OrderBitmaps[SplitOrder].SetBit(RightChild);

			// Continue splitting the left child
			CurrentBlockIndex = LeftChild;
		}

		AllocatedBytes += Size;
		return Base + ((uint64)CurrentBlockIndex << (TargetOrder + MinBlockSizeLog2));
	}

	return 0; // allocation failed
}

void FRemoteHeapBuddyAllocator::Free(uint64 Address, uint64 Size)
{
	// Round up to next power of two, minimum MinBlockSize
	if (Size <= (1ull << MinBlockSizeLog2))
	{
		Size = 1ull << MinBlockSizeLog2;
	}
	else
	{
		Size = FMath::RoundUpToPowerOfTwo64(Size);
	}

	int32 Order = (int32)FMath::FloorLog2_64(Size) - MinBlockSizeLog2;
	int32 BlockIndex = (int32)((Address - Base) >> (Order + MinBlockSizeLog2));

	check(AllocatedBytes >= Size);
	AllocatedBytes -= Size;

	// Try to coalesce with buddy
	while (Order < OrderCount - 1)
	{
		int32 BuddyIndex = BlockIndex ^ 1;
		if (OrderBitmaps[Order].TestBit(BuddyIndex))
		{
			// Buddy is free - clear buddy's bit and merge up
			OrderBitmaps[Order].ClearBit(BuddyIndex);
			BlockIndex >>= 1;
			Order++;
		}
		else
		{
			break;
		}
	}

	// Mark our block as free
	OrderBitmaps[Order].SetBit(BlockIndex);
}

void RemoteHeapRedirectedLoad(void* DestPointer, uint64_t Size, uint64_t SourceAddress, bool bWillWriteHint)
{
	switch(Size)
	{
	case 8: *(uint64*)DestPointer = FRemoteHeap::Instance->RemoteHeapRead8(SourceAddress, bWillWriteHint); break;
	case 4: *(uint32*)DestPointer = FRemoteHeap::Instance->RemoteHeapRead4(SourceAddress, bWillWriteHint); break;
	case 2: *(uint16*)DestPointer = FRemoteHeap::Instance->RemoteHeapRead2(SourceAddress, bWillWriteHint); break;
	case 1: *(uint8*)DestPointer = FRemoteHeap::Instance->RemoteHeapRead1(SourceAddress, bWillWriteHint); break;
	default: FRemoteHeap::Instance->RemoteHeapRead(DestPointer, Size, SourceAddress, bWillWriteHint); break;
	}
}

void RemoteHeapRedirectedLoad8(void* DestPointer, uint64_t SourceAddress, bool bWillWriteHint)
{
	*(uint64*)DestPointer = FRemoteHeap::Instance->RemoteHeapRead8(SourceAddress, bWillWriteHint);
}

void RemoteHeapRedirectedLoad4(void* DestPointer, uint64_t SourceAddress, bool bWillWriteHint)
{
	*(uint32*)DestPointer = FRemoteHeap::Instance->RemoteHeapRead4(SourceAddress, bWillWriteHint);
}

void RemoteHeapRedirectedLoad2(void* DestPointer, uint64_t SourceAddress, bool bWillWriteHint)
{
	*(uint16*)DestPointer = FRemoteHeap::Instance->RemoteHeapRead2(SourceAddress, bWillWriteHint);
}

void RemoteHeapRedirectedLoad1(void* DestPointer, uint64_t SourceAddress, bool bWillWriteHint)
{
	*(uint8*)DestPointer = FRemoteHeap::Instance->RemoteHeapRead1(SourceAddress, bWillWriteHint);
}

void RemoteHeapRedirectedStore(uint64_t DestAddress, uint64_t Size, const void* SourcePointer)
{
	switch(Size)
	{
	case 8: FRemoteHeap::Instance->RemoteHeapWrite8(DestAddress, *(uint64*)SourcePointer); break;
	case 4: FRemoteHeap::Instance->RemoteHeapWrite4(DestAddress, *(uint32*)SourcePointer); break;
	case 2: FRemoteHeap::Instance->RemoteHeapWrite2(DestAddress, *(uint16*)SourcePointer); break;
	case 1: FRemoteHeap::Instance->RemoteHeapWrite1(DestAddress, *(uint8*)SourcePointer); break;
	default: FRemoteHeap::Instance->RemoteHeapWrite(DestAddress, Size, SourcePointer); break;
	}
}

void RemoteHeapRedirectedStore8(uint64_t DestAddress, const void* SourcePointer)
{
	FRemoteHeap::Instance->RemoteHeapWrite8(DestAddress, *(uint64*)SourcePointer);
}

void RemoteHeapRedirectedStore4(uint64_t DestAddress, const void* SourcePointer)
{
	FRemoteHeap::Instance->RemoteHeapWrite4(DestAddress, *(uint32*)SourcePointer);
}

void RemoteHeapRedirectedStore2(uint64_t DestAddress, const void* SourcePointer)
{
	FRemoteHeap::Instance->RemoteHeapWrite2(DestAddress, *(uint16*)SourcePointer);
}

void RemoteHeapRedirectedStore1(uint64_t DestAddress, const void* SourcePointer)
{
	FRemoteHeap::Instance->RemoteHeapWrite1(DestAddress, *(uint8*)SourcePointer);
}

void FRemoteHeap::CreateInstance(FRemoteExecutor* Executor, FRemoteServerId LocalServerId)
{
	FRemoteHeap* Heap = new FRemoteHeap(LocalServerId);
	Instance = Heap;

#if UE_WITH_REMOTE_OBJECT_HANDLE && UE_AUTORTFM
	RemoteExecutor::RegisterRemoteSubsystem(Executor, Heap);

	uint64 LocalServerHeapBaseAddress = GetRemoteHeapBaseAddressForServerId(LocalServerId);

	Heap->BuddyAllocator.SetBase(LocalServerHeapBaseAddress);

	// Register the heap redirect callbacks once (they route through FRemoteHeap::Instance)
	static bool bCallbacksRegistered = false;
	if (!bCallbacksRegistered)
	{
		AutoRTFM::FHeapRedirectCallbacks Callbacks;
		// the address space is encoded as the bottom nibble of the top byte
		Callbacks.AddressSpace = (RemoteHeapBaseAddress >> 56) & 0x0F;
		Callbacks.RedirectedLoad = &RemoteHeapRedirectedLoad;
		Callbacks.RedirectedLoad8 = &RemoteHeapRedirectedLoad8;
		Callbacks.RedirectedLoad4 = &RemoteHeapRedirectedLoad4;
		Callbacks.RedirectedLoad2 = &RemoteHeapRedirectedLoad2;
		Callbacks.RedirectedLoad1 = &RemoteHeapRedirectedLoad1;
		Callbacks.RedirectedStore = &RemoteHeapRedirectedStore;
		Callbacks.RedirectedStore8 = &RemoteHeapRedirectedStore8;
		Callbacks.RedirectedStore4 = &RemoteHeapRedirectedStore4;
		Callbacks.RedirectedStore2 = &RemoteHeapRedirectedStore2;
		Callbacks.RedirectedStore1 = &RemoteHeapRedirectedStore1;
		AutoRTFM::RegisterHeapRedirectCallbacks(Callbacks);
		bCallbacksRegistered = true;
	}

	UE_LOGF(LogRemoteHeap, Display, "FRemoteHeap Initialized: BaseAddress %llx", LocalServerHeapBaseAddress);
#endif
}

void FRemoteHeap::BeginRequest()
{
}

SRemoteHeapLineEntry* FRemoteHeap::FindHeapLine(uint64 Address)
{
	return HeapLines.Find(Address);
}

const SRemoteHeapLineEntry* FRemoteHeap::FindHeapLine(uint64 Address) const
{
	return HeapLines.Find(Address);
}

SRemoteHeapLineEntry* FRemoteHeap::AddHeapLine(uint64 Address)
{
	SRemoteHeapLineEntry& Entry = HeapLines.Add(Address);

	if (ActiveRequest)
	{
		ActiveRequest->InvalidateLineLookupCache();
	}

	return &Entry;
}

void FRemoteHeap::RemoveHeapLine(uint64 Address)
{
	HeapLines.Remove(Address);

	if (ActiveRequest)
	{
		ActiveRequest->InvalidateLineLookupCache();
	}
}

void FRemoteHeap::LookupLineWithCache(uint64 LineAddress)
{
	if (ActiveRequest->CachedLineAddress == LineAddress)
	{
		return;
	}

	ActiveRequest->CachedLineAddress = LineAddress;
	ActiveRequest->CachedMutatedLine = ActiveRequest->LocalMutatedLines.Find(LineAddress);
	ActiveRequest->CachedSpeculativeLine = ActiveRequest->LocalSpeculativeMutatedLines.Find(LineAddress);
	ActiveRequest->CachedHeapLineEntry = FindHeapLine(LineAddress);
}

void FRemoteHeap::TickSubsystem()
{
#if UE_WITH_REMOTE_OBJECT_HANDLE
	//
	// send requests
	//
	{
		// keep track of all requested addresses so we can detect orphans
		TSet<uint64> SeenAddresses;
		for (int32 RequestIndex = 0; RequestIndex < GetRequestCount(); RequestIndex++)
		{
			const FRemoteHeapRequest* Request = GetRequestByIndex(RequestIndex);
			for (const TPair<uint64, ERemoteHeapLineState>& Pair : Request->RequestedLines)
			{
				SeenAddresses.Add(Pair.Key);
			}
		}

		for (uint64 Address : SeenAddresses)
		{
			// for each requested address, find the highest priority reader and writer
			FRemoteHeapOutgoingLineRequest HighestPriorityRequests;

			for (int32 RequestIndex = 0; RequestIndex < GetRequestCount(); RequestIndex++)
			{
				const FRemoteHeapRequest* Request = GetRequestByIndex(RequestIndex);
				const ERemoteHeapLineState* Access = Request->RequestedLines.Find(Address);
				if (!Access)
				{
					continue;
				}

				if (*Access == ERemoteHeapLineState::Exclusive)
				{
					if (!HighestPriorityRequests.WritePriority.IsValid() || IsHigherPriority(Request->Priority, HighestPriorityRequests.WritePriority))
					{
						HighestPriorityRequests.WritePriority = Request->Priority;
					}
				}
				else if (!HighestPriorityRequests.ReadPriority.IsValid() || IsHigherPriority(Request->Priority, HighestPriorityRequests.ReadPriority))
				{
					HighestPriorityRequests.ReadPriority = Request->Priority;
				}
			}

			// check the priorities that we last sent for this address - if they differ
			// from what we just computed, re-send the request
			FRemoteHeapOutgoingLineRequest* LastSent = LastSentLineRequest.Find(Address);

			if (LastSent && (*LastSent == HighestPriorityRequests))
			{
#if WITH_DEV_AUTOMATION_TESTS
				FRemoteHeapCoverage::RecordFlow(ERemoteHeapCoverageFlow::TickRequest_NoChange);
#endif
				continue;
			}

			const FRemoteServerId AllocatorServerId = RemoteHeapGetOwnerServerId(Address);

#if WITH_DEV_AUTOMATION_TESTS
			FRemoteHeapCoverage::RecordFlow(ERemoteHeapCoverageFlow::TickRequest_SendRequestLine);
#endif

			UE_LOGF(LogRemoteHeap, VeryVerbose,
				"TickSubsystem: %llx -> %ls  readPri=%ls writePri=%ls",
				Address, *AllocatorServerId.ToString(),
				*HighestPriorityRequests.ReadPriority.ToString(), *HighestPriorityRequests.WritePriority.ToString());

			if (AllocatorServerId == LocalServerId)
			{
				OnRequestLine(Address, HighestPriorityRequests.ReadPriority, HighestPriorityRequests.WritePriority, LocalServerId);
			}
			else
			{
				RemoteHeapRequestLineDelegate.ExecuteIfBound(AllocatorServerId, Address, HighestPriorityRequests.ReadPriority, HighestPriorityRequests.WritePriority);
			}

			if (HighestPriorityRequests.IsEmpty())
			{
				LastSentLineRequest.Remove(Address);
			}
			else
			{
				LastSentLineRequest.Add(Address, HighestPriorityRequests);
			}
		}

		// check for orphans : anything we've previously sent requests for but no longer need
		for (auto LastSentIter = LastSentLineRequest.CreateIterator(); LastSentIter; ++LastSentIter)
		{
			uint64 Address = LastSentIter.Key();

			if (!SeenAddresses.Contains(Address))
			{
				const FRemoteServerId AllocatorServerId = RemoteHeapGetOwnerServerId(Address);
			
#if WITH_DEV_AUTOMATION_TESTS
				FRemoteHeapCoverage::RecordFlow(ERemoteHeapCoverageFlow::TickRequest_SendRequestLine);
#endif

				if (AllocatorServerId == LocalServerId)
				{
					OnRequestLine(Address, FRemoteWorkPriority{}, FRemoteWorkPriority{}, LocalServerId);
				}
				else
				{
					RemoteHeapRequestLineDelegate.ExecuteIfBound(AllocatorServerId, Address, FRemoteWorkPriority{}, FRemoteWorkPriority{});
				}

				LastSentIter.RemoveCurrent();
			}
		}
	}

	//
	// process incoming requests
	//
	for (auto It = AllocatorLines.CreateIterator(); It; ++It)
	{
		const uint64 Address = It.Key();
		FRemoteHeapAllocatorLineEntry& Entry = It.Value();

		UE_LOGF(LogRemoteHeap, VeryVerbose,
			"  line %llx: ExclusiveOwner=%ls SharedHolders=%d PendingRequests=%d PendingEvictionAcks=%d%ls",
			Address,
			Entry.ExclusiveOwner.IsValid() ? *Entry.ExclusiveOwner.ToString() : TEXT("<none>"),
			Entry.SharedHolders.Num(), Entry.PendingRequests.Num(), Entry.PendingEvictionAcks.Num(),
			Entry.bDeallocating ? TEXT(" [DEALLOCATING]") : TEXT(""));

		// deallocation takes priority
		if (Entry.bDeallocating)
		{
			if (Entry.PendingEvictionAcks.Num() > 0)
			{
				// still waiting for everyone to evict
				UE_LOGF(LogRemoteHeap, VeryVerbose,
					"    deallocating: waiting for %d eviction ack(s)",
					Entry.PendingEvictionAcks.Num());

				continue;
			}

			// All holders have evicted
#if WITH_DEV_AUTOMATION_TESTS
			FRemoteHeapCoverage::RecordFlow(ERemoteHeapCoverageFlow::TryFinishDeallocation_LineRemoved);
#endif

			const uint64 AllocationBase = Entry.AllocationBase;
			const uint64 AllocationSize = Entry.AllocationSize;

			TArray<FRemoteServerId> Notify;
			Notify.Reserve(Entry.PendingRequests.Num());
			for (const TPair<FRemoteServerId, FRemoteHeapOutgoingLineRequest>& Pair : Entry.PendingRequests)
			{
				Notify.Add(Pair.Key);
			}

			UE_LOGF(LogRemoteHeap, Verbose,
				"    deallocating: all evictions drained, notifying %d requester(s), removing entry",
				Notify.Num());

			for (const FRemoteServerId& Dest : Notify)
			{
				if (Dest == LocalServerId)
				{
					OnLineDeallocated(Address);
				}
				else
				{
					RemoteHeapNotifyLineDeallocatedDelegate.ExecuteIfBound(Dest, Address);
				}
			}

			It.RemoveCurrent();

			// If every line in this allocation is now gone, actually free the memory.
			bool bAnyLineRemains = false;
			for (uint64 LineAddress = AllocationBase; LineAddress < AllocationBase + AllocationSize; LineAddress += RemoteHeapLineSize)
			{
				if (AllocatorLines.Contains(LineAddress))
				{
					bAnyLineRemains = true;
					break;
				}
			}

			if (!bAnyLineRemains)
			{
#if WITH_DEV_AUTOMATION_TESTS
				FRemoteHeapCoverage::RecordFlow(ERemoteHeapCoverageFlow::TryFinishDeallocation_AllocationFreed);
#endif

				UE_LOGF(LogRemoteHeap, Verbose,
					"    deallocation complete for allocation %llx (size %llu): freeing memory",
					AllocationBase, AllocationSize);
				BuddyAllocator.Free(AllocationBase, AllocationSize);
			}
		}
		else if (Entry.PendingEvictionAcks.Num() > 0)
		{
			// wait for eviction acks
#if WITH_DEV_AUTOMATION_TESTS
			FRemoteHeapCoverage::RecordFlow(ERemoteHeapCoverageFlow::Scheduler_WaitingForEvictionAcks);
#endif
			UE_LOGF(LogRemoteHeap, VeryVerbose,
				"    waiting for %d eviction ack(s)", Entry.PendingEvictionAcks.Num());
		}
		else
		{
			FRemoteServerId BestReader;
			FRemoteWorkPriority BestReadPriority;
			FRemoteServerId BestWriter;
			FRemoteWorkPriority BestWritePriority;

			for (const TPair<FRemoteServerId, FRemoteHeapOutgoingLineRequest>& Pair : Entry.PendingRequests)
			{
				const FRemoteServerId& Server = Pair.Key;
				const FRemoteHeapOutgoingLineRequest& Request = Pair.Value;

				if (Request.ReadPriority.IsValid())
				{
					if (!BestReader.IsValid() || IsHigherPriority(Request.ReadPriority, BestReadPriority))
					{
						BestReader = Server;
						BestReadPriority = Request.ReadPriority;
					}
				}

				if (Request.WritePriority.IsValid())
				{
					if (!BestWriter.IsValid() || IsHigherPriority(Request.WritePriority, BestWritePriority))
					{
						BestWriter = Server;
						BestWritePriority = Request.WritePriority;
					}
				}
			}

			const bool bDesireExclusive = BestWriter.IsValid() &&
				(!BestReader.IsValid() || IsHigherOrEqualPriority(BestWritePriority, BestReadPriority));

			const bool bDesireShared = !bDesireExclusive && BestReader.IsValid();

			FRemoteServerId DesiredExclusiveOwner;
			TSet<FRemoteServerId> DesiredSharedHolders;

			if (bDesireExclusive)
			{
				DesiredExclusiveOwner = BestWriter;
			}
			else if (bDesireShared)
			{
				for (const TPair<FRemoteServerId, FRemoteHeapOutgoingLineRequest>& Pair : Entry.PendingRequests)
				{
					if (Pair.Value.ReadPriority.IsValid())
					{
						DesiredSharedHolders.Add(Pair.Key);
					}
				}
			}

			if (!bDesireExclusive && !bDesireShared)
			{
				continue;
			}

			auto EvictHolder = [this, Address, &Entry](FRemoteServerId Holder)
			{
				if (Holder == LocalServerId)
				{
					// evicting local holder
					SRemoteHeapLineEntry* HeapEntry = FindHeapLine(Address);

					if (HeapEntry)
					{
						const bool bWasExclusive = (HeapEntry->State == ERemoteHeapLineState::Exclusive);

						if (bWasExclusive)
						{
							// if we held this line exclusive and now we're giving it up,
							// need to copy the mutated data out
							FMemory::Memcpy(Entry.Data, HeapEntry->Data, RemoteHeapLineSize);
						}

						RemoveHeapLine(Address);
					}
				}
				else
				{
					RemoteHeapEvictLineDelegate.ExecuteIfBound(Holder, Address, /*bForDeallocation=*/false);
					Entry.PendingEvictionAcks.Add(Holder);
				}
			};

			if (Entry.ExclusiveOwner.IsValid() && (Entry.ExclusiveOwner != DesiredExclusiveOwner))
			{
				// there is an exclusive holder but they are no longer the desired
				// exclusive holder - ask them to evict so we can move it
				FRemoteServerId OldOwner = Entry.ExclusiveOwner;

				// unset the current owner, we'll set it after we get the ack
				Entry.ExclusiveOwner = FRemoteServerId();

				EvictHolder(OldOwner);

#if WITH_DEV_AUTOMATION_TESTS
				FRemoteHeapCoverage::RecordFlow(ERemoteHeapCoverageFlow::Scheduler_EvictForRegrant);
#endif
			}

			if (bDesireExclusive)
			{
				// we have a server we want to grant exclusive access to,
				// ask all current shared holders to evict
				for (auto SharedHolderIter = Entry.SharedHolders.CreateIterator(); SharedHolderIter; ++SharedHolderIter)
				{
					const FRemoteServerId& SharedHolder = *SharedHolderIter;

					if (SharedHolder != DesiredExclusiveOwner)
					{
						EvictHolder(SharedHolder);
						SharedHolderIter.RemoveCurrent();

#if WITH_DEV_AUTOMATION_TESTS
						FRemoteHeapCoverage::RecordFlow(ERemoteHeapCoverageFlow::Scheduler_EvictForRegrant);
#endif
					}
				}
			}

			// Wait for all eviction acks to complete
			if (Entry.PendingEvictionAcks.Num() > 0)
			{
				continue;
			}

			auto GrantTo = [this, Address, &Entry](FRemoteServerId Target, ERemoteHeapLineState Access)
			{
				if (Target == LocalServerId)
				{
					SRemoteHeapLineEntry* HeapEntry = FindHeapLine(Address);

					if (!HeapEntry)
					{
						HeapEntry = AddHeapLine(Address);
						HeapEntry->Address = Address;
						FMemory::Memcpy(HeapEntry->Data, Entry.Data, RemoteHeapLineSize);
					}

					HeapEntry->State = Access;

#if WITH_DEV_AUTOMATION_TESTS
					FRemoteHeapCoverage::RecordFlow(Access == ERemoteHeapLineState::Exclusive
						? ERemoteHeapCoverageFlow::Scheduler_SelfGrantExclusive
						: ERemoteHeapCoverageFlow::Scheduler_SelfGrantShared);
#endif
				}
				else
				{
					RemoteHeapGrantLineDelegate.ExecuteIfBound(Target, Address,
						TConstArrayView<uint8>(Entry.Data, RemoteHeapLineSize), Access);

#if WITH_DEV_AUTOMATION_TESTS
					FRemoteHeapCoverage::RecordFlow(Access == ERemoteHeapLineState::Exclusive
						? ERemoteHeapCoverageFlow::Scheduler_GrantExclusive_ToRemote
						: ERemoteHeapCoverageFlow::Scheduler_GrantShared_ToRemote);
#endif
				}
			};

			if (DesiredExclusiveOwner.IsValid() && Entry.ExclusiveOwner != DesiredExclusiveOwner)
			{
				GrantTo(DesiredExclusiveOwner, ERemoteHeapLineState::Exclusive);
				Entry.ExclusiveOwner = DesiredExclusiveOwner;
				// Target may have been a Shared holder; clear that too — they now have Exclusive.
				Entry.SharedHolders.Remove(DesiredExclusiveOwner);
			}
			else
			{
				for (const FRemoteServerId& Target : DesiredSharedHolders)
				{
					if (!Entry.SharedHolders.Contains(Target))
					{
						GrantTo(Target, ERemoteHeapLineState::Shared);
						Entry.SharedHolders.Add(Target);
					}
				}
			}
		}
	}
#endif
}

void FRemoteHeap::TickRequest()
{
#if UE_WITH_REMOTE_OBJECT_HANDLE
	ActiveRequest->LocalMutatedLines.Reset();
	ActiveRequest->LocalSpeculativeMutatedLines.Reset();
	ActiveRequest->bHasSpeculativeWrites = false;
	ActiveRequest->InvalidateLineLookupCache();
#endif
}

void FRemoteHeap::TickRequestPreCommit()
{
#if UE_WITH_REMOTE_OBJECT_HANDLE
	if (ActiveRequest && ActiveRequest->bHasSpeculativeWrites)
	{
		RemoteExecutor::AbortTransactionRequiresDependencies(
			TEXT("remote heap speculative writes"));
	}
#endif
}

void FRemoteHeap::TickAbortedRequest()
{
}

bool FRemoteHeap::AreDependenciesSatisfied() const
{
#if UE_WITH_REMOTE_OBJECT_HANDLE
	for (const auto& RequestedLinePair : ActiveRequest->RequestedLines)
	{
		uint64 Address = RequestedLinePair.Key;
		ERemoteHeapLineState NeededState = RequestedLinePair.Value;

		const SRemoteHeapLineEntry* HeapLine = FindHeapLine(Address);

		// Exclusive satisfies both Exclusive and Shared needs.
		// Shared satisfies only Shared needs.
		bool bFound = HeapLine &&
			((HeapLine->State == ERemoteHeapLineState::Exclusive) ||
			 ((HeapLine->State == ERemoteHeapLineState::Shared) && (NeededState == ERemoteHeapLineState::Shared)));

		if (!bFound)
		{
			UE_LOGF(LogRemoteHeap, VeryVerbose, "AreDependenciesSatisfied: dependency not satisfied for Address %llx, needed %ls got %ls",
				Address, LexToString(NeededState), HeapLine ? LexToString(HeapLine->State) : TEXT("not found"));

			return false;
		}
	}
#endif

	return true;
}

void FRemoteHeap::EndRequest(bool bTransactionCommitted)
{
#if UE_WITH_REMOTE_OBJECT_HANDLE
	if (bTransactionCommitted)
	{
		// commit the mutated lines into the line cache
		for (TPair<uint64, SRemoteHeapLineData>& MutatedLinePair : ActiveRequest->LocalMutatedLines)
		{
			if (SRemoteHeapLineEntry* HeapLine = FindHeapLine(MutatedLinePair.Key))
			{
				FMemory::Memcpy(HeapLine->Data, MutatedLinePair.Value.Data, RemoteHeapLineSize);
			}
		}

		ActiveRequest->LocalMutatedLines.Reset();
		ActiveRequest->LocalSpeculativeMutatedLines.Reset();
		ActiveRequest->bHasSpeculativeWrites = false;
		ActiveRequest->InvalidateLineLookupCache();
	}
#endif
}

void FRemoteHeap::BeginMultiServerCommit(TArray<FRemoteServerId>& OutMultiServerCommitRemoteServers)
{
}

void FRemoteHeap::ExecuteMultiServerCommit()
{
}

void FRemoteHeap::AbortMultiServerCommit()
{
}

void FRemoteHeap::CommitMultiServerCommit()
{
}

void FRemoteHeap::OnRequestLine(uint64 Address, FRemoteWorkPriority ReadPriority, FRemoteWorkPriority WritePriority, FRemoteServerId Sender)
{
#if UE_WITH_REMOTE_OBJECT_HANDLE
	UE_LOGF(LogRemoteHeap, VeryVerbose, "OnRequestLine: %llx from %ls readPri=%ls writePri=%ls",
		Address, *Sender.ToString(), *ReadPriority.ToString(), *WritePriority.ToString());

	FRemoteHeapAllocatorLineEntry* Entry = AllocatorLines.Find(Address);
	if (!Entry)
	{
		// Either the line doesn't exist or it was deallocated before this request arrived.
		// Notify the sender so they drop the dependency.
		if (Sender == LocalServerId)
		{
			OnLineDeallocated(Address);
		}
		else
		{
			RemoteHeapNotifyLineDeallocatedDelegate.ExecuteIfBound(Sender, Address);
		}
		return;
	}

	FRemoteHeapOutgoingLineRequest NewRequest;
	NewRequest.ReadPriority = ReadPriority;
	NewRequest.WritePriority = WritePriority;

	if (NewRequest.IsEmpty())
	{
		// remote server no longer needs this line
		if (Entry->PendingRequests.Remove(Sender) > 0)
		{
#if WITH_DEV_AUTOMATION_TESTS
			FRemoteHeapCoverage::RecordFlow(ERemoteHeapCoverageFlow::OnRequestLine_Clear);
#endif
		}
	}
	else if (FRemoteHeapOutgoingLineRequest* Existing = Entry->PendingRequests.Find(Sender))
	{
		// update the requested priorities
		*Existing = NewRequest;

#if WITH_DEV_AUTOMATION_TESTS
		FRemoteHeapCoverage::RecordFlow(ERemoteHeapCoverageFlow::OnRequestLine_Update);
#endif
	}
	else
	{
		Entry->PendingRequests.Add(Sender, NewRequest);

#if WITH_DEV_AUTOMATION_TESTS
		FRemoteHeapCoverage::RecordFlow(ERemoteHeapCoverageFlow::OnRequestLine_New);
#endif
	}
#endif
}

void FRemoteHeap::OnEvictLine(uint64 Address, bool bForDeallocation)
{
#if UE_WITH_REMOTE_OBJECT_HANDLE
	UE_LOGF(LogRemoteHeap, VeryVerbose, "OnEvictLine: %llx forDealloc=%d", Address, (int32)bForDeallocation);

	const FRemoteServerId Allocator = RemoteHeapGetOwnerServerId(Address);
	check(Allocator != LocalServerId);

	SRemoteHeapLineEntry* HeapEntry = FindHeapLine(Address);

	if (bForDeallocation)
	{
#if WITH_DEV_AUTOMATION_TESTS
		FRemoteHeapCoverage::RecordFlow(ERemoteHeapCoverageFlow::OnEvictLine_DropDeallocate);
#endif

		if (HeapEntry)
		{
			RemoveHeapLine(Address);
		}

		LastSentLineRequest.Remove(Address);
		RemoteHeapEvictAckDeallocatedDelegate.ExecuteIfBound(Allocator, Address);
		return;
	}

	check(HeapEntry);

	if (HeapEntry->State == ERemoteHeapLineState::Exclusive)
	{
		TArray<uint8, TInlineAllocator<RemoteHeapLineSize>> Data;
		Data.Append(HeapEntry->Data, RemoteHeapLineSize);
		RemoveHeapLine(Address);
		RemoteHeapEvictAckExclusiveDelegate.ExecuteIfBound(Allocator, Address, TConstArrayView<uint8>(Data.GetData(), Data.Num()));

#if WITH_DEV_AUTOMATION_TESTS
		FRemoteHeapCoverage::RecordFlow(ERemoteHeapCoverageFlow::OnEvictLine_DropExclusive);
#endif
	}
	else
	{
		RemoveHeapLine(Address);
		RemoteHeapEvictAckSharedDelegate.ExecuteIfBound(Allocator, Address);

#if WITH_DEV_AUTOMATION_TESTS
		FRemoteHeapCoverage::RecordFlow(ERemoteHeapCoverageFlow::OnEvictLine_DropShared);
#endif
	}
#endif
}

void FRemoteHeap::OnEvictAckShared(uint64 Address, FRemoteServerId Sender)
{
#if UE_WITH_REMOTE_OBJECT_HANDLE
	UE_LOGF(LogRemoteHeap, VeryVerbose, "OnEvictAckShared: %llx from %ls", Address, *Sender.ToString());

	FRemoteHeapAllocatorLineEntry* Entry = AllocatorLines.Find(Address);
	if (!Entry)
	{
		return;
	}

	// Stale ack from a regrant round preempted by OnDeallocate. PendingEvictionAcks
	// has been re-populated for the dealloc round; only EvictAckDeallocated may drain it.
	if (Entry->bDeallocating)
	{
		return;
	}

	Entry->SharedHolders.Remove(Sender);
	Entry->PendingEvictionAcks.Remove(Sender);

#if WITH_DEV_AUTOMATION_TESTS
	if (Entry->PendingEvictionAcks.Num() == 0)
	{
		FRemoteHeapCoverage::RecordFlow(ERemoteHeapCoverageFlow::OnEvictAck_AllAcksDrained);
	}
#endif

#endif
}

void FRemoteHeap::OnEvictAckExclusive(uint64 Address, TConstArrayView<uint8> Data, FRemoteServerId Sender)
{
#if UE_WITH_REMOTE_OBJECT_HANDLE
	UE_LOGF(LogRemoteHeap, VeryVerbose, "OnEvictAckExclusive: %llx from %ls", Address, *Sender.ToString());

	FRemoteHeapAllocatorLineEntry* Entry = AllocatorLines.Find(Address);
	if (!Entry)
	{
		return;
	}

	// Stale ack from a regrant round preempted by OnDeallocate. PendingEvictionAcks
	// has been re-populated for the dealloc round; only EvictAckDeallocated may drain it.
	// The carried data is also irrelevant — the line is being freed.
	if (Entry->bDeallocating)
	{
		return;
	}

	ensure(Data.Num() == RemoteHeapLineSize);
	FMemory::Memcpy(Entry->Data, Data.GetData(), RemoteHeapLineSize);

	if (Entry->ExclusiveOwner == Sender)
	{
		Entry->ExclusiveOwner = FRemoteServerId();
	}

	Entry->PendingEvictionAcks.Remove(Sender);

#if WITH_DEV_AUTOMATION_TESTS
	if (Entry->PendingEvictionAcks.Num() == 0)
	{
		FRemoteHeapCoverage::RecordFlow(ERemoteHeapCoverageFlow::OnEvictAck_AllAcksDrained);
	}
#endif
#endif
}

void FRemoteHeap::OnEvictAckDeallocated(uint64 Address, FRemoteServerId Sender)
{
#if UE_WITH_REMOTE_OBJECT_HANDLE
	UE_LOGF(LogRemoteHeap, VeryVerbose, "OnEvictAckDeallocated: %llx from %ls", Address, *Sender.ToString());

	FRemoteHeapAllocatorLineEntry* Entry = AllocatorLines.Find(Address);
	if (!Entry)
	{
		return;
	}

	if (Entry->ExclusiveOwner == Sender)
	{
		Entry->ExclusiveOwner = FRemoteServerId();
	}
	Entry->SharedHolders.Remove(Sender);
	Entry->PendingEvictionAcks.Remove(Sender);

#if WITH_DEV_AUTOMATION_TESTS
	if (Entry->PendingEvictionAcks.Num() == 0)
	{
		FRemoteHeapCoverage::RecordFlow(ERemoteHeapCoverageFlow::OnEvictAck_AllAcksDrained);
	}
#endif
#endif
}

void FRemoteHeap::OnGrantLine(uint64 Address, TConstArrayView<uint8> Data, ERemoteHeapLineState Access)
{
#if UE_WITH_REMOTE_OBJECT_HANDLE
	UE_LOGF(LogRemoteHeap, VeryVerbose, "OnGrantLine: %llx access=%ls", Address, LexToString(Access));

	ensure(Data.Num() == RemoteHeapLineSize);

	SRemoteHeapLineEntry* HeapEntry = FindHeapLine(Address);
	if (!HeapEntry)
	{
		HeapEntry = AddHeapLine(Address);
		HeapEntry->Address = Address;
	}
	FMemory::Memcpy(HeapEntry->Data, Data.GetData(), RemoteHeapLineSize);
	HeapEntry->State = Access;

#if WITH_DEV_AUTOMATION_TESTS
	FRemoteHeapCoverage::RecordFlow(ERemoteHeapCoverageFlow::OnGrantLine_Installed);
#endif
#endif
}

void FRemoteHeap::OnDeallocate(uint64 AllocationBase)
{
#if UE_WITH_REMOTE_OBJECT_HANDLE
	// Locate allocation metadata via the first line.
	FRemoteHeapAllocatorLineEntry* FirstEntry = AllocatorLines.Find(AllocationBase);
	if (!FirstEntry)
	{
		// Already gone — nothing to do.
		UE_LOGF(LogRemoteHeap, Verbose, "OnDeallocate: %llx (entry already gone, ignoring)", AllocationBase);
		return;
	}
	const uint64 AllocationSize = FirstEntry->AllocationSize;
	check(AllocationSize > 0);

	const uint64 LineCount = AllocationSize / RemoteHeapLineSize;
	UE_LOGF(LogRemoteHeap, Verbose, "OnDeallocate: allocation %llx size %llu (%llu lines), starting drain",
		AllocationBase, AllocationSize, LineCount);

#if WITH_DEV_AUTOMATION_TESTS
	FRemoteHeapCoverage::RecordFlow(ERemoteHeapCoverageFlow::OnDeallocate_StartedDrain);
#endif

	for (uint64 L = AllocationBase; L < AllocationBase + AllocationSize; L += RemoteHeapLineSize)
	{
		FRemoteHeapAllocatorLineEntry* Entry = AllocatorLines.Find(L);
		check(Entry);
		Entry->bDeallocating = true;

		// Cancel any in-flight regrant eviction round — we're now evicting for deallocation.
		// The PendingEvictionAcks set is reused: we issue fresh EvictLine(bForDeallocation=true)
		// to every current holder. Any previous EvictLine messages that haven't been acked
		// yet will arrive at the holder and trigger an EvictAckShared/Exclusive; we filter
		// those on receipt because the holder has already dropped the line.
		Entry->PendingEvictionAcks.Reset();

		auto EvictOrSelfDrop = [this, L, Entry](FRemoteServerId Holder)
		{
			if (Holder == LocalServerId)
			{
				if (FindHeapLine(L))
				{
					RemoveHeapLine(L);
				}
				LastSentLineRequest.Remove(L);
			}
			else
			{
				RemoteHeapEvictLineDelegate.ExecuteIfBound(Holder, L, /*bForDeallocation=*/true);
				Entry->PendingEvictionAcks.Add(Holder);
			}
		};

		if (Entry->ExclusiveOwner.IsValid())
		{
			FRemoteServerId Owner = Entry->ExclusiveOwner;
			Entry->ExclusiveOwner = FRemoteServerId();
			EvictOrSelfDrop(Owner);
		}

		for (const FRemoteServerId& Sh : Entry->SharedHolders)
		{
			EvictOrSelfDrop(Sh);
		}

		Entry->SharedHolders.Reset();
	}
#endif
}

void FRemoteHeap::OnLineDeallocated(uint64 Address)
{
#if UE_WITH_REMOTE_OBJECT_HANDLE
	UE_LOGF(LogRemoteHeap, Verbose, "OnLineDeallocated: %llx", Address);
#if WITH_DEV_AUTOMATION_TESTS
	FRemoteHeapCoverage::RecordFlow(ERemoteHeapCoverageFlow::OnLineDeallocated);
#endif

	RemoveHeapLine(Address);
	LastSentLineRequest.Remove(Address);

	// Remove from all active requests' RequestedLines maps 
	// so AreDependenciesSatisfied no longer blocks
	for (int32 RequestIndex = 0; RequestIndex < GetRequestCount(); RequestIndex++)
	{
		FRemoteHeapRequest* Request = GetRequestByIndex(RequestIndex);
		Request->RequestedLines.Remove(Address);
	}
#endif
}

void FRemoteHeap::ExtractHeapRangeReadonly(uint64 StartAddress, uint64 Size, void* DstData, bool bWillWriteHint)
{
#if UE_WITH_REMOTE_OBJECT_HANDLE
	uint64 LineAddressCursor = StartAddress & RemoteHeapLineMask;
	FRemoteServerId OwnerServerId = RemoteHeapGetOwnerServerId(StartAddress);

	UE_LOGF(LogRemoteHeapDetail, VeryVerbose, "ExtractHeapRangeReadonly StartAddress: %llx Size %llu | Owner %ls | bWillWriteHint %d", StartAddress, Size, *OwnerServerId.ToString(), bWillWriteHint);

	uint8* DstCursor = (uint8*)DstData;
	uint64 DstAddressCursor = StartAddress;
	uint64 DstSizeRemaining = Size;

	TArray<uint64, TInlineAllocator<8>> PendingUnavailable;

	while (DstSizeRemaining)
	{
		uint64 LineOffset = DstAddressCursor - LineAddressCursor;
		uint64 SizeToCopy = FMath::Min(DstSizeRemaining, RemoteHeapLineSize - LineOffset);
		check(SizeToCopy > 0);
		check(SizeToCopy <= Size);

		bool bFound = false;

		LookupLineWithCache(LineAddressCursor);

		// is this line locally mutable?
		if (SRemoteHeapLineData* MutableLine = ActiveRequest->CachedMutatedLine)
		{
			UE_LOGF(LogRemoteHeapDetail, VeryVerbose, "ExtractHeapRangeReadonly: line %llx found in mutable section", LineAddressCursor);

			// found the data in the mutable section
			FMemory::Memcpy(DstCursor, &MutableLine->Data[(uint32)LineOffset], SizeToCopy);

			bFound = true;
		}
		else if (FRemoteHeapSpeculativeLine* SpecLine = ActiveRequest->CachedSpeculativeLine)
		{
			if (!SpecLine->TestAllBytesWritten(LineOffset, SizeToCopy))
			{
				// Reading bytes that were not written speculatively — we have no
				// valid data to return. Abort immediately so the executor can fetch
				// the line for the next run. The Exclusive request was already
				// recorded by the write path that created this speculative line.
				RemoteExecutor::AbortTransactionRequiresDependencies(
					TEXT("remote heap read of unwritten speculative byte"));
				return;
			}

			UE_LOGF(LogRemoteHeapDetail, VeryVerbose, "ExtractHeapRangeReadonly: line %llx found in speculative section", LineAddressCursor);
			FMemory::Memcpy(DstCursor, &SpecLine->Data[(uint32)LineOffset], SizeToCopy);
			bFound = true;
		}
		else if (SRemoteHeapLineEntry* HeapLine = ActiveRequest->CachedHeapLineEntry)
		{
			// check the global cache
			if (HeapLine->State == ERemoteHeapLineState::Exclusive ||
				HeapLine->State == ERemoteHeapLineState::Shared)
			{
				UE_LOGF(LogRemoteHeapDetail, VeryVerbose, "ExtractHeapRangeReadonly: line %llx found in readonly section", LineAddressCursor);
				FMemory::Memcpy(DstCursor, &HeapLine->Data[(uint32)LineOffset], SizeToCopy);

				bFound = true;
			}
		}

		if (!bFound)
		{
			PendingUnavailable.Add(LineAddressCursor);
		}

		LineAddressCursor += RemoteHeapLineSize;

		DstCursor += SizeToCopy;
		DstAddressCursor += SizeToCopy;
		DstSizeRemaining -= SizeToCopy;
	}

	if (PendingUnavailable.Num() > 0)
	{
		UE_AUTORTFM_OPEN
		{
			for (uint64 UnavailableLine : PendingUnavailable)
			{
				if (bWillWriteHint)
				{
					// Write subsumes Read — set Write directly
					ActiveRequest->RequestedLines.FindOrAdd(UnavailableLine) = ERemoteHeapLineState::Exclusive;
				}
				else
				{
					// if the line is already requested, don't overwrite it (it might be requested for
					// write, which we don't want to downgrade)
					ERemoteHeapLineState* Existing = ActiveRequest->RequestedLines.Find(UnavailableLine);
					if (!Existing)
					{
						ActiveRequest->RequestedLines.Add(UnavailableLine, ERemoteHeapLineState::Shared);
					}
				}
			}
		};

		if (bWillWriteHint)
		{
			RemoteExecutor::AbortTransactionRequiresDependencies(TEXT("remote heap read (with write hint)"));
		}
		else
		{
			RemoteExecutor::AbortTransactionRequiresDependencies(TEXT("remote heap read"));
		}
	}
#endif
}

void FRemoteHeap::InsertHeapRangeMutable(uint64 StartAddress, uint64 Size, const void* SrcData)
{
#if UE_WITH_REMOTE_OBJECT_HANDLE
	uint64 LineAddressCursor = StartAddress & RemoteHeapLineMask;
	FRemoteServerId OwnerServerId = RemoteHeapGetOwnerServerId(StartAddress);

	UE_LOGF(LogRemoteHeapDetail, VeryVerbose, "InsertHeapRangeMutable StartAddress: %llx Size %llu | Owner %ls", StartAddress, Size, *OwnerServerId.ToString());

	const uint8* SrcCursor = (const uint8*)SrcData;
	uint64 SrcAddressCursor = StartAddress;
	uint64 SrcSizeRemaining = Size;

	// Lines for which we need to record an Exclusive RequestedLines entry
	// (Shared promotions and Remote/missing speculative writes).
	TArray<uint64, TInlineAllocator<8>> NewlyRequestedLines;

	bool bAnySpeculative = false;

	while (SrcSizeRemaining)
	{
		uint64 LineOffset = SrcAddressCursor - LineAddressCursor;
		uint64 SizeToCopy = FMath::Min(SrcSizeRemaining, RemoteHeapLineSize - LineOffset);
		check(SizeToCopy > 0);
		check(SizeToCopy <= Size);

		LookupLineWithCache(LineAddressCursor);

		// 1) already in LocalMutatedLines?
		if (SRemoteHeapLineData* MutableHeapLine = ActiveRequest->CachedMutatedLine)
		{
			UE_LOGF(LogRemoteHeapDetail, VeryVerbose, "InsertHeapRangeMutable: line %llx found in mutable section", LineAddressCursor);
			FMemory::Memcpy(&MutableHeapLine->Data[(uint32)LineOffset], SrcCursor, SizeToCopy);
		}
		// 2) already in LocalSpeculativeMutatedLines?
		else if (FRemoteHeapSpeculativeLine* SpecLine = ActiveRequest->CachedSpeculativeLine)
		{
			UE_LOGF(LogRemoteHeapDetail, VeryVerbose, "InsertHeapRangeMutable: line %llx found in speculative section", LineAddressCursor);
			FMemory::Memcpy(&SpecLine->Data[(uint32)LineOffset], SrcCursor, SizeToCopy);
			SpecLine->MarkBytesWritten(LineOffset, SizeToCopy);
			bAnySpeculative = true;
		}
		else
		{
			SRemoteHeapLineEntry* HeapLine = ActiveRequest->CachedHeapLineEntry;

			if (HeapLine && HeapLine->State == ERemoteHeapLineState::Exclusive)
			{
				// 3) Exclusive — promote to LocalMutatedLines
				UE_LOGF(LogRemoteHeapDetail, VeryVerbose, "InsertHeapRangeMutable: line %llx found in readonly section, moving to mutable", LineAddressCursor);
				SRemoteHeapLineData& PromotedLine = ActiveRequest->LocalMutatedLines.Add(LineAddressCursor, *HeapLine);
				FMemory::Memcpy(&PromotedLine.Data[(uint32)LineOffset], SrcCursor, SizeToCopy);

				ActiveRequest->CachedMutatedLine = &PromotedLine;
			}
			else if (HeapLine && HeapLine->State == ERemoteHeapLineState::Shared)
			{
				// 4) Shared — promote speculatively to LocalMutatedLines.
				UE_LOGF(LogRemoteHeapDetail, VeryVerbose, "InsertHeapRangeMutable: line %llx Shared, promoting speculatively to mutable", LineAddressCursor);
				SRemoteHeapLineData& PromotedLine = ActiveRequest->LocalMutatedLines.Add(LineAddressCursor, *HeapLine);
				FMemory::Memcpy(&PromotedLine.Data[(uint32)LineOffset], SrcCursor, SizeToCopy);
				bAnySpeculative = true;
				NewlyRequestedLines.Add(LineAddressCursor);

				ActiveRequest->CachedMutatedLine = &PromotedLine;
			}
			else
			{
				// 5) No HeapLines entry — record bytes + mask in LocalSpeculativeMutatedLines.
				check(!HeapLine);
				UE_LOGF(LogRemoteHeapDetail, VeryVerbose, "InsertHeapRangeMutable: line %llx no entry, recording speculative bytes",
					LineAddressCursor);
				FRemoteHeapSpeculativeLine& NewSpecLine = ActiveRequest->LocalSpeculativeMutatedLines.Add(LineAddressCursor);
				NewSpecLine.Address = LineAddressCursor;
				NewSpecLine.Data.SetNumZeroed(RemoteHeapLineSize);
				FMemory::Memcpy(&NewSpecLine.Data[(uint32)LineOffset], SrcCursor, SizeToCopy);
				NewSpecLine.MarkBytesWritten(LineOffset, SizeToCopy);
				bAnySpeculative = true;
				NewlyRequestedLines.Add(LineAddressCursor);

				ActiveRequest->CachedSpeculativeLine = &NewSpecLine;
			}
		}

		LineAddressCursor += RemoteHeapLineSize;
		SrcCursor += SizeToCopy;
		SrcAddressCursor += SizeToCopy;
		SrcSizeRemaining -= SizeToCopy;
	}

	if (bAnySpeculative)
	{
		UE_AUTORTFM_OPEN
		{
			for (uint64 RequestedLine : NewlyRequestedLines)
			{
				ActiveRequest->RequestedLines.FindOrAdd(RequestedLine) = ERemoteHeapLineState::Exclusive;
			}
		};

		ActiveRequest->bHasSpeculativeWrites = true;
	}

	// No abort here — TickRequestPreCommit will abort at the natural commit
	// point if speculative writes occurred this run.
#endif
}

uint8 FRemoteHeap::RemoteHeapRead1(uint64 Addr, bool bWillWriteHint)
{
	uint8 Result = 0;
	ExtractHeapRangeReadonly(Addr, sizeof(Result), &Result, bWillWriteHint);

	UE_LOGF(LogRemoteHeapDetail, VeryVerbose, "RemoteHeapRead1: %llx %02x", Addr, (uint32)Result);
	return Result;
}

void FRemoteHeap::RemoteHeapWrite1(uint64 Addr, uint8 Value)
{
	InsertHeapRangeMutable(Addr, sizeof(Value), &Value);
	UE_LOGF(LogRemoteHeapDetail, VeryVerbose, "RemoteHeapWrite1: %llx %02x", Addr, (uint32)Value);
}

uint16 FRemoteHeap::RemoteHeapRead2(uint64 Addr, bool bWillWriteHint)
{
	uint16 Result = 0;
	ExtractHeapRangeReadonly(Addr, sizeof(Result), &Result, bWillWriteHint);

	UE_LOGF(LogRemoteHeapDetail, VeryVerbose, "RemoteHeapRead2: %llx %04x", Addr, Result);
	return Result;
}

void FRemoteHeap::RemoteHeapWrite2(uint64 Addr, uint16 Value)
{
	InsertHeapRangeMutable(Addr, sizeof(Value), &Value);
	UE_LOGF(LogRemoteHeapDetail, VeryVerbose, "RemoteHeapWrite2: %llx %04x", Addr, Value);
}

uint32 FRemoteHeap::RemoteHeapRead4(uint64 Addr, bool bWillWriteHint)
{
	uint32 Result = 0;
	ExtractHeapRangeReadonly(Addr, sizeof(Result), &Result, bWillWriteHint);

	UE_LOGF(LogRemoteHeapDetail, VeryVerbose, "RemoteHeapRead4: %llx %08x", Addr, Result);
	return Result;
}

void FRemoteHeap::RemoteHeapWrite4(uint64 Addr, uint32 Value)
{
	InsertHeapRangeMutable(Addr, sizeof(Value), &Value);
	UE_LOGF(LogRemoteHeapDetail, VeryVerbose, "RemoteHeapWrite4: %llx %08x", Addr, Value);
}

uint64 FRemoteHeap::RemoteHeapRead8(uint64 Addr, bool bWillWriteHint)
{
	uint64 Result = 0;
	ExtractHeapRangeReadonly(Addr, sizeof(Result), &Result, bWillWriteHint);

	UE_LOGF(LogRemoteHeapDetail, VeryVerbose, "RemoteHeapRead8: %llx %016llx", Addr, Result);
	return Result;
}

void FRemoteHeap::RemoteHeapWrite8(uint64 Addr, uint64 Value)
{
	InsertHeapRangeMutable(Addr, sizeof(Value), &Value);
	UE_LOGF(LogRemoteHeapDetail, VeryVerbose, "RemoteHeapWrite8: %llx %016llx", Addr, Value);
}

void FRemoteHeap::RemoteHeapRead(void* DestPointer, uint64 Size, uint64 SourceAddress, bool bWillWriteHint)
{
	ExtractHeapRangeReadonly(SourceAddress, Size, DestPointer, bWillWriteHint);
	UE_LOGF(LogRemoteHeapDetail, VeryVerbose, "RemoteHeapRead: %llx (size %llu)", SourceAddress, Size);
}

void FRemoteHeap::RemoteHeapWrite(uint64 DestAddress, uint64 Size, const void* SourcePointer)
{
	InsertHeapRangeMutable(DestAddress, Size, SourcePointer);
	UE_LOGF(LogRemoteHeapDetail, VeryVerbose, "RemoteHeapWrite: %llx (size %llu)", DestAddress, Size);
}

void* FRemoteHeap::RemoteHeapAllocate(uint64 Size)
{
	void* Result = nullptr;

#if UE_WITH_REMOTE_OBJECT_HANDLE && UE_AUTORTFM
	// pad allocations to a multiple of the line size
	// so separate allocations never get shared and can
	// be migrated separately
	Size = (Size > 0) ? Size : 1;
	Size = (Size + RemoteHeapLineSize-1) & RemoteHeapLineMask;

	Result = (void*)BuddyAllocator.Allocate(Size);

	uint64 AllocationBase = (uint64)Result;
	uint64 LineAddressCursor = AllocationBase;
	uint64 LineAddressEnd = LineAddressCursor + Size;

	const uint64 LineCount = Size / RemoteHeapLineSize;
	while(LineAddressCursor < LineAddressEnd)
	{
		// Local data cache: we hold the line Exclusive (zeroed).
		SRemoteHeapLineEntry* NewHeapLine = FRemoteHeap::Instance->AddHeapLine(LineAddressCursor);
		NewHeapLine->Address = LineAddressCursor;
		NewHeapLine->State = ERemoteHeapLineState::Exclusive;

		// Allocator directory: this server is the Exclusive owner. AllocationBase/Size
		// recorded so the deallocation path can find them later.
		FRemoteHeapAllocatorLineEntry& AllocEntry =
			FRemoteHeap::Instance->AllocatorLines.Add(LineAddressCursor);
		AllocEntry.ExclusiveOwner = FRemoteHeap::Instance->LocalServerId;
		AllocEntry.AllocationBase = AllocationBase;
		AllocEntry.AllocationSize = Size;

		LineAddressCursor += RemoteHeapLineSize;
	}

	UE_LOGF(LogRemoteHeap, Verbose,
		"RemoteHeapAllocate: %llx (size %llu, %llu line(s)) — owner=%ls",
		Result, Size, LineCount, *FRemoteHeap::Instance->LocalServerId.ToString());

#endif

	return Result;
}

void FRemoteHeap::RemoteHeapDeallocate(void* Ptr)
{
	if (Ptr == nullptr)
	{
		return;
	}

#if UE_WITH_REMOTE_OBJECT_HANDLE && UE_AUTORTFM
	uint64 Address = 0;
	FMemory::Memcpy(&Address, &Ptr, sizeof(uint64));

	uint64 LineAddress = Address & RemoteHeapLineMask;
	check(Address == LineAddress);

	// Validate the address falls inside the remote heap address space.
	checkf((LineAddress & 0xFF00000000000000ull) == RemoteHeapBaseAddress,
		TEXT("RemoteHeapDeallocate: address %llx is not in the remote heap address space"), LineAddress);

	FRemoteServerId OwnerServer = RemoteHeapGetOwnerServerId(Address);

	// Defer the actual deallocation request to commit time so we don't free
	// memory that an aborted transaction needed.
	UE_AUTORTFM_ONCOMMIT(this, Address, OwnerServer)
	{
		if (OwnerServer == LocalServerId)
		{
			UE_LOGF(LogRemoteHeap, Verbose, "RemoteHeapDeallocate (local): %llx", Address);
			OnDeallocate(Address);
		}
		else
		{
			UE_LOGF(LogRemoteHeap, Verbose, "RemoteHeapDeallocate (remote %ls): %llx", *OwnerServer.ToString(), Address);
			RemoteHeapDeallocateDelegate.ExecuteIfBound(OwnerServer, Address);
		}
	};
#endif
}

void RemoteHeapOnRequestLine(uint64 Address, FRemoteWorkPriority ReadPriority, FRemoteWorkPriority WritePriority, FRemoteServerId Sender)
{
	FRemoteHeap::Instance->OnRequestLine(Address, ReadPriority, WritePriority, Sender);
}

void RemoteHeapOnEvictLine(uint64 Address, bool bForDeallocation)
{
	FRemoteHeap::Instance->OnEvictLine(Address, bForDeallocation);
}

void RemoteHeapOnEvictAckShared(uint64 Address, FRemoteServerId Sender)
{
	FRemoteHeap::Instance->OnEvictAckShared(Address, Sender);
}

void RemoteHeapOnEvictAckExclusive(uint64 Address, TConstArrayView<uint8> Data, FRemoteServerId Sender)
{
	FRemoteHeap::Instance->OnEvictAckExclusive(Address, Data, Sender);
}

void RemoteHeapOnEvictAckDeallocated(uint64 Address, FRemoteServerId Sender)
{
	FRemoteHeap::Instance->OnEvictAckDeallocated(Address, Sender);
}

void RemoteHeapOnGrantLine(uint64 Address, TConstArrayView<uint8> Data, ERemoteHeapLineState Access)
{
	FRemoteHeap::Instance->OnGrantLine(Address, Data, Access);
}

void RemoteHeapOnDeallocate(uint64 AllocationBase)
{
	FRemoteHeap::Instance->OnDeallocate(AllocationBase);
}

void RemoteHeapOnLineDeallocated(uint64 Address)
{
	FRemoteHeap::Instance->OnLineDeallocated(Address);
}

void* FRemoteHeapAllocator::Allocate(uint32 Size)
{
	FRemoteHeap* RemoteHeap = FRemoteHeap::Instance;

	void* Memory = nullptr;
	if (RemoteHeap)
	{
		Memory = RemoteHeap->RemoteHeapAllocate(Size);
	}
	else
	{
		// fallback to malloc
		Memory = FMemory::Malloc(Size);
	}

	return Memory;
}

void FRemoteHeapAllocator::Deallocate(void* Pointer)
{
	FRemoteHeap* RemoteHeap = FRemoteHeap::Instance;

	if (RemoteHeap)
	{
		RemoteHeap->RemoteHeapDeallocate(Pointer);
	}
	else
	{
		// fallback to malloc
		FMemory::Free(Pointer);
	}
}

void FRemoteHeapAllocator::ForAnyElementType::ResizeAllocation(FRemoteHeapAllocator::SizeType CurrentNum, FRemoteHeapAllocator::SizeType NewMax, FRemoteHeapAllocator::SizeType NumBytesPerElement)
{
	FRemoteHeap* RemoteHeap = FRemoteHeap::Instance;

	if (RemoteHeap)
	{
		if (NewMax == 0)
		{
			RemoteHeap->RemoteHeapDeallocate(Allocation);
			Allocation = nullptr;
		}
		else
		{
			void* NewMemory = RemoteHeap->RemoteHeapAllocate(NewMax * NumBytesPerElement);

			if (CurrentNum != 0)
			{
				FMemory::Memcpy(NewMemory, Allocation, CurrentNum * NumBytesPerElement); //-V575
			}

			RemoteHeap->RemoteHeapDeallocate(Allocation);
			Allocation = NewMemory;
		}
	}
	else
	{
		// fallback to malloc
		void* NewMemory = FMemory::Malloc(NewMax * NumBytesPerElement);

		if (CurrentNum != 0)
		{
			FMemory::Memcpy(NewMemory, Allocation, CurrentNum * NumBytesPerElement); //-V575
		}

		FMemory::Free(Allocation);
		Allocation = NewMemory;
	}
}

FRemoteHeapAllocator::ForAnyElementType::~ForAnyElementType()
{
	FRemoteHeap* RemoteHeap = FRemoteHeap::Instance;

	if (RemoteHeap)
	{
		RemoteHeap->RemoteHeapDeallocate(Allocation);
	}
	else
	{
		// fallback to malloc
		FMemory::Free(Allocation);
	}

	Allocation = nullptr;
}

bool RemoteObject::IsPointerOnRemoteHeap(const void* Pointer)
{
	union
	{
		const void* P;
		uint64 Value;
	};

	P = Pointer;
	return (Value & 0xFF00000000000000ull) == RemoteHeapBaseAddress;
}

} // namespace UE
