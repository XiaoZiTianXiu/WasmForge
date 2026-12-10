// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TestHarness.h"

#include "AnimNextPool.h"
#include "Containers/Array.h"
#include "Templates/UnrealTemplate.h"

#include <catch2/catch_test_macros.hpp>
#include <initializer_list>

namespace UE::UAF::Tests
{

namespace Private
{

struct FPoolValue
{
	explicit FPoolValue(uint32 InValue)
		: Value(InValue)
	{
	}

	uint32 Value = 0;
};

// Emplaces the values 0 to NumEntries - 1, so each value matches its entry index, then releases the given indices in order.
// Releasing the last entry pops it, so release a trailing entry before the last one to keep it as a free slot.
TPool<FPoolValue> MakePool(uint32 NumEntries, std::initializer_list<uint32> ReleasedIndices = {})
{
	TPool<FPoolValue> Pool;
	TArray<TPoolHandle<FPoolValue>> Handles;
	for (uint32 Value = 0; Value < NumEntries; ++Value)
	{
		Handles.Add(Pool.Emplace(Value));
	}
	for (uint32 Index : ReleasedIndices)
	{
		Pool.Release(Handles[Index]);
	}
	return Pool;
}

// Stops with a failure instead of reading out of bounds or looping forever.
template<typename IteratorType>
TArray<uint32> CollectValues(IteratorType It, const IteratorType& End)
{
	constexpr int32 MaxSteps = 64;
	TArray<uint32> Values;
	for (; It != End; ++It)
	{
		if (!It)
		{
			FAIL_CHECK("The iterator left the pool before it reached the end iterator.");
			break;
		}
		if (Values.Num() >= MaxSteps)
		{
			FAIL_CHECK("The iterator did not reach the end iterator.");
			break;
		}
		Values.Add(It->Value);
	}
	return Values;
}

template<typename PoolType>
TArray<uint32> CollectForward(PoolType& Pool)
{
	return CollectValues(Pool.begin(), Pool.end());
}

template<typename PoolType>
TArray<uint32> CollectReverse(PoolType& Pool)
{
	return CollectValues(Pool.rbegin(), Pool.rend());
}

} // namespace Private

TEST_CASE("TPool.ForwardIteration.EmptyPoolVisitsNothing", "[UAF][unit][MustPass]")
{
	TPool<Private::FPoolValue> Pool;

	CHECK(Private::CollectForward(Pool).IsEmpty());
	CHECK(Private::CollectForward(AsConst(Pool)).IsEmpty());
}

TEST_CASE("TPool.ForwardIteration.VisitsAllLiveEntries", "[UAF][unit][MustPass]")
{
	TPool<Private::FPoolValue> Pool = Private::MakePool(5);
	const TArray<uint32> Expected = { 0, 1, 2, 3, 4 };

	CHECK(Private::CollectForward(Pool) == Expected);
	CHECK(Private::CollectForward(AsConst(Pool)) == Expected);
}

TEST_CASE("TPool.ForwardIteration.SkipsFreedEntries", "[UAF][unit][MustPass]")
{
	// Frees index 0, 4 and 8, and pops index 9.
	TPool<Private::FPoolValue> Pool = Private::MakePool(10, { 0, 4, 8, 9 });
	REQUIRE(Pool.Num() == 6);
	const TArray<uint32> Expected = { 1, 2, 3, 5, 6, 7 };

	CHECK(Private::CollectForward(Pool) == Expected);
	CHECK(Private::CollectForward(AsConst(Pool)) == Expected);
}

TEST_CASE("TPool.ForwardIteration.AllFreedPoolVisitsNothing", "[UAF][unit][MustPass]")
{
	// Frees index 0 and 1, and pops index 2.
	TPool<Private::FPoolValue> Pool = Private::MakePool(3, { 0, 1, 2 });
	REQUIRE(Pool.Num() == 0);

	CHECK(Private::CollectForward(Pool).IsEmpty());
	CHECK(Private::CollectForward(AsConst(Pool)).IsEmpty());
}

TEST_CASE("TPool.ReverseIteration.EmptyPoolVisitsNothing", "[UAF][unit][MustPass]")
{
	TPool<Private::FPoolValue> Pool;

	CHECK(Private::CollectReverse(Pool).IsEmpty());
	CHECK(Private::CollectReverse(AsConst(Pool)).IsEmpty());
}

TEST_CASE("TPool.ReverseIteration.VisitsAllLiveEntries", "[UAF][unit][MustPass]")
{
	TPool<Private::FPoolValue> Pool = Private::MakePool(5);
	const TArray<uint32> Expected = { 4, 3, 2, 1, 0 };

	CHECK(Private::CollectReverse(Pool) == Expected);
	CHECK(Private::CollectReverse(AsConst(Pool)) == Expected);
}

TEST_CASE("TPool.ReverseIteration.SkipsFreedEntries", "[UAF][unit][MustPass]")
{
	// Frees index 0, 4 and 8, and pops index 9.
	TPool<Private::FPoolValue> Pool = Private::MakePool(10, { 0, 4, 8, 9 });
	REQUIRE(Pool.Num() == 6);
	const TArray<uint32> Expected = { 7, 6, 5, 3, 2, 1 };

	CHECK(Private::CollectReverse(Pool) == Expected);
	CHECK(Private::CollectReverse(AsConst(Pool)) == Expected);
}

TEST_CASE("TPool.ReverseIteration.AllFreedPoolVisitsNothing", "[UAF][unit][MustPass]")
{
	// Frees index 0 and 1, and pops index 2.
	TPool<Private::FPoolValue> Pool = Private::MakePool(3, { 0, 1, 2 });
	REQUIRE(Pool.Num() == 0);

	CHECK(Private::CollectReverse(Pool).IsEmpty());
	CHECK(Private::CollectReverse(AsConst(Pool)).IsEmpty());
}

} // namespace UE::UAF::Tests
