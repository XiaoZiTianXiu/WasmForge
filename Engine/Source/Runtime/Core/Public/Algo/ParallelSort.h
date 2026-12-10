// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Algo/Sort.h"
#include "Async/ParallelFor.h"
#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "HAL/PlatformMisc.h"
#include "Math/UnrealMathUtility.h"
#include "Templates/Less.h"
#include "Templates/UnrealTemplate.h"

namespace AlgoImpl
{
	template <typename ElementType, typename PredicateType>
	void ParallelDeterministicSortInternal(ElementType* InOut, int32 N, PredicateType Predicate)
	{
		if (N < 2)
		{
			return;
		}

		// Chunk count is a pure function of N (not worker count) so the partitioning -- and
		// therefore the merge-tree shape and final byte order -- is identical across machines
		// with different CPU core counts. Workers still scale with cores; only the work
		// breakdown is fixed.
		constexpr int32 DeterministicChunkSize = 4096;
		const int32 ChunkCount = FMath::Max(1, (N + DeterministicChunkSize - 1) / DeterministicChunkSize);
		const int32 ChunkSize  = (N + ChunkCount - 1) / ChunkCount;

		// Phase 1: each worker sorts its disjoint chunk in place.
		ParallelFor(ChunkCount, [InOut, N, ChunkSize, &Predicate](int32 ChunkIdx)
		{
			const int32 Begin = ChunkIdx * ChunkSize;
			const int32 End   = FMath::Min(Begin + ChunkSize, N);
			if (End > Begin)
			{
				Algo::Sort(MakeArrayView(InOut + Begin, End - Begin), Predicate);
			}
		});

		if (ChunkCount == 1)
		{
			return;
		}

		// Phase 2: pairwise merge through a ping-pong scratch buffer. Each merge writes to
		// a disjoint range of Dst, so workers can run in parallel without races. After every
		// pass we swap Src/Dst so the previous pass's output becomes the next pass's input.
		//
		// Scratch is allocated uninitialized (cheap for trivial ElementTypes); the first
		// pass therefore writes into raw storage and must construct via placement-new.
		// Move-ASSIGNMENT into uninitialized memory is UB for any non-trivial ElementType --
		// the assignment operator would interpret indeterminate bytes as an already-owned
		// object (e.g. an FString reading garbage as an existing heap pointer). After the
		// first pass both buffers hold constructed elements, so the remaining passes (and
		// the trailing copy-back) use ordinary move-assignment.
		TArray<ElementType> Scratch;
		Scratch.SetNumUninitialized(N);

		ElementType* Src = InOut;
		ElementType* Dst = Scratch.GetData();

		// First merge pass: Dst points at Scratch's uninitialized storage -- construct.
		{
			const int32 RunLen = ChunkSize;
			const int32 PairCount = (N + 2 * RunLen - 1) / (2 * RunLen);
			ParallelFor(PairCount, [Src, Dst, N, RunLen, &Predicate](int32 PairIdx)
			{
				const int32 LeftBegin = PairIdx * 2 * RunLen;
				const int32 LeftEnd   = FMath::Min(LeftBegin + RunLen, N);
				const int32 RightEnd  = FMath::Min(LeftBegin + 2 * RunLen, N);
				int32 L = LeftBegin, R = LeftEnd, W = LeftBegin;
				while (L < LeftEnd && R < RightEnd)
				{
					// Predicate(a, b) returns true if a should precede b. To get the lower
					// element first, take Src[L] unless Src[R] strictly precedes it.
					if (Predicate(Src[R], Src[L]))
					{
						::new (&Dst[W++]) ElementType(MoveTemp(Src[R++]));
					}
					else
					{
						::new (&Dst[W++]) ElementType(MoveTemp(Src[L++]));
					}
				}
				while (L < LeftEnd)  { ::new (&Dst[W++]) ElementType(MoveTemp(Src[L++])); }
				while (R < RightEnd) { ::new (&Dst[W++]) ElementType(MoveTemp(Src[R++])); }
			});
			Swap(Src, Dst);
		}

		// Subsequent passes: both buffers hold constructed elements; assignment is safe.
		for (int32 RunLen = ChunkSize * 2; RunLen < N; RunLen *= 2)
		{
			const int32 PairCount = (N + 2 * RunLen - 1) / (2 * RunLen);
			ParallelFor(PairCount, [Src, Dst, N, RunLen, &Predicate](int32 PairIdx)
			{
				const int32 LeftBegin = PairIdx * 2 * RunLen;
				const int32 LeftEnd   = FMath::Min(LeftBegin + RunLen, N);
				const int32 RightEnd  = FMath::Min(LeftBegin + 2 * RunLen, N);
				int32 L = LeftBegin, R = LeftEnd, W = LeftBegin;
				while (L < LeftEnd && R < RightEnd)
				{
					if (Predicate(Src[R], Src[L]))
					{
						Dst[W++] = MoveTemp(Src[R++]);
					}
					else
					{
						Dst[W++] = MoveTemp(Src[L++]);
					}
				}
				while (L < LeftEnd)  { Dst[W++] = MoveTemp(Src[L++]); }
				while (R < RightEnd) { Dst[W++] = MoveTemp(Src[R++]); }
			});
			Swap(Src, Dst);
		}

		// After an even number of merge passes the result is back in InOut; after odd it's
		// in Scratch and needs a final copy-back. The choice is deterministic (depends only
		// on N and ChunkSize), so the final InOut bytes are deterministic regardless of
		// thread scheduling.
		if (Src != InOut)
		{
			for (int32 i = 0; i < N; ++i)
			{
				InOut[i] = MoveTemp(Src[i]);
			}
		}
	}
}

namespace Algo
{
	/**
	 * Sort a range in parallel with a deterministic result. The sorted output is
	 * byte-identical across runs regardless of worker-thread count or scheduling.
	 *
	 * Algorithm: split the range into one chunk per worker, sort each chunk with
	 * Algo::Sort (introsort), then perform log2(NumChunks) levels of pairwise merging
	 * through a ping-pong scratch buffer. Each phase is deterministic given its inputs;
	 * thread scheduling affects only throughput.
	 *
	 * Small ranges (below the per-chunk threshold) fall through to a single-chunk serial
	 * Algo::Sort, so overhead is bounded.
	 *
	 * The sort is unstable. If you need stable ordering for duplicate keys, encode a
	 * tiebreaker into the key (e.g. for a position hash + vertex index sort, pack as
	 * `(uint64(Hash) << 32) | uint32(Index)` and sort that uint64).
	 *
	 * Requires O(N) extra scratch memory of the element type.
	 *
	 * @param Range  The range to sort. Must satisfy the UE GetData() / GetNum() idiom
	 *               (TArray, TArrayView, raw C arrays, etc.).
	 */
	template <typename RangeType>
	void ParallelDeterministicSort(RangeType&& Range)
	{
		AlgoImpl::ParallelDeterministicSortInternal(
			GetData(Range),
			static_cast<int32>(GetNum(Range)),
			TLess<>());
	}

	/**
	 * @copydoc ParallelDeterministicSort
	 * @param Predicate  A binary predicate; returns true if the first argument should
	 *                   precede the second.
	 */
	template <typename RangeType, typename PredicateType>
	void ParallelDeterministicSort(RangeType&& Range, PredicateType Predicate)
	{
		AlgoImpl::ParallelDeterministicSortInternal(
			GetData(Range),
			static_cast<int32>(GetNum(Range)),
			MoveTemp(Predicate));
	}
}
