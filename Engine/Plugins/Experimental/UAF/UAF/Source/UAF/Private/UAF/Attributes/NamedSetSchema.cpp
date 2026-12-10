// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/Attributes/NamedSetSchema.h"
#include "UAF/Attributes/UAFAttributeSchema.h"

namespace UE::UAF
{
	FNamedSetSchema::FNamedSetSchema(TNonNullPtr<UUAFAttributeSchema> InOwner, FName InName, int32 InLOD, int32 InNumLODs, int32 InNamedSetIndex, FTypedSetSchema& InTypedSets)
		: Owner(InOwner)
		, TypedSets(&InTypedSets)
		, Name(InName)
		, LOD(InLOD)
		, SetNumLODs(InNumLODs)
		, NamedSetIndex(InNamedSetIndex)
	{
	}

	int32 FNamedSetSchema::NumTypedSets() const
	{
		return Owner->AttributeTypeTable.Num();
	}

	bool FNamedSetSchema::IsEmpty() const
	{
		return Owner->AttributeTypeTable.IsEmpty();
	}

	const FTypedSetSchema* FNamedSetSchema::FindTypedSet(const UScriptStruct* Type) const
	{
		// Linear scan instead of binary search on a sorted attribute type table.
		// The attribute type table is typically tiny.
		const int32 TypeIndex = Owner->AttributeTypeTable.IndexOfByKey(Type);
		if (TypeIndex == INDEX_NONE) [[unlikely]]
		{
			// No attributes of this type in the schema
			return nullptr;
		}

		return &TypedSets[TypeIndex * SetNumLODs];
	}

	const FPoseValueBundle& FNamedSetSchema::GetDefaultAttributeValues() const
	{
		return *GetAttributeSchema()->DefaultAttributeValuesPerNamedSet[NamedSetIndex];
	}

	TConstArrayView<EUAFTranslationRetargetMode> FNamedSetSchema::GetDefaultRetargetModes() const
	{
		return GetAttributeSchema()->DefaultRetargetModesPerNamedSet[NamedSetIndex];
	}

	bool FNamedSetSchema::GetUseSourceRetargetModes() const
	{
		return GetAttributeSchema()->GetUseSourceRetargetModes();
	}
}
