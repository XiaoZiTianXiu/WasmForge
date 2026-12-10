// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_LOW_LEVEL_TESTS

#include "Async/ManualResetEvent.h"
#include "Async/ParallelFor.h"
#include "Async/Fundamental/Scheduler.h"
#include "Containers/StripedSet.h"

#include "Tests/TestHarnessAdapter.h"

TEST_CASE_NAMED(FStripedSetTests, "System::Core::Containers::TStripedSet", "[Core][Containers][TStripedSet]")
{
	TStripedSet<32, int32> SetUnderTest;

	SetUnderTest.Add(5);
	SetUnderTest.Add(1);
	SetUnderTest.Add(3);
	SetUnderTest.Emplace(4);

	int32 VisitedItemsCount = 0;
	SetUnderTest.RemoveIf(
		[&VisitedItemsCount](const int32& Element)
		{
			++VisitedItemsCount;
			return Element == 1;
		}
	);

	CHECK(SetUnderTest.Num() == 3);
	CHECK(VisitedItemsCount == 4);

	CHECK(SetUnderTest.Find(5) == 5);
	CHECK(SetUnderTest.Find(1) == 0); // missing key — returns default-constructed element
	CHECK(SetUnderTest.Find(3) == 3);
	CHECK(SetUnderTest.Find(4) == 4);

	CHECK(SetUnderTest.Contains(5));
	CHECK(!SetUnderTest.Contains(1));

	// The read-only FindAndApply
	CHECK(SetUnderTest.FindAndApply(4,
		[](const int32& Value)
		{
			CHECK(Value == 4);
		}
	));

	// Missing key — apply not called, returns false.
	CHECK(!SetUnderTest.FindAndApply(999, [](const int32&) { CHECK(false); }));

	CHECK(SetUnderTest.RemoveIf(
		[](int32& Element)
		{
			return Element == 4;
		}
	));
	CHECK(!SetUnderTest.Contains(4));
	CHECK(SetUnderTest.Contains(5));

	// FindOrAdd: existing element doesn't grow the set.
	{
		const int32 SizeBefore = SetUnderTest.Num();
		CHECK(SetUnderTest.FindOrAdd(5) == 5);
		CHECK(SetUnderTest.Num() == SizeBefore);
	}

	// FindOrAdd: missing element gets inserted.
	{
		const int32 SizeBefore = SetUnderTest.Num();
		CHECK(SetUnderTest.FindOrAdd(99) == 99);
		CHECK(SetUnderTest.Contains(99));
		CHECK(SetUnderTest.Num() == SizeBefore + 1);
		CHECK(SetUnderTest.Remove(99));
	}

	// Concurrent insert: exactly one producer should succeed; every caller should see the produced element.
	{
		std::atomic<int32> ProduceCount = 0;
		std::atomic<int32> ApplyCount = 0;
		ParallelFor(10,
			[&](int32)
			{
				SetUnderTest.FindOrProduceAndApply(2000,
					[&ProduceCount]()
					{
						ProduceCount++;
						return 2000;
					},
					[&ApplyCount](const int32& Value)
					{
						CHECK(Value == 2000);
						ApplyCount++;
					}
				);
			}
		);

		CHECK(ProduceCount.load() == 1);
		CHECK(ApplyCount.load() == 10);
		CHECK(SetUnderTest.Contains(2000));
		CHECK(SetUnderTest.Remove(2000));
	}

	// Validate that only a shared lock is taken when the apply function accepts a const ref.
	{
		UE::FManualResetEvent DoneEvent;
		std::atomic<int32> ConcurrentCount = 0;
		const int32 WorkerCount = LowLevelTasks::FScheduler::Get().GetNumWorkers();
		ParallelFor(WorkerCount,
			[&SetUnderTest, &ConcurrentCount, &WorkerCount, &DoneEvent](int32)
			{
				CHECK(SetUnderTest.FindOrTryProduceAndApply(5,
					[](int32&)
					{
						CHECK(false);
						return false;
					},
					[&ConcurrentCount, &WorkerCount, &DoneEvent](const int32& FoundValue)
					{
						if (++ConcurrentCount == WorkerCount)
						{
							DoneEvent.Notify();
						}

						// Use a time limit to fail in case we end up deadlocked.
						CHECK(DoneEvent.WaitFor(UE::FMonotonicTimeSpan::FromMilliseconds(1000)));
					}
				));
			},
			EParallelForFlags::Unbalanced
		);
	}

	// FindOrTryProduceAndApply: produce returning false leaves the set untouched and skips apply.
	CHECK(!SetUnderTest.FindOrTryProduceAndApply(10,
		[](int32&)
		{
			return false;
		},
		[](const int32&)
		{
			CHECK(false);
		}
	));
	CHECK(!SetUnderTest.Contains(10));

	// Array() returns a snapshot of all elements with no duplicates.
	{
		TArray<int32> Snapshot = SetUnderTest.Array();
		CHECK(Snapshot.Num() == SetUnderTest.Num());
		Snapshot.Sort();
		for (int32 i = 1; i < Snapshot.Num(); ++i)
		{
			CHECK(Snapshot[i] != Snapshot[i - 1]);
		}
	}

	// Lifecycle helpers — just make sure they compile and reset state.
	SetUnderTest.Compact();
	SetUnderTest.Shrink();
	SetUnderTest.Reset();
	SetUnderTest.Empty();
	CHECK(SetUnderTest.Num() == 0);

	// Pointer elements
	{
		TStripedSet<32, void*> SetPointerTest;
		SetPointerTest.Add(&SetPointerTest);
		CHECK(SetPointerTest.Find(&SetPointerTest) == &SetPointerTest);

		SetPointerTest.FindOrProduceAndApply(&SetPointerTest,
			[]() -> void*
			{
				CHECK(false);
				return nullptr;
			},
			[&SetPointerTest](void* const& Value)
			{
				CHECK(Value == &SetPointerTest);
			}
		);

		CHECK(SetPointerTest.Contains(&SetPointerTest));
		CHECK(SetPointerTest.Num() == 1);
		CHECK(SetPointerTest.Remove(&SetPointerTest));
		CHECK(!SetPointerTest.Contains(&SetPointerTest));
		CHECK(SetPointerTest.Num() == 0);
	}

	// RemoveAndCopyElement
	{
		TStripedSet<8, int32> Set;
		Set.Add(42);
		Set.Add(7);

		int32 Removed = -1;
		CHECK(Set.RemoveAndCopyElement(42, Removed));
		CHECK(Removed == 42);
		CHECK(!Set.Contains(42));

		Removed = -1;
		CHECK(!Set.RemoveAndCopyElement(99, Removed));
		CHECK(Removed == -1);
	}

	// RemoveIf with key+predicate (single-key variant)
	{
		TStripedSet<8, int32> Set;
		Set.Add(1);
		Set.Add(2);
		Set.Add(3);

		CHECK(Set.RemoveIf(2, [](const int32& Value) { return Value == 2; }) == 1);
		CHECK(Set.Num() == 2);
		CHECK(!Set.Contains(2));

		CHECK(Set.RemoveIf(1, [](const int32&) { return false; }) == 0);
		CHECK(Set.Contains(1));

		CHECK(Set.RemoveIf(999, [](const int32&) { return true; }) == 0);
	}
}

#endif //WITH_LOW_LEVEL_TESTS
