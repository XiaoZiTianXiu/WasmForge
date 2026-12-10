// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Algo/BinarySearch.h"
#include "Containers/BitArray.h"


template<typename T>
struct FRigReusableElementStorage
{
private:
	TArray<T> Storage;
	TArray<int32, TInlineAllocator<8>> FreeList;
	bool bFreeListIsSorted = true;

public:
	using StoredType = T;

	bool IsValidIndex(int32 InIndex) const
	{
		return Storage.IsValidIndex(InIndex);
	}

	int32 Num() const
	{
		return Storage.Num();
	}

	int32 NumFree() const
	{
		return FreeList.Num();
	}

	void Reset(TFunction<void(int32, T*)> OnDestroyCallback = nullptr)
	{
		if (OnDestroyCallback)
		{
			if (!bFreeListIsSorted)
			{
				FreeList.Sort();
				bFreeListIsSorted = true;
			}
			int32 FLPos = 0;
			for (int32 Index = 0; Index < Storage.Num(); Index++)
			{
				while (FLPos < FreeList.Num() && FreeList[FLPos] < Index) { ++FLPos; }
				if (FLPos < FreeList.Num() && FreeList[FLPos] == Index) { continue; }
				OnDestroyCallback(Index, &Storage[Index]);
			}
		}
		Storage.Reset();
		FreeList.Reset();
		bFreeListIsSorted = true;
	}

	void Empty(TFunction<void(int32, T*)> OnDestroyCallback = nullptr)
	{
		if (OnDestroyCallback)
		{
			if (!bFreeListIsSorted)
			{
				FreeList.Sort();
				bFreeListIsSorted = true;
			}
			int32 FLPos = 0;
			for (int32 Index = 0; Index < Storage.Num(); Index++)
			{
				while (FLPos < FreeList.Num() && FreeList[FLPos] < Index) { ++FLPos; }
				if (FLPos < FreeList.Num() && FreeList[FLPos] == Index) { continue; }
				OnDestroyCallback(Index, &Storage[Index]);
			}
		}
		Storage.Empty();
		FreeList.Empty();
		bFreeListIsSorted = true;
	}

	// Note: requires FreeList to be empty. Reserve(N) reserves total capacity; free slots
	// would make the effective capacity ambiguous relative to InCount.
	void Reserve(int32 InCount)
	{
		check(FreeList.IsEmpty());
		Storage.Reserve(InCount);
	}

	T& operator[](int32 InIndex)
	{
		return Storage[InIndex];
	}

	const T& operator[](int32 InIndex) const
	{
		return Storage[InIndex];
	}

	typename TArray<T>::RangedForIteratorType      begin()       { return Storage.begin(); }
	typename TArray<T>::RangedForIteratorType      end()         { return Storage.end();   }
	typename TArray<T>::RangedForConstIteratorType begin() const { return Storage.begin(); }
	typename TArray<T>::RangedForConstIteratorType end()   const { return Storage.end();   }

	const T* GetData() const { return Storage.GetData(); }
	T*       GetData()       { return Storage.GetData(); }

	TArrayView<const T> GetStorage() const { return Storage; }
	TArrayView<T>       GetStorage()       { return Storage; }

	TArrayView<const int32> GetFreeList() const { return FreeList; }
	TArrayView<int32>       GetFreeList()       { return FreeList; }

	int32 Add(const T& InDefault)
	{
		if (FreeList.IsEmpty())
		{
			return Storage.Add(InDefault);
		}
		const int32 TmpIndex = FreeList.Pop(EAllowShrinking::No);
		Storage[TmpIndex] = InDefault;
		return TmpIndex;
	}

	// Properly moves InDefault -- previous version silently copied via const T& overload.
	int32 Add(T&& InDefault)
	{
		if (FreeList.IsEmpty())
		{
			return Storage.Add(MoveTemp(InDefault));
		}
		const int32 TmpIndex = FreeList.Pop(EAllowShrinking::No);
		Storage[TmpIndex] = MoveTemp(InDefault);
		return TmpIndex;
	}

