// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/ValueRuntime/DynamicUnboundValueMap.h"

#include "Algo/BinarySearch.h"
#include "Algo/Sort.h"
#include "Templates/MemoryOps.h"
#include "UObject/Class.h"

namespace UE::UAF
{
	FDynamicUnboundValueMap::FDynamicUnboundValueMap(UScriptStruct* InValueType, FReallocFun InReallocFun)
		: FUnboundValueMap(InValueType, InReallocFun, sizeof(FDynamicUnboundValueMap))
		, ElementSize(InValueType->GetStructureSize())
		, ElementAlignment(InValueType->GetStructureSize() >= 16 ? 16 : 8)
	{
	}

	FDynamicUnboundValueMap::~FDynamicUnboundValueMap()
	{
		if (DataPtr != nullptr)
		{
			ValueTypeStruct->DestroyStruct(GetValues(), NumValues);

			const int32 OldSize = GetValuesOffset() + ElementSize * MaxValues;
			(*ReallocFun)(DataPtr, OldSize, 0);

			DataPtr = nullptr;
			NumValues = 0;
			MaxValues = 0;
		}
	}

	int32 FDynamicUnboundValueMap::GetValuesOffset() const
	{
		return Align(MaxValues * static_cast<int32>(sizeof(FName)), ElementAlignment);
	}

	uint8* FDynamicUnboundValueMap::GetValues()
	{
		return DataPtr + GetValuesOffset();
	}

	const uint8* FDynamicUnboundValueMap::GetValues() const
	{
		return DataPtr + GetValuesOffset();
	}

	void FDynamicUnboundValueMap::Grow()
	{
		const bool bAllowQuantize = false;
		const int32 NewCapacity = DefaultCalculateSlackGrow(MaxValues + 1, MaxValues, 1, bAllowQuantize);

		const int32 OldValuesOffset = Align(MaxValues * static_cast<int32>(sizeof(FName)), ElementAlignment);
		const int32 NewValuesOffset = Align(NewCapacity * static_cast<int32>(sizeof(FName)), ElementAlignment);
		const int32 OldSize = OldValuesOffset + ElementSize * MaxValues;
		const int32 NewSize = NewValuesOffset + ElementSize * NewCapacity;

		// Allocate new buffer
		uint8* NewDataPtr = (*ReallocFun)(nullptr, 0, NewSize);

		// Relocate names, FName is bitwise relocatable
		FMemory::Memcpy(NewDataPtr, DataPtr, NumValues * sizeof(FName));

		// Relocate values, struct types treated as bitwise relocatable, matching TUnboundValueMap behaviour
		if (NumValues > 0)
		{
			FMemory::Memcpy(NewDataPtr + NewValuesOffset, DataPtr + OldValuesOffset, NumValues * ElementSize);
		}

		// Deallocate our old buffer
		(*ReallocFun)(DataPtr, OldSize, 0);

		// Update our state
		DataPtr = NewDataPtr;
		MaxValues = NewCapacity;
	}

	FUnboundValueMap* FDynamicUnboundValueMap::Duplicate(FReallocFun InReallocFun) const
	{
		FDynamicUnboundValueMap* Copy = MakeDynamicUnboundValueMap(ValueTypeStruct, InReallocFun);

		if (NumValues != 0)
		{
			const int32 NewValuesOffset = Align(NumValues * static_cast<int32>(sizeof(FName)), ElementAlignment);
			const int32 NewSize = NewValuesOffset + ElementSize * NumValues;

			Copy->DataPtr = (*InReallocFun)(nullptr, 0, NewSize);
			Copy->NumValues = NumValues;
			Copy->MaxValues = NumValues;

			ConstructItems<FName>(Copy->GetNames(), GetNames(), NumValues);

			uint8* DstValues = Copy->GetValues();
			ValueTypeStruct->InitializeStruct(DstValues, NumValues);
			ValueTypeStruct->CopyScriptStruct(DstValues, GetValues(), NumValues);
		}

		return Copy;
	}

