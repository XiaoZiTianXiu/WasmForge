// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "AutoRTFM.h"
#include "HAL/PlatformMath.h"
#include "UObject/RemoteExecutor.h"
#include "RemoteHeap.generated.h"

namespace UE
{
const uint64 RemoteHeapSizePerServer = 0x0000000400000000ull; // 16GiB
constexpr uint64 RemoteHeapLineSize = 128;

enum class ERemoteHeapLineState : uint8
{
	Exclusive,
	Shared,
};

extern TDelegate<void(FRemoteServerId /*Destination*/, uint64 /*Address*/,
	FRemoteWorkPriority /*ReadPriority*/, FRemoteWorkPriority /*WritePriority*/)>
	RemoteHeapRequestLineDelegate;

// Eviction request
extern TDelegate<void(FRemoteServerId /*Destination*/, uint64 /*Address*/, bool /*bForDeallocation*/)>
	RemoteHeapEvictLineDelegate;

// Acks
extern TDelegate<void(FRemoteServerId /*Destination*/, uint64 /*Address*/)>
	RemoteHeapEvictAckSharedDelegate;

extern TDelegate<void(FRemoteServerId /*Destination*/, uint64 /*Address*/, TConstArrayView<uint8> /*Data*/)>
	RemoteHeapEvictAckExclusiveDelegate;

extern TDelegate<void(FRemoteServerId /*Destination*/, uint64 /*Address*/)>
	RemoteHeapEvictAckDeallocatedDelegate;

extern TDelegate<void(FRemoteServerId /*Destination*/, uint64 /*Address*/, TConstArrayView<uint8> /*Data*/, ERemoteHeapLineState /*Access*/)>
	RemoteHeapGrantLineDelegate;

extern TDelegate<void(FRemoteServerId /*Destination*/, uint64 /*AllocationBase*/)>
	RemoteHeapDeallocateDelegate;

extern TDelegate<void(FRemoteServerId /*Destination*/, uint64 /*Address*/)>
	RemoteHeapNotifyLineDeallocatedDelegate;

class FRemoteHeapBuddyAllocator
{
	static constexpr int32 MinBlockSizeLog2 = (int32)FPlatformMath::FloorLog2_64(RemoteHeapLineSize);
	static constexpr int32 OrderCount = (int32)FPlatformMath::FloorLog2_64(RemoteHeapSizePerServer) - MinBlockSizeLog2 + 1;

	// FreeBitmap holds one bit per buddy block at this order. Summary holds one
	// bit per word of FreeBitmap, set iff that word is non-zero, so Allocate can
	// skip large empty regions instead of scanning every FreeBitmap word.
	struct FOrderBitmap
	{
		TArray<uint64> FreeBitmap;
		TArray<uint64> Summary;

		void Init(int32 BlockCount);
		int32 FindFirstSet() const;
		bool TestBit(int32 BitIndex) const;
		void SetBit(int32 BitIndex);
		void ClearBit(int32 BitIndex);
	};

	uint64 Base = 0;
	uint64 AllocatedBytes = 0;
	FOrderBitmap OrderBitmaps[OrderCount];

public:
	void SetBase(uint64 InBase);
	uint64 Allocate(uint64 Size);
	void Free(uint64 Address, uint64 Size);

	uint64 GetAllocatedBytes() const
	{
		return AllocatedBytes;
	}
};

struct SRemoteHeapLineData
{
	uint8 Data[RemoteHeapLineSize] = {};
	uint64 Address = 0;
};

struct SRemoteHeapLineEntry : SRemoteHeapLineData
{
	ERemoteHeapLineState State = ERemoteHeapLineState::Exclusive;
};

struct FRemoteHeapSpeculativeLine
{
	static constexpr int32 NumMaskWords = (RemoteHeapLineSize + 63) / 64;

	uint64 Address = 0;
	TArray<uint8> Data;
	uint64 WrittenMask[NumMaskWords] = {};

	// Sets the bits in WrittenMask covering bytes [Offset, Offset+Count). Count > 0.
	void MarkBytesWritten(uint64 Offset, uint64 Count);

	// Returns true iff every bit covering bytes [Offset, Offset+Count) is set. Count > 0.
	bool TestAllBytesWritten(uint64 Offset, uint64 Count) const;
};

class FRemoteHeapRequest
{
public:
	FRemoteTransactionId RequestId;
	FRemoteWorkPriority Priority;

	TMap<uint64, ERemoteHeapLineState> RequestedLines;