	T& Add_GetRef(const T& InDefault)
	{
		return Storage[Add(InDefault)];
	}

	T& Add_GetRef(T&& InDefault)
	{
		return Storage[Add(MoveTemp(InDefault))];
	}

	int32 AddZeroed(int32 InNum)
	{
		check(FreeList.IsEmpty());
		return Storage.AddZeroed(InNum);
	}

	int32 AddUninitialized(int32 InNum)
	{
		check(FreeList.IsEmpty());
		return Storage.AddUninitialized(InNum);
	}

	template<int32 NumInlineElements>
	TArray<int32, TInlineAllocator<NumInlineElements>> Allocate(int32 InCount, const T& InDefault, bool bContiguous = false)
	{
		TArray<int32, TInlineAllocator<NumInlineElements>> Indices;

		if (bContiguous)
		{
			if (InCount > 0)
			{
				const int32 FirstIndex = AllocateContiguous(InCount, InDefault);
				Indices.Reserve(InCount);
				for (int32 Index = FirstIndex, UpperBound = FirstIndex + InCount; Index < UpperBound; Index++)
				{
					Indices.Add(Index);
				}
			}
			return Indices;
		}

		const int32 NumToAllocate = InCount - FMath::Min(InCount, FreeList.Num());
		if (NumToAllocate > 0)
		{
			Storage.Reserve(Storage.Num() + NumToAllocate);
		}

		Indices.Reserve(InCount);

		// Phase 1: drain FreeList -- eliminates per-iteration IsEmpty() branch
		const int32 FromFreeList = FMath::Min(InCount, FreeList.Num());
		for (int32 i = 0; i < FromFreeList; ++i)
		{
			const int32 TmpIndex = FreeList.Pop(EAllowShrinking::No);
			Storage[TmpIndex] = InDefault;
			Indices.Push(TmpIndex);
		}

		// Phase 2: append new elements
		for (int32 i = FromFreeList; i < InCount; ++i)
		{
			Indices.Push(Storage.Add(InDefault));
		}

		return Indices;
	}

	// Appends InCount default-constructed elements.
	// Requires an empty FreeList -- sequential layout is only guaranteed when no free slots exist.
	void AllocateDefaulted(int32 InCount)
	{
		check(FreeList.IsEmpty());
		Storage.AddDefaulted(InCount);
	}

	int32 AllocateContiguous(int32 InCount, const T& InDefault)
	{
		if (InCount == 0)
		{
			return INDEX_NONE;
		}

		int32 FirstIndex = INDEX_NONE;

		// Search for a contiguous run of InCount free slots
		if (FreeList.Num() >= InCount)
		{
			if (!bFreeListIsSorted)
			{
				FreeList.Sort();
				bFreeListIsSorted = true;
			}

			FirstIndex = FreeList[0];
			int32 Remainder = InCount - 1;
			for (int32 i = 1; i < FreeList.Num(); ++i)
			{
				if (Remainder == 0) break;

				if (FreeList[i - 1] == FreeList[i] - 1)
				{
					Remainder--;
				}
				else
				{
					FirstIndex = FreeList[i];
					Remainder = InCount - 1;
				}
			}

			if (Remainder > 0)
			{
				FirstIndex = INDEX_NONE;
			}
		}

		if (FirstIndex == INDEX_NONE)
		{
			// New allocation -- use Add to properly construct elements (avoids UB from
			// AddUninitialized + copy-assignment on non-trivially-constructible types).
			FirstIndex = Storage.Num();
			Storage.Reserve(FirstIndex + InCount);
			for (int32 i = 0; i < InCount; ++i)
			{
				Storage.Add(InDefault);
			}
		}
		else
		{
			// Reclaim from FreeList -- binary search to remove the range in O(log M + K)
			// instead of the previous O(M) RemoveAll scan.
			const int32 UpperBound = FirstIndex + InCount;
			const int32 RangeBegin = Algo::LowerBound(FreeList, FirstIndex);
			const int32 RangeEnd   = Algo::UpperBound(FreeList, UpperBound - 1);
			FreeList.RemoveAt(RangeBegin, RangeEnd - RangeBegin, EAllowShrinking::No);

			// Slots from the FreeList are already constructed -- assignment is valid.
			for (int32 Index = FirstIndex; Index < UpperBound; ++Index)
			{
				Storage[Index] = InDefault;
			}
		}

		return FirstIndex;
	}