	void FDynamicUnboundValueMap::CopyTo(FUnboundValueMap& Other) const
	{
		checkf(ValueTypeStruct == Other.GetValueType(), TEXT("Value types must match to allow copying"));

		FDynamicUnboundValueMap& DynamicOther = static_cast<FDynamicUnboundValueMap&>(Other);

		// Destroy old values
		if (DynamicOther.NumValues != 0)
		{
			ValueTypeStruct->DestroyStruct(DynamicOther.GetValues(), DynamicOther.NumValues);
		}

		// Resize if needed
		if (DynamicOther.MaxValues != NumValues)
		{
			const int32 OldSize = Align(DynamicOther.MaxValues * static_cast<int32>(sizeof(FName)), ElementAlignment) + ElementSize * DynamicOther.MaxValues;
			const int32 NewSize = Align(NumValues * static_cast<int32>(sizeof(FName)), ElementAlignment) + ElementSize * NumValues;

			DynamicOther.DataPtr = (*DynamicOther.ReallocFun)(DynamicOther.DataPtr, OldSize, NewSize);
			DynamicOther.MaxValues = NumValues;
		}

		if (NumValues != 0)
		{
			ConstructItems<FName>(DynamicOther.GetNames(), GetNames(), NumValues);

			uint8* DstValues = DynamicOther.GetValues();
			ValueTypeStruct->InitializeStruct(DstValues, NumValues);
			ValueTypeStruct->CopyScriptStruct(DstValues, GetValues(), NumValues);
		}

		DynamicOther.NumValues = NumValues;
	}

	bool FDynamicUnboundValueMap::AddWithSetter(FName Name, const TFunctionRef<void(const UScriptStruct* ValueType, uint8* OutValuePtr)>& ValueSetter)
	{
		FName* Names = GetNames();

		const int32 Index = Algo::LowerBound(TArrayView<const FName>(Names, NumValues), Name, FNameFastLess());
		if (Index < NumValues && Names[Index] == Name)
		{
			// A mapping already exists that matches the specified name
			return false;
		}

		if (NumValues >= MaxValues)
		{
			// Not enough space, grow our buffer
			Grow();
			Names = GetNames();
		}

		const int32 NumToMove = NumValues - Index;

		// Shift names right to make space, FName is bitwise relocatable
		FMemory::Memmove(Names + Index + 1, Names + Index, NumToMove * sizeof(FName));
		new(Names + Index) FName(Name);

		// Shift values right to make space
		uint8* Values = GetValues();
		if (NumToMove > 0)
		{
			FMemory::Memmove(Values + (Index + 1) * ElementSize, Values + Index * ElementSize, NumToMove * ElementSize);
		}

		// Initialize slot then call setter
		uint8* Slot = Values + Index * ElementSize;
		ValueTypeStruct->InitializeStruct(Slot);
		ValueSetter(ValueTypeStruct, Slot);
		NumValues++;

		return true;
	}

	void FDynamicUnboundValueMap::GetValueWithGetter(int32 Index, const TFunctionRef<void(const UScriptStruct* ValueType, const uint8* ValuePtr)>& ValueGetter) const
	{
		checkf((Index >= 0) & (Index < NumValues), TEXT("Map index out of bounds: %lld into a map of size %lld"), (long long)Index, (long long)NumValues);
		const uint8* ValuePtr = GetValues() + Index * ElementSize;
		ValueGetter(ValueTypeStruct, ValuePtr);
	}

	bool FDynamicUnboundValueMap::Add(FName Name, FConstStructView Value)
	{
		FName* Names = GetNames();

		const int32 Index = Algo::LowerBound(TArrayView<const FName>(Names, NumValues), Name, FNameFastLess());
		if (Index < NumValues && Names[Index] == Name)
		{
			return false;
		}

		if (NumValues >= MaxValues)
		{
			Grow();
			Names = GetNames();
		}

		const int32 NumToMove = NumValues - Index;

		FMemory::Memmove(Names + Index + 1, Names + Index, NumToMove * sizeof(FName));
		new(Names + Index) FName(Name);

		uint8* Values = GetValues();
		if (NumToMove > 0)
		{
			FMemory::Memmove(Values + (Index + 1) * ElementSize, Values + Index * ElementSize, NumToMove * ElementSize);
		}

		uint8* Slot = Values + Index * ElementSize;
		ValueTypeStruct->InitializeStruct(Slot);
		ValueTypeStruct->CopyScriptStruct(Slot, Value.GetMemory());

		NumValues++;
		return true;
	}

