// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_TESTS

#include "Algo/ParallelSort.h"
#include "Algo/Sort.h"
#include "Containers/Array.h"
#include "Math/RandomStream.h"
#include "Tests/TestHarnessAdapter.h"

namespace UE::AlgoTest
{
	static TArray<int32> MakePseudoRandomInts(int32 Count, int32 Seed)
	{
		FRandomStream Rng(Seed);
		TArray<int32> Out;
		Out.Reserve(Count);
		for (int32 i = 0; i < Count; ++i)
		{
			Out.Add(Rng.RandRange(-1000000, 1000000));
		}
		return Out;
	}
}

TEST_CASE_NAMED(FAlgoParallelDeterministicSortTest, "System::Core::Algo::ParallelDeterministicSort", "[ApplicationContextMask][EngineFilter]")
{
	// Empty range.
	{
		TArray<int32> A;
		Algo::ParallelDeterministicSort(A);
		CHECK(A.Num() == 0);
	}

	// Single element.
	{
		TArray<int32> A{ 42 };
		Algo::ParallelDeterministicSort(A);
		CHECK(A == TArray<int32>{ 42 });
	}

	// Small in-order range.
	{
		TArray<int32> A{ 1, 2, 3, 4, 5 };
		Algo::ParallelDeterministicSort(A);
		CHECK(A == TArray<int32>{ 1, 2, 3, 4, 5 });
	}

	// Small reversed range.
	{
		TArray<int32> A{ 5, 4, 3, 2, 1 };
		Algo::ParallelDeterministicSort(A);
		CHECK(A == TArray<int32>{ 1, 2, 3, 4, 5 });
	}

	// Sub-MinChunkSize range -- exercises the single-chunk serial path.
	{
		TArray<int32> A = UE::AlgoTest::MakePseudoRandomInts(1024, /*Seed*/ 1);
		TArray<int32> Expected = A;
		Algo::Sort(Expected);
		Algo::ParallelDeterministicSort(A);
		CHECK_MESSAGE(TEXT("Single-chunk parallel sort must match Algo::Sort"), A == Expected);
	}

	// Large range across many chunks.
	{
		TArray<int32> A = UE::AlgoTest::MakePseudoRandomInts(200000, /*Seed*/ 7);
		TArray<int32> Expected = A;
		Algo::Sort(Expected);
		Algo::ParallelDeterministicSort(A);
		CHECK_MESSAGE(TEXT("Multi-chunk parallel sort must match Algo::Sort"), A == Expected);
	}

	// Custom predicate (descending).
	{
		TArray<int32> A = UE::AlgoTest::MakePseudoRandomInts(50000, /*Seed*/ 13);
		TArray<int32> Expected = A;
		Algo::Sort(Expected, [](int32 X, int32 Y) { return X > Y; });
		Algo::ParallelDeterministicSort(A, [](int32 X, int32 Y) { return X > Y; });
		CHECK_MESSAGE(TEXT("Descending parallel sort must match Algo::Sort with same predicate"), A == Expected);
	}

	// Determinism: two runs over identical inputs produce byte-identical outputs.
	{
		TArray<int32> A = UE::AlgoTest::MakePseudoRandomInts(100000, /*Seed*/ 99);
		TArray<int32> B = A;
		Algo::ParallelDeterministicSort(A);
		Algo::ParallelDeterministicSort(B);
		CHECK_MESSAGE(TEXT("ParallelDeterministicSort must be run-to-run reproducible"), A == B);
	}
}

#endif // WITH_TESTS
