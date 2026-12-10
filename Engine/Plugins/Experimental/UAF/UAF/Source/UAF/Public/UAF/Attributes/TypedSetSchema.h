// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Containers/ArrayView.h"
#include "Templates/NonNullPointer.h"
#include "UAF/Attributes/AttributeBindingIndex.h"
#include "UAF/Attributes/AttributeDescription.h"
#include "UAF/Attributes/AttributeSetIndex.h"
#include "UAF/Attributes/AttributeSetKey.h"

#define UE_API UAF_API

class UUAFAttributeSchema;

namespace UE::UAF
{
	class FNamedSetSchema;

	class FTypedSetSchema
	{
	public:
		UE_NONCOPYABLE(FTypedSetSchema);	// We disallow copy/move semantics

		FTypedSetSchema() = delete;

		// Returns the named set this typed set is part of
		[[nodiscard]] const FNamedSetSchema& GetNamedSet() const;

		// Returns the schema that owns this typed set
		[[nodiscard]] UE_API TNonNullPtr<const UUAFAttributeSchema> GetAttributeSchema() const;

		// Returns the type of attributes held in this set, O(1)
		[[nodiscard]] const UScriptStruct* GetType() const;

		// Returns the LOD of this set, O(1)
		[[nodiscard]] UE_API int32 GetLOD() const;

		// Returns the number of attributes in this set, O(1)
		[[nodiscard]] int32 Num() const;

		// Returns the number of distinct LODs in this set, O(1)
		[[nodiscard]] UE_API int32 NumLODs() const;

		// Returns whether or not this set is empty, O(1)
		[[nodiscard]] bool IsEmpty() const;

		// Returns the typed set of the same type at the specified LOD, O(1)
		// Returns null if the LOD specified is invalid
		[[nodiscard]] UE_API const FTypedSetSchema* AtLOD(int32 LOD) const;

		// Searches for an attribute set key using an attribute name, O(logN)
		// Returns an invalid key if the attribute isn't found within the set
		[[nodiscard]] UE_API FAttributeSetKey FindKey(FName AttributeName) const;

		// Searches for an attribute name using an attribute set key, O(logN)
		// Returns None if the attribute isn't found within the set
		[[nodiscard]] UE_API FName FindName(FAttributeSetKey AttributeKey) const;

		// Searches for an attribute set index using an attribute name, O(logN)
		// Returns an invalid index if the attribute isn't found within the set
		[[nodiscard]] UE_API FAttributeSetIndex FindIndex(FName AttributeName) const;

		// Searches for an attribute set index using an attribute set key, O(logN)
		// Returns an invalid index if the attribute isn't found within the set
		[[nodiscard]] UE_API FAttributeSetIndex FindIndex(FAttributeSetKey AttributeKey) const;

		// Searches for an attribute binding index using an attribute name, O(N)
		// Returns an invalid index if the attribute isn't found within the binding
		[[nodiscard]] UE_API FAttributeBindingIndex FindBindingIndex(FName AttributeName) const;

		// Retrieve an attribute set index using an attribute binding index, O(1)
		// Returns an invalid index if the attribute isn't found within the set
		[[nodiscard]] FAttributeSetIndex GetIndex(FAttributeBindingIndex BindingIndex) const;

		// Retrieve an attribute binding index using an attribute set index, O(1)
		// Returns an invalid index if the attribute set index is invalid
		[[nodiscard]] FAttributeBindingIndex GetBindingIndex(FAttributeSetIndex AttributeIndex) const;

		// Retrieves the parent attribute index of the specified attribute, O(1)
		// Returns an invalid index if the child attribute index is invalid or the parent isn't within this set
		[[nodiscard]] FAttributeSetIndex GetParentIndex(FAttributeSetIndex AttributeIndex) const;

		// Retrieve the name of the specified attribute, O(1)
		// Returns None if the attribute set index is invalid
		[[nodiscard]] FName GetName(FAttributeSetIndex AttributeIndex) const;

		// Retrieves the set key of the specified attribute, O(1)
		// Returns an invalid set key if the attribute set index is invalid
		[[nodiscard]] FAttributeSetKey GetKey(FAttributeSetIndex AttributeIndex) const;

		// Returns whether or not the attribute set index is valid, O(1)
		[[nodiscard]] bool IsValidIndex(FAttributeSetIndex AttributeIndex) const;

	private:
		FTypedSetSchema(FNamedSetSchema& InNamedSet, TNonNullPtr<const UScriptStruct> InType, uint8* InStreams, TConstArrayView<FAttributeDescription> InSetAttributes, TConstArrayView<FName> InBindingAttributes);