	bool FDynamicUnboundValueMap::Append(FName Name, FConstStructView Value)
	{
		FName* Names = GetNames();

		if (NumValues != 0 && !Names[NumValues - 1].FastLess(Name))
		{
			// The name doesn't belong at the end, it isn't sorted
			return false;
		}

		if (NumValues >= MaxValues)
		{
			// Not enough space, grow our buffer
			Grow();
			Names = GetNames();
		}

		// Append our new value at the end
		new(Names + NumValues) FName(Name);
		uint8* Slot = GetValues() + NumValues * ElementSize;
		ValueTypeStruct->InitializeStruct(Slot);
		ValueTypeStruct->CopyScriptStruct(Slot, Value.GetMemory());
		NumValues++;

		return true;
	}

	bool FDynamicUnboundValueMap::AppendWithSetter(FName Name, const TFunctionRef<void(const UScriptStruct* ValueType, uint8* OutValuePtr)>& ValueSetter)
	{
		FName* Names = GetNames();

		if (NumValues != 0 && !Names[NumValues - 1].FastLess(Name))
		{
			// The name doesn't belong at the end, it isn't sorted
			return false;
		}

		if (NumValues >= MaxValues)
		{
			// Not enough space, grow our buffer
			Grow();
			Names = GetNames();
		}

		// Append our new value at the end
		new(Names + NumValues) FName(Name);
		uint8* Slot = GetValues() + NumValues * ElementSize;
		ValueTypeStruct->InitializeStruct(Slot);
		ValueSetter(ValueTypeStruct, Slot);
		NumValues++;

		return true;
	}

	bool FDynamicUnboundValueMap::Remove(FName Name)
	{
		const FName* Names = GetNames();

		const int32 Index = Algo::LowerBound(TArrayView<const FName>(Names, NumValues), Name, FNameFastLess());
		if (Index >= NumValues || Names[Index] != Name)
		{
			// No value is mapped to that name
			return false;
		}

		RemoveAt(Index);
		return true;
	}

	void FDynamicUnboundValueMap::RemoveAt(int32 Index)
	{
		checkf((Index >= 0) & (Index < NumValues), TEXT("Map index out of bounds: %lld into a map of size %lld"), (long long)Index, (long long)NumValues);

		FName* Names = GetNames();
		uint8* Values = GetValues();

		// FNames don't need to be destroyed, only destroy the values
		ValueTypeStruct->DestroyStruct(Values + Index * ElementSize);

		const int32 NumToMove = NumValues - Index - 1;

		// Shift names left, FName is bitwise relocatable
		FMemory::Memmove(Names + Index, Names + Index + 1, NumToMove * sizeof(FName));

		// Shift values left
		if (NumToMove > 0)
		{
			FMemory::Memmove(Values + Index * ElementSize, Values + (Index + 1) * ElementSize, NumToMove * ElementSize);
		}

		NumValues--;
	}

	uint8* FDynamicUnboundValueMap::Find(FName Name)
	{
		const FName* Names = GetNames();

		const int32 Index = Algo::LowerBound(TArrayView<const FName>(Names, NumValues), Name, FNameFastLess());
		if (Index >= NumValues || Names[Index] != Name)
		{
			// No value is mapped to that name
			return nullptr;
		}

		return GetValues() + Index * ElementSize;
	}

	const uint8* FDynamicUnboundValueMap::Find(FName Name) const
	{
		const FName* Names = GetNames();

		const int32 Index = Algo::LowerBound(TArrayView<const FName>(Names, NumValues), Name, FNameFastLess());
		if (Index >= NumValues || Names[Index] != Name)
		{
			// No value is mapped to that name
			return nullptr;
		}

		return GetValues() + Index * ElementSize;
	}

	FConstStructView FDynamicUnboundValueMap::GetValueView(int32 Index) const
	{
		checkf((Index >= 0) & (Index < NumValues), TEXT("Map index out of bounds: %lld into a map of size %lld"), (long long)Index, (long long)NumValues);
		return FConstStructView(ValueTypeStruct, GetValues() + Index * ElementSize);
	}

