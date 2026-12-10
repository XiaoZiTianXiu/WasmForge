// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "TestHarness.h"

#include "HAL/Thread.h"
#include "UAFTestVars.h"
#include "Variables/AnimNextVariableReference.h"

#include <atomic>
#include <catch2/catch_test_macros.hpp>

namespace UE::UAF::Tests
{

namespace
{
	// Only the first resolve of a reference fills the cached field path, so every round needs a
	// fresh reference. Many rounds widen the chance of an unlucky interleaving.
	constexpr int32 NumColdResolveRounds = 200;

	// A warm cache is one state, so extra rounds retest it. Spawning the threads dominates the
	// cost, so a few rounds is the whole of the coverage.
	constexpr int32 NumWarmResolveRounds = 4;

	int32 GetRaceThreadCount()
	{
		return FMath::Clamp(FPlatformMisc::NumberOfCoresIncludingHyperthreads(), 4, 16);
	}

	// Spins until every worker reaches the barrier, then releases them together.
	void RunResolveRace(
		const FAnimNextVariableReference& InReference,
		const FProperty*                  InExpectedProperty,
		int32                             InNumThreads,
		std::atomic<int32>&               OutMismatchCount)
	{
		std::atomic<int32> ReadyCount{ 0 };
		std::atomic<bool>  bStart{ false };

		TArray<FThread> Threads;
		Threads.Reserve(InNumThreads);

		for (int32 ThreadIndex = 0; ThreadIndex < InNumThreads; ++ThreadIndex)
		{
			Threads.Emplace(
				TEXT("UAFResolvePropertyRace"),
				[&InReference, InExpectedProperty, &ReadyCount, &bStart, &OutMismatchCount]()
				{
					ReadyCount.fetch_add(1, std::memory_order_release);
					while (!bStart.load(std::memory_order_acquire))
					{
						FPlatformProcess::Sleep(0.0f);
					}

					if (InReference.ResolveProperty() != InExpectedProperty)
					{
						OutMismatchCount.fetch_add(1, std::memory_order_relaxed);
					}
				});
		}

		while (ReadyCount.load(std::memory_order_acquire) < InNumThreads)
		{
			FPlatformProcess::Sleep(0.0f);
		}
		bStart.store(true, std::memory_order_release);

		for (FThread& Thread : Threads)
		{
			Thread.Join();
		}
	}

	const FProperty* FindTestProperty(FName InPropertyName)
	{
		const UScriptStruct* TestStruct = FUAFTestVars::StaticStruct();
		REQUIRE(TestStruct != nullptr);

		const FProperty* Property = TestStruct->FindPropertyByName(InPropertyName);
		REQUIRE(Property != nullptr);
		return Property;
	}
}

// A StateTree asset holds one condition node struct, and every character reads it. Module tick
// functions run on worker threads, so many threads reach the same cold property cache on the
// first frame. Before the fix this corrupted the TArray inside the cached field path and
// crashed. See UE-393300.
TEST_CASE("FAnimNextVariableReference::ResolveProperty::ParallelFirstResolve", "[UAF][unit][MustPass]")
{
	if (!FPlatformProcess::SupportsMultithreading())
	{
		SKIP("Test needs multithreading to race the property cache.");
	}

	const UScriptStruct* TestStruct = FUAFTestVars::StaticStruct();
	const FProperty* ExpectedProperty = FindTestProperty(GET_MEMBER_NAME_CHECKED(FUAFTestVars, VectorVar));
	const int32 NumThreads = GetRaceThreadCount();

	for (int32 Round = 0; Round < NumColdResolveRounds; ++Round)
	{
		// A cold reference. Every worker below races to fill its property cache.
		const FAnimNextVariableReference Reference =
			FAnimNextVariableReference::FromProperty(ExpectedProperty, TestStruct);

		std::atomic<int32> MismatchCount{ 0 };
		RunResolveRace(Reference, ExpectedProperty, NumThreads, MismatchCount);

		REQUIRE(MismatchCount.load(std::memory_order_relaxed) == 0);
	}
}

// Once the cache is warm the read path must stay read-only, so parallel readers keep seeing the
// same property.
TEST_CASE("FAnimNextVariableReference::ResolveProperty::ParallelWarmResolve", "[UAF][unit][MustPass]")
{
	if (!FPlatformProcess::SupportsMultithreading())
	{
		SKIP("Test needs multithreading to race the property cache.");
	}

	const UScriptStruct* TestStruct = FUAFTestVars::StaticStruct();
	const FProperty* ExpectedProperty = FindTestProperty(GET_MEMBER_NAME_CHECKED(FUAFTestVars, VectorVar));

	const FAnimNextVariableReference Reference =
		FAnimNextVariableReference::FromProperty(ExpectedProperty, TestStruct);

	// Warm the cache on this thread first.
	REQUIRE(Reference.ResolveProperty() == ExpectedProperty);

	const int32 NumThreads = GetRaceThreadCount();

	for (int32 Round = 0; Round < NumWarmResolveRounds; ++Round)
	{
		std::atomic<int32> MismatchCount{ 0 };
		RunResolveRace(Reference, ExpectedProperty, NumThreads, MismatchCount);

		REQUIRE(MismatchCount.load(std::memory_order_relaxed) == 0);
	}
}

} // namespace UE::UAF::Tests
