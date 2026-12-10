// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Templates/NonNullPointer.h"
#include "UAF/Attributes/TypedSetSchema.h"
#include "UAF/Attributes/UAFTranslationRetargetMode.h"

#define UE_API UAF_API

class UUAFAttributeSchema;

namespace UE::UAF
{
	class FPoseValueBundle;

	class FNamedSetSchema
	{
	public:
		class FTypedSetIterator
		{
		public:
			[[nodiscard]] UE_FORCEINLINE_HINT explicit FTypedSetIterator(const FNamedSetSchema& InNamedSet)
				: TypedSets(InNamedSet.TypedSets)
				, Index(0)
				, Num(InNamedSet.NumTypedSets())
				, Stride(InNamedSet.SetNumLODs)
			{
			}

			UE_FORCEINLINE_HINT FTypedSetIterator& operator++()
			{
				++Index;
				return *this;
			}

			/** conversion to "bool" returning true if the iterator is valid. */
			[[nodiscard]] UE_FORCEINLINE_HINT explicit operator bool() const
			{
				return Index < Num;
			}

			[[nodiscard]] UE_FORCEINLINE_HINT bool operator==(const FTypedSetIterator& Rhs) const
			{
				return TypedSets == Rhs.TypedSets && Index == Rhs.Index;
			}
			[[nodiscard]] UE_FORCEINLINE_HINT bool operator!=(const FTypedSetIterator& Rhs) const
			{
				return !(*this == Rhs);
			}

			[[nodiscard]] UE_FORCEINLINE_HINT const FTypedSetSchema& operator*() const
			{
				return TypedSets[Index * Stride];
			}

			[[nodiscard]] UE_FORCEINLINE_HINT const FTypedSetSchema* operator->() const
			{
				return TypedSets + (Index * Stride);
			}

		private:
			const FTypedSetSchema* TypedSets;
			int32 Index;
			int32 Num;
			int32 Stride;
		};

		// A named set is meaningless without the schema that owns it, so there is no default state
		FNamedSetSchema() = delete;

		// Returns the schema that owns this named set
		[[nodiscard]] TNonNullPtr<const UUAFAttributeSchema> GetAttributeSchema() const;

		// Returns the name of this set, O(1)
		[[nodiscard]] FName GetName() const;

		// Returns the LOD of this set, O(1)
		[[nodiscard]] int32 GetLOD() const;

		// Returns the number of typed sets within this set, O(1)
		[[nodiscard]] UE_API int32 NumTypedSets() const;

		// Returns the number of distinct LODs in this set, O(1)
		[[nodiscard]] int32 NumLODs() const;

		// Returns whether or not this set has any typed sets, O(1)
		// A named set holds one typed set per attribute type in the schema
		[[nodiscard]] UE_API bool IsEmpty() const;

		// Returns the typed set associated with the specified type, O(T)
		// Returns null if the schema has no attributes of that type, the set returned can still be empty for this named set
		template <class AttributeType>
		[[nodiscard]] const FTypedSetSchema* FindTypedSet() const;

		// Returns the typed set associated with the specified type, O(T)
		// Returns null if the schema has no attributes of that type, the set returned can still be empty for this named set
		[[nodiscard]] UE_API const FTypedSetSchema* FindTypedSet(const UScriptStruct* Type) const;

		// Returns this named set at the specified LOD, O(1)
		// Returns null if the LOD specified is invalid
		[[nodiscard]] const FNamedSetSchema* AtLOD(int32 LOD) const;

		// Returns an iterator over all typed sets contained within
		[[nodiscard]] UE_FORCEINLINE_HINT FTypedSetIterator CreateTypedSetIterator() const { return FTypedSetIterator(*this); }

		// Returns a collection of the default attribute values for this named set
		// The schema owns the bundle, and the bundle points back into it, so it must not outlive the schema
		[[nodiscard]] UE_API const FPoseValueBundle& GetDefaultAttributeValues() const;

		// Returns the per-bone translation retarget modes for this named set, indexed by the bone typed set's FAttributeSetIndex
		[[nodiscard]] UE_API TConstArrayView<EUAFTranslationRetargetMode> GetDefaultRetargetModes() const;

		// Returns whether retarget modes should be read from the source skeleton instead of the baked defaults (compatible skeleton workflow)
		[[nodiscard]] UE_API bool GetUseSourceRetargetModes() const;

	private:
		UE_NONCOPYABLE(FNamedSetSchema);	// We disallow copy/move semantics

		FNamedSetSchema(TNonNullPtr<UUAFAttributeSchema> InOwner, FName InName, int32 InLOD, int32 InNumLODs, int32 InNamedSetIndex, FTypedSetSchema& InTypedSets);

		// The schema that owns our memory, never null
		UUAFAttributeSchema* Owner;

		// Typed sets within our named set indexed by attribute type index, never null
		FTypedSetSchema* TypedSets;

		// The name of this set
		FName Name;

		// The LOD of this named set instance
		int32 LOD;

		// The number of LODs within this named set instance
		int32 SetNumLODs;

		// The index of this named set among the schema's named sets
		// This indexes the schema's per named set arrays, our own entry in the schema's NamedSets is at Index * SetNumLODs
		int32 NamedSetIndex;

		friend class ::UUAFAttributeSchema;
		friend FTypedSetSchema;
	};

	//////////////////////////////////////////////////////////////////////////
	// Implementation

	inline TNonNullPtr<const UUAFAttributeSchema> FNamedSetSchema::GetAttributeSchema() const
	{
		return Owner;
	}

	inline FName FNamedSetSchema::GetName() const
	{
		return Name;
	}

	inline int32 FNamedSetSchema::GetLOD() const
	{
		return LOD;
	}

	inline int32 FNamedSetSchema::NumLODs() const
	{
		return SetNumLODs;
	}

	template <class AttributeType>
	inline const FTypedSetSchema* FNamedSetSchema::FindTypedSet() const
	{
		return FindTypedSet(AttributeType::StaticStruct());
	}

	inline const FNamedSetSchema* FNamedSetSchema::AtLOD(int32 InLOD) const
	{
		if (InLOD < 0 || InLOD >= SetNumLODs)
		{
			// Invalid LOD requested
			return nullptr;
		}

		const FNamedSetSchema* FirstLOD = this - LOD;
		return FirstLOD + InLOD;
	}
}

#undef UE_API
