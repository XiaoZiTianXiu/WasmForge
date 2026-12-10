// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/ValueRuntime/BoundValueMap.h"

namespace UE::UAF
{
	FBoundValueMap::FBoundValueMap(const FConstructArgs& Args, int32 InAllocatedSize)
		: TypedSet(&Args.TypedSet)
		, ValueTypeStruct(Args.ValueType)
		, AllocatedSize(InAllocatedSize)
		, NumValues(0)
		, ValuesPtr(nullptr)
		, ReallocFun(Args.ReallocFun)
	{
		check(Args.ReallocFun != nullptr);
	}

	FBoundValueMap::~FBoundValueMap()
	{
		checkf(ValuesPtr == nullptr, TEXT("Derived types should handle destruction"));
	}

	bool FBoundValueMap::IsEmpty() const
	{
		return ValuesPtr == nullptr;
	}

	int32 FBoundValueMap::Num() const
	{
		return NumValues;
	}

	const FTypedSetSchema& FBoundValueMap::GetTypedSet() const
	{
		return *TypedSet;
	}

	const UScriptStruct* FBoundValueMap::GetAttributeType() const
	{
		return TypedSet->GetType();
	}

	const UScriptStruct* FBoundValueMap::GetValueType() const
	{
		return ValueTypeStruct;
	}

	FAttributeMappingKey FBoundValueMap::GetMappingKey() const
	{
		return FAttributeMappingKey(TypedSet->GetType(), ValueTypeStruct);
	}

	int32 FBoundValueMap::GetAllocatedSize() const
	{
		return AllocatedSize;
	}

	FReallocFun FBoundValueMap::GetAllocator() const
	{
		return ReallocFun;
	}
}