		// Our six attribute streams live back to back within the schema's blob.
		// They are ordered by descending element alignment so no interior padding is needed.
		static constexpr uint32 StreamAlignment = alignof(FAttributeSetKey);

		// Returns the bytes a typed set of this shape needs, padded so the next set's block stays aligned.
		// The schema calls this to size the blob, so it is the single source of truth for the layout above.
		[[nodiscard]] static size_t GetStreamBytes(int32 InNumAttributes, int32 InNumBindingAttributes);

		// The type that attributes in this set have, never null
		const UScriptStruct* Type;

		// The named set that contains us, we reach the owning schema through it
		FNamedSetSchema& NamedSet;

		// Sorted list of attribute names, maps a name to its attribute index
		TArrayView<TTuple<FName, uint16>> AttributeNameToIndexMap;

		// List of attributes (sorted by key)
		TArrayView<FAttributeSetKey> AttributeKeys;

		// List of attribute names (sorted by key)
		TArrayView<FName> AttributeNames;

		// List of parent attribute set indices (sorted by key)
		TArrayView<uint16> ParentAttributeIndices;

		// List of attribute binding indices (sorted by key)
		TArrayView<uint16> BindingIndices;

		// Maps each attribute binding index to an attribute set index
		TArrayView<uint16> BindingIndexToSetIndexMap;

		friend class ::UUAFAttributeSchema;
	};

	//////////////////////////////////////////////////////////////////////////
	// Inline Implementation

	inline const FNamedSetSchema& FTypedSetSchema::GetNamedSet() const
	{
		return NamedSet;
	}

	inline const UScriptStruct* FTypedSetSchema::GetType() const
	{
		return Type;
	}

	inline int32 FTypedSetSchema::Num() const
	{
		return AttributeKeys.Num();
	}

	inline bool FTypedSetSchema::IsEmpty() const
	{
		return AttributeKeys.IsEmpty();
	}

	inline FAttributeSetIndex FTypedSetSchema::GetIndex(FAttributeBindingIndex BindingIndex) const
	{
		if (!BindingIndexToSetIndexMap.IsValidIndex(BindingIndex.GetInt()))
		{
			// Invalid attribute binding index
			return FAttributeSetIndex();
		}

		const uint16 AttributeIndex = BindingIndexToSetIndexMap[BindingIndex.GetInt()];
		if (AttributeIndex == uint16(INDEX_NONE) || AttributeIndex >= AttributeKeys.Num())
		{
			// Invalid attribute index
			return FAttributeSetIndex();
		}

		return FAttributeSetIndex(AttributeIndex);
	}

	inline FAttributeBindingIndex FTypedSetSchema::GetBindingIndex(FAttributeSetIndex AttributeIndex) const
	{
		if (!IsValidIndex(AttributeIndex))
		{
			// Invalid attribute set index
			return FAttributeBindingIndex();
		}

		const uint16 BindingIndex = BindingIndices[AttributeIndex.GetInt()];
		return FAttributeBindingIndex(BindingIndex != uint16(INDEX_NONE) ? BindingIndex : INDEX_NONE);
	}

	inline FAttributeSetIndex FTypedSetSchema::GetParentIndex(FAttributeSetIndex AttributeIndex) const
	{
		if (!IsValidIndex(AttributeIndex))
		{
			// Invalid attribute set index
			return FAttributeSetIndex();
		}

		const uint16 ParentIndex = ParentAttributeIndices[AttributeIndex.GetInt()];
		return FAttributeSetIndex(ParentIndex != uint16(INDEX_NONE) ? ParentIndex : INDEX_NONE);
	}

	inline FName FTypedSetSchema::GetName(FAttributeSetIndex AttributeIndex) const
	{
		if (!IsValidIndex(AttributeIndex))
		{
			// Invalid attribute set index
			return NAME_None;
		}

		return AttributeNames[AttributeIndex.GetInt()];
	}

	inline FAttributeSetKey FTypedSetSchema::GetKey(FAttributeSetIndex AttributeIndex) const
	{
		if (!IsValidIndex(AttributeIndex))
		{
			// Invalid attribute set index
			return FAttributeSetKey();
		}

		return AttributeKeys[AttributeIndex.GetInt()];
	}

	inline bool FTypedSetSchema::IsValidIndex(FAttributeSetIndex AttributeIndex) const
	{
		return AttributeIndex.GetInt() >= 0 && AttributeIndex.GetInt() < AttributeKeys.Num();
	}
}

#undef UE_API