	void Deallocate(const int32& InIndex)
	{
		int32 MutableIndex = InIndex;
		Deallocate(MutableIndex, nullptr);
	}

	void Deallocate(int32& InIndex)
	{
		Deallocate(InIndex, nullptr);
	}

	void Deallocate(int32& InIndex, T** InStorage)
	{
		if (InIndex == INDEX_NONE)
		{
			return;
		}
#if WITH_EDITOR
		check(Storage.IsValidIndex(InIndex));
		check(!FreeList.Contains(InIndex));
#endif
		if (bFreeListIsSorted && !FreeList.IsEmpty() && FreeList.Last() > InIndex)
		{
			bFreeListIsSorted = false;
		}
		FreeList.Add(InIndex);
		InIndex = INDEX_NONE;
		if (InStorage)
		{
			*InStorage = nullptr;
		}
	}

	// O(N log N) -- sorts and merges to avoid the original O(N×M) FreeList.Contains loop.
	void Deallocate(const TConstArrayView<int32>& InIndices)
	{
		if (InIndices.IsEmpty())
		{
			return;
		}

		// Collect and sort valid indices
		TArray<int32, TInlineAllocator<16>> ToFree;
		ToFree.Reserve(InIndices.Num());
		for (const int32 Index : InIndices)
		{
			if (Index != INDEX_NONE) ToFree.Add(Index);
		}
		if (ToFree.IsEmpty()) return;

		ToFree.Sort();

		// Remove consecutive duplicates in the incoming batch
		{
			int32 WritePos = 0;
			for (int32 i = 0; i < ToFree.Num(); ++i)
			{
				if (i == 0 || ToFree[i] != ToFree[i - 1])
				{
					ToFree[WritePos++] = ToFree[i];
				}
			}
			ToFree.SetNum(WritePos, EAllowShrinking::No);
		}

		// Filter already-freed indices via sorted merge -- O(N + M)
		if (!FreeList.IsEmpty())
		{
			if (!bFreeListIsSorted)
			{
				FreeList.Sort();
				bFreeListIsSorted = true;
			}
			int32 FLPos = 0;
			int32 WritePos = 0;
			for (int32 i = 0; i < ToFree.Num(); ++i)
			{
				const int32 Index = ToFree[i];
				while (FLPos < FreeList.Num() && FreeList[FLPos] < Index) ++FLPos;
				if (FLPos >= FreeList.Num() || FreeList[FLPos] != Index)
				{
					ToFree[WritePos++] = Index;
				}
			}
			ToFree.SetNum(WritePos, EAllowShrinking::No);
		}

		if (ToFree.IsEmpty()) return;

		FreeList.Reserve(FreeList.Num() + ToFree.Num());
		for (const int32 Index : ToFree)
		{
			if (bFreeListIsSorted && !FreeList.IsEmpty() && FreeList.Last() > Index)
			{
				bFreeListIsSorted = false;
			}
			FreeList.Add(Index);
		}
	}