	// Exclusive heap lines copied here for mutation. Also receives Shared lines
	// promoted speculatively (in which case bHasSpeculativeWrites is set).
	TMap<uint64, SRemoteHeapLineData> LocalMutatedLines;

	// Lines written speculatively because we did not have Exclusive and don't
	// have any of the line data. Reads of bytes not set in WrittenMask abort.
	TMap<uint64, FRemoteHeapSpeculativeLine> LocalSpeculativeMutatedLines;

	bool bHasSpeculativeWrites = false;

	// Cached pointers for the most recently looked-up line
	// CachedLineAddress == 0 means the cache is empty.
	uint64 CachedLineAddress = 0;
	SRemoteHeapLineData* CachedMutatedLine = nullptr;
	FRemoteHeapSpeculativeLine* CachedSpeculativeLine = nullptr;
	SRemoteHeapLineEntry* CachedHeapLineEntry = nullptr;

	void InvalidateLineLookupCache()
	{
		CachedLineAddress = 0;
		CachedMutatedLine = nullptr;
		CachedSpeculativeLine = nullptr;
		CachedHeapLineEntry = nullptr;
	}
};

struct FRemoteHeapOutgoingLineRequest
{
	FRemoteWorkPriority ReadPriority;
	FRemoteWorkPriority WritePriority;

	bool IsEmpty() const
	{
		return !ReadPriority.IsValid() && !WritePriority.IsValid();
	}

	bool operator==(const FRemoteHeapOutgoingLineRequest& Other) const
	{
		return ReadPriority == Other.ReadPriority && WritePriority == Other.WritePriority;
	}

	bool operator!=(const FRemoteHeapOutgoingLineRequest& Other) const
	{
		return !(*this == Other);
	}
};

struct FRemoteHeapAllocatorLineEntry
{
	uint8 Data[RemoteHeapLineSize] = {};

	uint64 AllocationBase = 0;
	uint64 AllocationSize = 0;

	FRemoteServerId ExclusiveOwner;
	TSet<FRemoteServerId> SharedHolders;

	TSet<FRemoteServerId> PendingEvictionAcks;

	TMap<FRemoteServerId, FRemoteHeapOutgoingLineRequest> PendingRequests;

	bool bDeallocating = false;
};

class FRemoteHeap : public FRemoteSubsystem<FRemoteHeap, FRemoteHeapRequest>
{
	using FRemoteSubsystem::FRemoteSubsystem;

	FRemoteHeapBuddyAllocator BuddyAllocator;

	// lines this server currently holds (Shared or Exclusive).
	TMap<uint64, SRemoteHeapLineEntry> HeapLines;

	// Directory for lines this server allocated.
	TMap<uint64, FRemoteHeapAllocatorLineEntry> AllocatorLines;

	TMap<uint64, FRemoteHeapOutgoingLineRequest> LastSentLineRequest;

	SRemoteHeapLineEntry* FindHeapLine(uint64 Address);
	const SRemoteHeapLineEntry* FindHeapLine(uint64 Address) const;

	SRemoteHeapLineEntry* AddHeapLine(uint64 Address);
	void RemoveHeapLine(uint64 Address);

	void LookupLineWithCache(uint64 LineAddress);

public:
	static void CreateInstance(class FRemoteExecutor* Executor, FRemoteServerId LocalServerId);
	static uint64 GetRemoteHeapBaseAddressForServerId(FRemoteServerId ServerId);

	const TMap<uint64, SRemoteHeapLineEntry>& GetHeapLinesForTesting() const
	{
		return HeapLines;
	}
	const TMap<uint64, FRemoteHeapAllocatorLineEntry>& GetAllocatorLinesForTesting() const
	{
		return AllocatorLines;
	}
	uint64 GetAllocatedBytesForTesting() const
	{
		return BuddyAllocator.GetAllocatedBytes();
	}
	int32 GetTrackedLineCountForTesting() const
	{
		return AllocatorLines.Num() + HeapLines.Num();
	}

	const TCHAR* NameForDebug() final
	{
		return TEXT("RemoteHeap");
	}
	void BeginRequest() final;
	void TickSubsystem() final;
	void TickRequest() final;
	void TickRequestPreCommit() final;
	void TickAbortedRequest() final;
	bool AreDependenciesSatisfied() const final;
	void EndRequest(bool bTransactionCommitted) final;

	void BeginMultiServerCommit(TArray<FRemoteServerId>& OutMultiServerCommitRemoteServers) final;
	void ExecuteMultiServerCommit() final;
	void AbortMultiServerCommit() final;
	void CommitMultiServerCommit() final;

