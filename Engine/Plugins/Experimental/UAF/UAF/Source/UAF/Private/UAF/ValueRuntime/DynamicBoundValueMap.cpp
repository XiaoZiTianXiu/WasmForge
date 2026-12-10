// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/ValueRuntime/DynamicBoundValueMap.h"

namespace UE::UAF
{
	FDynamicBoundValueMap::FDynamicBoundValueMap(const FConstructArgs& Args)
		: FBoundValueMap(Args, CalculateAllocationSize(Args))
	{
		const int32 NumAttributes = Args.TypedSet.Num();
		if (NumAttributes != 0)
		{
			ValuesPtr = Align(reinterpret_cast<uint8*>(this) + sizeof(FDynamicBoundValueMap), Args.ValueType->GetMinAlignment());
			NumValues = NumAttributes;
			ValueTypeStruct->InitializeStruct(ValuesPtr, NumValues);
		}
	}

	FDynamicBoundValueMap::~FDynamicBoundValueMap()
	{
		if (ValuesPtr != nullptr)
		{
			ValueTypeStruct->DestroyStruct(ValuesPtr, NumValues);
			ValuesPtr = nullptr;
			NumValues = 0;
		}
	}

	int32 FDynamicBoundValueMap::CalculateAllocationSize(const FConstructArgs& Args)
	{
		return Align(sizeof(FDynamicBoundValueMap), Args.ValueType->GetMinAlignment()) + Args.ValueType->GetStructureSize() * Args.TypedSet.Num();
	}

	FBoundValueMap* FDynamicBoundValueMap::Duplicate(FReallocFun InReallocFun) const
	{
		FConstructArgs Args(*TypedSet, ValueTypeStruct, InReallocFun);
		const int32 AllocationSize = CalculateAllocationSize(Args);

		uint8* Ptr = (*InReallocFun)(nullptr, 0, AllocationSize);
		FDynamicBoundValueMap* Copy = new(Ptr) FDynamicBoundValueMap(Args);

		if (NumValues > 0)
		{
			ValueTypeStruct->CopyScriptStruct(Copy->ValuesPtr, ValuesPtr, NumValues);
		}

		return Copy;
	}

	void FDynamicBoundValueMap::FillWithIdentity(bool bIsAdditive)
	{
		if (NumValues == 0)
		{
			return;
		}

		// Note: additive has no effect here
		ValueTypeStruct->DestroyStruct(ValuesPtr, NumValues);
		ValueTypeStruct->InitializeStruct(ValuesPtr, NumValues);
	}

	void FDynamicBoundValueMap::CopyTo(FBoundValueMap& Other) const
	{
		checkf(TypedSet == &Other.GetTypedSet() && ValueTypeStruct == Other.GetValueType(), TEXT("Typed set and value type must match to allow copying"));
		check(Other.Num() == Num());

		if (NumValues > 0)
		{
			ValueTypeStruct->CopyScriptStruct(Other.ValuesPtr, ValuesPtr, NumValues);
		}
	}

	void FDynamicBoundValueMap::SetValueWithSetter(FAttributeSetIndex Index, const TFunctionRef<void(const UScriptStruct* ValueType, uint8* OutValuePtr)>& ValueSetter)
	{
		checkf((Index.GetInt() >= 0) & (Index.GetInt() < NumValues), TEXT("Map index out of bounds: %lld into an map of size %lld"), (long long)Index.GetInt(), (long long)NumValues);
    	uint8* ValuePtr = ValuesPtr + Index.GetInt() * ValueTypeStruct->GetStructureSize();
    	ValueSetter(ValueTypeStruct, ValuePtr);
	}
	
    void FDynamicBoundValueMap::GetValueWithGetter(FAttributeSetIndex Index, const TFunctionRef<void(const UScriptStruct* ValueType, const uint8* ValuePtr)>& ValueGetter) const
    {
    	checkf((Index.GetInt() >= 0) & (Index.GetInt() < NumValues), TEXT("Map index out of bounds: %lld into an map of size %lld"), (long long)Index.GetInt(), (long long)NumValues);
        uint8* ValuePtr = ValuesPtr + Index.GetInt() * ValueTypeStruct->GetStructureSize();
        ValueGetter(ValueTypeStruct, ValuePtr);
    }

	void FDynamicBoundValueMap::SetValueImpl(FAttributeSetIndex Index, const void* NewValuePtr)
	{
		checkf((Index.GetInt() >= 0) & (Index.GetInt() < NumValues), TEXT("Map index out of bounds: %lld into an map of size %lld"), (long long)Index.GetInt(), (long long)NumValues);
		uint8* ValuePtr = ValuesPtr + Index.GetInt() * ValueTypeStruct->GetStructureSize();
		ValueTypeStruct->CopyScriptStruct(ValuePtr, NewValuePtr);
	}

	void FDynamicBoundValueMap::GetValueImpl(FAttributeSetIndex Index, void* OutValuePtr) const
	{
		checkf((Index.GetInt() >= 0) & (Index.GetInt() < NumValues), TEXT("Map index out of bounds: %lld into an map of size %lld"), (long long)Index.GetInt(), (long long)NumValues);
		const uint8* ValuePtr = ValuesPtr + Index.GetInt() * ValueTypeStruct->GetStructureSize();
		ValueTypeStruct->CopyScriptStruct(OutValuePtr, ValuePtr);
	}

	FDynamicBoundValueMap* MakeDynamicBoundValueMap(const FBoundValueMap::FConstructArgs& Args)
	{
		const int32 AllocationSize = FDynamicBoundValueMap::CalculateAllocationSize(Args);
		uint8* Ptr = (*Args.ReallocFun)(nullptr, 0, AllocationSize);
		return new(Ptr) FDynamicBoundValueMap(Args);
	}
}
