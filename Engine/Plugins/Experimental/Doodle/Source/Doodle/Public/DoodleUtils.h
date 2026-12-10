// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Misc/AssertionMacros.h"
#include "Templates/UnrealTemplate.h"

namespace UE::Doodle
{

/**
 * Returns the slice of the array view with range given by the range at the specified index in the ranges array.
 * The ranges array is required to be in ascending order such that InRanges[N] <= InRanges[N+1],
 * and the range at the index N is [ InRanges[N], InRanges[N+1] ).
 *
 * For example:
 * If the ranges array is (0, 5, 9, 11), then the ranges these elements evaluate to are:
 * [0, 5), [5, 9), [9, 11), [11, Num), where Num is the number of elements in the target array view.
 *
 * @param InTargetArrayView the array view to slice
 * @param InRanges all the ranges available to slice the target array view.
 * @param InRangeIndex index in the InRanges array to get the range to slice the target array view with
 * @return the sliced array if succeeded, or an empty array view if failed
 */
template<typename T>
TArrayView<T> GetSlicedViewSafe(TArrayView<T> InTargetArrayView, TConstArrayView<int32> InRanges, int32 InRangeIndex)
{
	if (InRanges.IsValidIndex(InRangeIndex))
	{
		const int32 Start = InRanges[InRangeIndex];
		const int32 End = InRanges.IsValidIndex(InRangeIndex + 1) ? InRanges[InRangeIndex + 1] : InTargetArrayView.Num();

		if (ensure(Start >= 0 && Start <= End && End <= InTargetArrayView.Num()))
		{
			return InTargetArrayView.Slice(Start, End - Start);
		}
	}
	return {};
}

/**
 * Returns the slice of the array view holding the fixed size group of elements at the given group index.
 * The group at index N is in the range [ InGroupSize*N, InGroupSize*N + InGroupSize ).
 *
 * For example:
 * With a group size of 3, the groups evaluate to [0, 3), [3, 6), [6, 9), and so on.
 *
 * @param InTargetArrayView the array view to slice
 * @param InGroupSize number of contiguous elements that make up a single group
 * @param InGroupIndex index of the group to slice the target array view with
 * @return the sliced array if succeeded, or an empty array view if failed
 */
template<typename T>
TArrayView<T> GetGroupedViewSafe(TArrayView<T> InTargetArrayView, int32 InGroupSize, int32 InGroupIndex)
{
	const int32 Start = InGroupIndex * InGroupSize;
	if (ensure(InGroupIndex >= 0 && InGroupSize > 0 && Start + InGroupSize <= InTargetArrayView.Num()))
	{
		return InTargetArrayView.Slice(Start, InGroupSize);
	}
	return {};
}

/**
 * Removes the fixed size groups of elements at the given group indices from the array, and keeps the order of the other elements.
 * The group at index N is in the range [ InGroupSize*N, InGroupSize*N + InGroupSize ).
 * The indices must be sorted. Indices of groups the array doesn't have are skipped, and so are repeated indices.
 *
 * @param InOutArray the array to remove the groups from
 * @param InGroupSize number of contiguous elements that make up a single group
 * @param InSortedGroupIndices indices of the groups to remove, in ascending order
 */
template<typename T, typename InAllocatorType>
void RemoveGroupsSafe(TArray<T, InAllocatorType>& InOutArray, int32 InGroupSize, TConstArrayView<int32> InSortedGroupIndices)
{
	if (!ensure(InGroupSize > 0))
	{
		return;
	}

	const int32 GroupCount = InOutArray.Num() / InGroupSize;
	T* const Data = InOutArray.GetData();

	// Moves the groups in the range down to the write group
	auto MoveGroupsDown = [Data, InGroupSize](int32 InWriteGroup, int32 InReadStart, int32 InReadEnd)
		{
			if (InWriteGroup == InReadStart)
			{
				return;
			}

			for (int32 Index = InReadStart * InGroupSize; Index < InReadEnd * InGroupSize; ++Index)
			{
				Data[Index - (InReadStart - InWriteGroup) * InGroupSize] = MoveTemp(Data[Index]);
			}
		};

	// The groups before the first removed group stay where they are, and each run of kept groups after it moves down at once
	int32 WriteGroup = INDEX_NONE;
	int32 ReadGroup = 0;
	for (const int32 RemovedGroup : InSortedGroupIndices)
	{
		// Skips repeated indices and those of groups the array doesn't have
		if (RemovedGroup < ReadGroup || RemovedGroup >= GroupCount)
		{
			continue;
		}

		if (WriteGroup == INDEX_NONE)
		{
			WriteGroup = RemovedGroup;
		}
		else
		{
			MoveGroupsDown(WriteGroup, ReadGroup, RemovedGroup);
			WriteGroup += RemovedGroup - ReadGroup;
		}
		ReadGroup = RemovedGroup + 1;
	}

	if (WriteGroup == INDEX_NONE)
	{
		return;
	}

	MoveGroupsDown(WriteGroup, ReadGroup, GroupCount);
	WriteGroup += GroupCount - ReadGroup;

	InOutArray.RemoveAt(WriteGroup * InGroupSize, (GroupCount - WriteGroup) * InGroupSize, EAllowShrinking::No);
}

} // UE::Doodle