	// Inbound protocol handlers, dispatched from the transport layer.
	void OnRequestLine(uint64 Address, FRemoteWorkPriority ReadPriority, FRemoteWorkPriority WritePriority, FRemoteServerId Sender);
	void OnEvictLine(uint64 Address, bool bForDeallocation);
	void OnEvictAckShared(uint64 Address, FRemoteServerId Sender);
	void OnEvictAckExclusive(uint64 Address, TConstArrayView<uint8> Data, FRemoteServerId Sender);
	void OnEvictAckDeallocated(uint64 Address, FRemoteServerId Sender);
	void OnGrantLine(uint64 Address, TConstArrayView<uint8> Data, ERemoteHeapLineState Access);
	void OnDeallocate(uint64 AllocationBase);
	void OnLineDeallocated(uint64 Address);

	void ExtractHeapRangeReadonly(uint64 StartAddress, uint64 Size, void* DstData, bool bWillWriteHint);
	void InsertHeapRangeMutable(uint64 StartAddress, uint64 Size, const void* SrcData);

	uint8 RemoteHeapRead1(uint64 Addr, bool bWillWriteHint);
	void RemoteHeapWrite1(uint64 Addr, uint8 Value);

	uint16 RemoteHeapRead2(uint64 Addr, bool bWillWriteHint);
	void RemoteHeapWrite2(uint64 Addr, uint16 Value);

	uint32 RemoteHeapRead4(uint64 Addr, bool bWillWriteHint);
	void RemoteHeapWrite4(uint64 Addr, uint32 Value);

	uint64 RemoteHeapRead8(uint64 Addr, bool bWillWriteHint);
	void RemoteHeapWrite8(uint64 Addr, uint64 Value);

	void RemoteHeapRead(void* DestPointer, uint64 Size, uint64 SourceAddress, bool bWillWriteHint);
	void RemoteHeapWrite(uint64 DestAddress, uint64 Size, const void* SourcePointer);

	void* RemoteHeapAllocate(uint64 Size);
	void RemoteHeapDeallocate(void* Ptr);
};

void RemoteHeapOnRequestLine(uint64 Address, FRemoteWorkPriority ReadPriority, FRemoteWorkPriority WritePriority, FRemoteServerId Sender);
void RemoteHeapOnEvictLine(uint64 Address, bool bForDeallocation);
void RemoteHeapOnEvictAckShared(uint64 Address, FRemoteServerId Sender);
void RemoteHeapOnEvictAckExclusive(uint64 Address, TConstArrayView<uint8> Data, FRemoteServerId Sender);
void RemoteHeapOnEvictAckDeallocated(uint64 Address, FRemoteServerId Sender);
void RemoteHeapOnGrantLine(uint64 Address, TConstArrayView<uint8> Data, ERemoteHeapLineState Access);
void RemoteHeapOnDeallocate(uint64 AllocationBase);
void RemoteHeapOnLineDeallocated(uint64 Address);

} // namespace UE

inline const TCHAR* LexToString(UE::ERemoteHeapLineState State)
{
	switch (State)
	{
	case UE::ERemoteHeapLineState::Exclusive: return TEXT("Exclusive");
	case UE::ERemoteHeapLineState::Shared:    return TEXT("Shared");
	default:                                  return TEXT("Unknown");
	}
}

// ERemoteHeapCoverageFlow is declared at global scope (outside namespace UE) so that
// UHT can generate reflection data for it via UENUM(). The enum is always present;
// only the mutable FRemoteHeapCoverage tracking struct is compiled out in non-test builds.
UENUM()
enum class ERemoteHeapCoverageFlow : uint32
{
	// Scheduler
	Scheduler_GrantExclusive_ToRemote           UMETA(DisplayName="Scheduler: grant Exclusive to remote from OwnedHere"),
	Scheduler_GrantShared_ToRemote              UMETA(DisplayName="Scheduler: grant Shared to remote from OwnedHere"),
	Scheduler_SelfGrantExclusive                UMETA(DisplayName="Scheduler: self-grant Exclusive (no wire message)"),
	Scheduler_SelfGrantShared                   UMETA(DisplayName="Scheduler: self-grant Shared (no wire message)"),
	Scheduler_EvictForRegrant                   UMETA(DisplayName="Scheduler: evict current holder(s) to regrant"),
	Scheduler_WaitingForEvictionAcks            UMETA(DisplayName="Scheduler: skip line while evictions outstanding"),

	// TickRequest (requester side)
	TickRequest_SendRequestLine                 UMETA(DisplayName="TickRequest: request changed -> send RequestLine"),
	TickRequest_NoChange                        UMETA(DisplayName="TickRequest: request unchanged -> no send"),