	FStructView FDynamicUnboundValueMap::GetMutableValueView(int32 Index)
	{
		checkf((Index >= 0) & (Index < NumValues), TEXT("Map index out of bounds: %lld into a map of size %lld"), (long long)Index, (long long)NumValues);
		return FStructView(ValueTypeStruct, GetValues() + Index * ElementSize);
	}

	void FDynamicUnboundValueMap::SetSorted(int32 InNumValues,
		const TFunctionRef<FName(int32)>& GetNameFn,
		const TFunctionRef<FConstStructView(int32)>& GetValueFn)
	{
		// Destroy old values
		if (NumValues != 0)
		{
			ValueTypeStruct->DestroyStruct(GetValues(), NumValues);
		}

		// Resize if needed
		if (MaxValues != InNumValues)
		{
			const int32 OldSize = Align(MaxValues * static_cast<int32>(sizeof(FName)), ElementAlignment) + ElementSize * MaxValues;
			const int32 NewSize = Align(InNumValues * static_cast<int32>(sizeof(FName)), ElementAlignment) + ElementSize * InNumValues;
			DataPtr = (*ReallocFun)(DataPtr, OldSize, NewSize);
			MaxValues = InNumValues;
		}

		// Set now to make debugger easier
		NumValues = InNumValues;

		FName* Names = GetNames();
		uint8* Values = GetValues();

		// Set our values
		for (int32 Index = 0; Index < InNumValues; ++Index)
		{
			const FName Name = GetNameFn(Index);
			checkf(Index == 0 || Names[Index - 1].FastLess(Name), TEXT("Attempting to initialize a dynamic unbound value map from unsorted data"));

			new(Names + Index) FName(Name);
			uint8* Slot = Values + Index * ElementSize;
			ValueTypeStruct->InitializeStruct(Slot);
			ValueTypeStruct->CopyScriptStruct(Slot, GetValueFn(Index).GetMemory());
		}
	}

	void FDynamicUnboundValueMap::SetUnsorted(int32 InNumValues, const TFunctionRef<FName(int32)>& GetNamePredicate, const TFunctionRef<FConstStructView(int32)>& GetValuePredicate)
	{
		// Different implementation to TUnboundValueMap<>::SetUnsorted as struct type isn't known at compile time
		
		// Collect names and build a sorted index permutation
		TArray<FName> TmpNames;
		TmpNames.SetNumUninitialized(InNumValues);
		for (int32 Index = 0; Index < InNumValues; ++Index)
		{
			TmpNames[Index] = GetNamePredicate(Index);
		}

		TArray<int32> SortedIndices;
		SortedIndices.SetNumUninitialized(InNumValues);
		for (int32 Index = 0; Index < InNumValues; ++Index)
		{
			SortedIndices[Index] = Index;
		}
		
		Algo::Sort(SortedIndices, [&TmpNames](int32 A, int32 B) { return TmpNames[A].FastLess(TmpNames[B]); });

		SetSorted(InNumValues,
			[&TmpNames, &SortedIndices](int32 Index) { return TmpNames[SortedIndices[Index]]; },
			[&GetValuePredicate, &SortedIndices](int32 Index) { return GetValuePredicate(SortedIndices[Index]); });
	}

	void FDynamicUnboundValueMap::Reset()
	{
		if (NumValues != 0)
		{
			ValueTypeStruct->DestroyStruct(GetValues(), NumValues);
			NumValues = 0;
		}
	}

	FDynamicUnboundValueMap::FIterator FDynamicUnboundValueMap::CreateIterator()
	{
		return FIterator(*this);
	}

	FDynamicUnboundValueMap::FConstIterator FDynamicUnboundValueMap::CreateConstIterator() const
	{
		return FConstIterator(*this);
	}

	FDynamicUnboundValueMap* MakeDynamicUnboundValueMap(UScriptStruct* ValueType, FReallocFun InReallocFun)
	{
		const int32 ContainerSize = sizeof(FDynamicUnboundValueMap);
		uint8* Ptr = (*InReallocFun)(nullptr, 0, ContainerSize);
		return new(Ptr) FDynamicUnboundValueMap(ValueType, InReallocFun);
	}
}
