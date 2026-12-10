// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "CQTest.h"

#include "RenderingThread.h"
#include "SampleConverter/TmvSharedTilePool.h"

namespace UE::TmvMedia::Tests
{
	/** A pool whose GPU buffer exists, so it hands out slots. Null if the allocation didn't happen. */
	static TSharedPtr<FTmvSharedTilePool, ESPMode::ThreadSafe> MakeReadyPool(int32 InNumSlots)
	{
		TSharedPtr<FTmvSharedTilePool, ESPMode::ThreadSafe> Pool = MakeShared<FTmvSharedTilePool, ESPMode::ThreadSafe>(
			FTmvSharedTilePool::FKey{ /*PerTileBytes*/ 256, /*NumPlanes*/ 1 }, InNumSlots);
		Pool->BeginInitialAllocation();
		FlushRenderingCommands();
		return Pool->IsReady() ? Pool : nullptr;
	}

	/** The slots of a list, from its most recently used end. */
	static TArray<int32> WalkList(const FTmvSharedTilePool::FDebugSnapshot& InSnapshot, int32 InHead)
	{
		TArray<int32> SlotIndices;
		for (int32 SlotIndex = InHead; InSnapshot.Slots.IsValidIndex(SlotIndex) && SlotIndices.Num() <= InSnapshot.Slots.Num(); SlotIndex = InSnapshot.Slots[SlotIndex].NextInList)
		{
			SlotIndices.Add(SlotIndex);
		}
		return SlotIndices;
	}
}

TEST_CLASS_WITH_FLAGS(FTmvSharedTilePoolTests, "System.Plugins.TmvMedia.SharedTilePool",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter | EAutomationTestFlags::NonNullRHI)
{
	/** The debug snapshot reports each slot's owner, tile and list, and both lists in most recently used order. */
	TEST_METHOD(DebugSnapshotMatchesSlotAssignment)
	{
		using namespace UE::TmvMedia::Tests;
		using EDebugSlotList = FTmvSharedTilePool::EDebugSlotList;

		TSharedPtr<FTmvSharedTilePool, ESPMode::ThreadSafe> Pool = MakeReadyPool(4);
		ASSERT_THAT(IsNotNull(Pool.Get()));
		if (!Pool)
		{
			return;
		}

		const FTmvSharedTilePool::FOwnerHandle OwnerA = Pool->RegisterOwner();
		const FTmvSharedTilePool::FOwnerHandle OwnerB = Pool->RegisterOwner();
		const int32 SlotA0 = Pool->AllocateSlot(OwnerA, FIntPoint(0, 0));
		const int32 SlotA1 = Pool->AllocateSlot(OwnerA, FIntPoint(1, 0));
		const int32 SlotB0 = Pool->AllocateSlot(OwnerB, FIntPoint(0, 0));
		ASSERT_THAT(IsTrue(SlotA0 != INDEX_NONE && SlotA1 != INDEX_NONE && SlotB0 != INDEX_NONE));
		if (SlotA0 == INDEX_NONE || SlotA1 == INDEX_NONE || SlotB0 == INDEX_NONE)
		{
			return;
		}

		// Only (0, 0) stays visible to A, so its (1, 0) becomes evictable.
		Pool->SetOwnerVisibility(OwnerA, { FIntPoint(0, 0) });

		FTmvSharedTilePool::FDebugSnapshot Snapshot;
		Pool->CopyDebugSnapshot(Snapshot);

		ASSERT_THAT(AreEqual(static_cast<uint64>(reinterpret_cast<UPTRINT>(Pool.Get())), Snapshot.PoolId));
		ASSERT_THAT(AreEqual(4, Snapshot.Slots.Num()));
		ASSERT_THAT(AreEqual(256, Snapshot.SlotBytes));
		ASSERT_THAT(AreEqual(2, Snapshot.NumOwners));

		ASSERT_THAT(AreEqual(OwnerA.OwnerId, Snapshot.Slots[SlotA1].OwnerId));
		ASSERT_THAT(AreEqual(FIntPoint(1, 0), Snapshot.Slots[SlotA1].Tile));
		ASSERT_THAT(AreEqual(OwnerB.OwnerId, Snapshot.Slots[SlotB0].OwnerId));

		ASSERT_THAT(IsTrue(Snapshot.Slots[SlotA0].List == EDebugSlotList::Visible));
		ASSERT_THAT(IsTrue(Snapshot.Slots[SlotB0].List == EDebugSlotList::Visible));
		ASSERT_THAT(IsTrue(Snapshot.Slots[SlotA1].List == EDebugSlotList::Evictable));

		// B's slot was allocated last. A slot that stays visible keeps its place.
		const TArray<int32> VisibleList = WalkList(Snapshot, Snapshot.VisibleListHead);
		ASSERT_THAT(AreEqual(2, VisibleList.Num()));
		if (VisibleList.Num() == 2)
		{
			ASSERT_THAT(AreEqual(SlotB0, VisibleList[0]));
			ASSERT_THAT(AreEqual(SlotA0, VisibleList[1]));
		}
		const TArray<int32> EvictableList = WalkList(Snapshot, Snapshot.EvictableListHead);
		ASSERT_THAT(AreEqual(1, EvictableList.Num()));
		if (EvictableList.Num() == 1)
		{
			ASSERT_THAT(AreEqual(SlotA1, EvictableList[0]));
		}

		// A released owner's slots are free in the next snapshot.
		Pool->UnregisterOwner(OwnerB);
		Pool->CopyDebugSnapshot(Snapshot);
		ASSERT_THAT(AreEqual(1, Snapshot.NumOwners));
		ASSERT_THAT(IsTrue(Snapshot.Slots[SlotB0].List == EDebugSlotList::Free));
		ASSERT_THAT(AreEqual(1, WalkList(Snapshot, Snapshot.VisibleListHead).Num()));

		Pool->UnregisterOwner(OwnerA);
	}

	/**
	 * Every tile that gets no slot asks the pool to grow again. A pool at the 4 GB RHI limit refuses each time and
	 * logs the Error once.
	 */
	TEST_METHOD(GrowPastRhiLimitLogsOnce)
	{
		// Two 1 GB slots: doubling them reaches 4 GB. No GPU buffer is allocated, the grow fails before that.
		TSharedPtr<FTmvSharedTilePool, ESPMode::ThreadSafe> Pool = MakeShared<FTmvSharedTilePool, ESPMode::ThreadSafe>(
			FTmvSharedTilePool::FKey{ /*PerTileBytes*/ 1 << 30, /*NumPlanes*/ 1 }, 2);

		TestRunner->AddExpectedErrorPlain(TEXT("exceeds 4 GB RHI limit"), EAutomationExpectedErrorFlags::Contains, 1);
		for (int32 Attempt = 0; Attempt < 3; ++Attempt)
		{
			ASSERT_THAT(IsFalse(Pool->EnsureCapacityFor(3)));
		}
		ASSERT_THAT(AreEqual(2, Pool->GetCapacity()));
	}
};

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
