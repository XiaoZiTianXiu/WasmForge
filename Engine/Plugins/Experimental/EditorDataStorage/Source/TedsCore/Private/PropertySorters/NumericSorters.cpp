// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PropertySorters/NumericSorters.h"
#include "UObject/UnrealType.h"

namespace UE::Editor::DataStorage::Sorters
{
	FBooleanSorter::FBooleanSorter(TWeakObjectPtr<const UScriptStruct> ColumnType, const FBoolProperty* Property)
		: BaseType(MoveTemp(ColumnType), Property)
	{
	}

	int32 FBooleanSorter::Compare(const bool& Left, const bool& Right) const
	{
		return static_cast<int32>(Left) - static_cast<int32>(Right);
	}

	FPrefixInfo FBooleanSorter::CalculatePrefix(const bool& Value, uint32 ByteIndex) const
	{
		return CreateSortPrefix(ByteIndex, Value);
	}
} // namespace UE::Editor::DataStorage::Sorters