	// Inbound (allocator-side)
	OnRequestLine_New                           UMETA(DisplayName="OnRequestLine: new entry created"),
	OnRequestLine_Update                        UMETA(DisplayName="OnRequestLine: existing entry updated"),
	OnRequestLine_Clear                         UMETA(DisplayName="OnRequestLine: both priorities Invalid -> removed"),
	OnEvictAck_AllAcksDrained                   UMETA(DisplayName="OnEvictAck: last pending eviction ack landed"),

	// Inbound (holder-side)
	OnEvictLine_DropShared                      UMETA(DisplayName="OnEvictLine: dropped Shared local copy"),
	OnEvictLine_DropExclusive                   UMETA(DisplayName="OnEvictLine: dropped Exclusive local copy"),
	OnEvictLine_DropDeallocate                  UMETA(DisplayName="OnEvictLine: dropped local copy (deallocate)"),
	OnGrantLine_Installed                       UMETA(DisplayName="OnGrantLine: line installed into HeapLines"),

	// Deallocation flow
	OnDeallocate_StartedDrain                   UMETA(DisplayName="OnDeallocate: drain started"),
	TryFinishDeallocation_LineRemoved           UMETA(DisplayName="TryFinishDeallocation: single line cleared"),
	TryFinishDeallocation_AllocationFreed       UMETA(DisplayName="TryFinishDeallocation: BuddyAllocator.Free()"),

	OnLineDeallocated                           UMETA(DisplayName="OnLineDeallocated: receiver-side cleanup"),

	Count                                       UMETA(Hidden)
};

namespace UE
{

#if WITH_DEV_AUTOMATION_TESTS

struct FRemoteHeapCoverage
{
	// Clears coverage. Call at the start of each test.
	COREUOBJECT_API static void Reset();

	// Records that a flow was reached.
	COREUOBJECT_API static void RecordFlow(ERemoteHeapCoverageFlow Flow);

	// Returns the coverage bitfield (since last Reset).
	COREUOBJECT_API static uint64 GetCoveredFlows();

	// Returns true if the given flow was hit since the last Reset.
	COREUOBJECT_API static bool IsFlowCovered(ERemoteHeapCoverageFlow Flow);

	// Returns a mask with a bit set for every defined flow (i.e. full coverage).
	COREUOBJECT_API static uint64 GetFullCoverageMask();
};

#endif // WITH_DEV_AUTOMATION_TESTS

struct FRemoteHeapAllocator
{
	using SizeType = int32;

	enum { NeedsElementType = false };
	enum { RequireRangeCheck = true };

	template <typename ElementType>
	struct AllocatorAlignment
	{
		static constexpr size_t Value = RemoteHeapLineSize;
	};

	template<int32 ElementSize>
	using ElementAllocator = FRemoteHeapAllocator;

	COREUOBJECT_API static void* Allocate(uint32 Size);
	COREUOBJECT_API static void Deallocate(void* Pointer);

	struct ForAnyElementType
	{
		COREUOBJECT_API ~ForAnyElementType();

		void* GetAllocation() const
		{
			return Allocation;
		}

		SizeType GetInitialCapacity() const
		{
			return 0;
		}

		SizeType CalculateSlackReserve(SizeType NewMax, SizeType NumBytesPerElement) const
		{
			return DefaultCalculateSlackReserve(NewMax, NumBytesPerElement, false);
		}

		SizeType CalculateSlackShrink(SizeType NewMax, SizeType CurrentMax, SizeType NumBytesPerElement) const
		{
			return DefaultCalculateSlackShrink(NewMax, CurrentMax, NumBytesPerElement, false);
		}

		SizeType CalculateSlackGrow(SizeType NewMax, SizeType CurrentMax, SizeType NumBytesPerElement) const
		{
			return DefaultCalculateSlackGrow(NewMax, CurrentMax, NumBytesPerElement, false);
		}

		SizeType GetAllocatedSize(SizeType CurrentMax, SizeType NumBytesPerElement) const
		{
			return CurrentMax * NumBytesPerElement;
		}

		bool HasAllocation() const
		{
			return Allocation != nullptr;
		}

		COREUOBJECT_API void ResizeAllocation(SizeType CurrentNum, SizeType NewMax, SizeType NumBytesPerElement);

	private:
		void* Allocation = nullptr;
	};

	template<typename ElementType>
	struct ForElementType : public ForAnyElementType
	{
		ElementType* GetAllocation() const
		{
			return (ElementType*)ForAnyElementType::GetAllocation();
		}
	};
};

} // namespace UE