	// O(N + M) after sort -- avoids the original O(N×M) FreeList.Contains loop.
	void Deallocate(int32 InStartIndex, int32 InCount)
	{
		if (InCount == 0) return;
		const int32 UpperBound = InStartIndex + InCount;
		if (!Storage.IsValidIndex(InStartIndex) || !Storage.IsValidIndex(UpperBound - 1))
		{
			return;
		}

		FreeList.Reserve(FreeList.Num() + InCount);

		if (FreeList.IsEmpty())
		{
			for (int32 Index = InStartIndex; Index < UpperBound; ++Index)
			{
				FreeList.Add(Index);
			}
			// Appended in ascending order to an empty list -- sorted invariant preserved.
		}
		else
		{
			if (!bFreeListIsSorted)
			{
				FreeList.Sort();
				bFreeListIsSorted = true;
			}
			// Binary search to the first FreeList entry in range, then walk both in tandem.
			int32 FLPos = Algo::LowerBound(FreeList, InStartIndex);
			for (int32 Index = InStartIndex; Index < UpperBound; ++Index)
			{
				while (FLPos < FreeList.Num() && FreeList[FLPos] < Index) ++FLPos;
				if (FLPos < FreeList.Num() && FreeList[FLPos] == Index) continue; // already free

				if (bFreeListIsSorted && !FreeList.IsEmpty() && FreeList.Last() > Index)
				{
					bFreeListIsSorted = false;
				}
				FreeList.Add(Index);
			}
		}
	}

	template<typename OwnerType>
	UE_DEPRECATED(5.9, "Use Deallocate(int32&) (or Deallocate(TConstArrayView<int32>)) with the index returned from Add/Allocate.")
	void Deallocate(OwnerType* InOwner) { ensureMsgf(false, TEXT("Deallocate(OwnerType*) is deprecated.")); }

	bool Contains(int32 InIndex, const T* InStorage) const
	{
		if (!IsValidIndex(InIndex))
		{
			return false;
		}
		return GetData() + InIndex == InStorage;
	}

	template<typename OwnerType>
	UE_DEPRECATED(5.9, "Use Contains(int32 InIndex, const T* InStorage) with an explicit index and storage pointer.")
	bool Contains(const OwnerType* InOwner) { ensureMsgf(false, TEXT("Contains(OwnerType*) is deprecated.")); return false; }

	TMap<int32, int32> Shrink(TFunction<void(int32, T&)> OnDestroyCallback = nullptr)
	{
		TMap<int32, int32> OldToNew;

		if (!FreeList.IsEmpty())
		{
			if (FreeList.Num() != Storage.Num())
			{
				// TBitArray<> uses 1 bit per entry vs 1 byte for TArray<bool> -- 8x denser.
				TBitArray<> ToRemove(false, Storage.Num());
				for (int32 FreeIndex : FreeList)
				{
					ToRemove[FreeIndex] = true;
					if (OnDestroyCallback)
					{
						OnDestroyCallback(FreeIndex, Storage[FreeIndex]);
					}
				}

				const int32 NewNum = Storage.Num() - FreeList.Num();
				OldToNew.Reserve(NewNum);

				TArray<T> NewStorage;
				NewStorage.Reserve(FMath::Max(NewNum, 0));
				for (int32 OldIndex = 0; OldIndex < Storage.Num(); OldIndex++)
				{
					if (!ToRemove[OldIndex])
					{
						const int32 NewIndex = NewStorage.Add(MoveTemp(Storage[OldIndex]));
						if (OldIndex != NewIndex)
						{
							OldToNew.Add(OldIndex, NewIndex);
						}
					}
				}
				Storage = MoveTemp(NewStorage);
			}
			else
			{
				// All slots freed -- destroy if needed, then clear.
				if (OnDestroyCallback)
				{
					for (int32 FreeIndex : FreeList)
					{
						OnDestroyCallback(FreeIndex, Storage[FreeIndex]);
					}
				}
				Storage.Reset();
			}

			FreeList.Reset();
		}

		FreeList.Shrink();
		Storage.Shrink();

		return OldToNew;
	}

	friend class URigHierarchy;
};
