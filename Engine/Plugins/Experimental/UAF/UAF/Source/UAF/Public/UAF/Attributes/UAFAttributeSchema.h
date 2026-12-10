// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "CoreTypes.h"
#include "HAL/UnrealMemory.h"
#include "Templates/NonNullPointer.h"
#include "Templates/Tuple.h"
#include "Templates/UniquePtr.h"
#include "UAF/Attributes/NamedSetSchema.h"
#include "UAF/Attributes/TypedSetSchema.h"
#include "UAF/Attributes/UAFTranslationRetargetMode.h"
#include "UAF/ValueRuntime/PoseValueBundle.h"
#include "BoneIndices.h"
#include "UObject/NameTypes.h"
#include "UObject/Object.h"
#include "UObject/ObjectPtr.h"
#include "UObject/WeakObjectPtr.h"

#include "UAFAttributeSchema.generated.h"

#define UE_API UAF_API

class USkeletalMesh;
class UAbstractSkeletonSetBinding;
class UUAFAttributeSchema;

namespace UE::UAF
{
	// Creates and bakes a new attribute schema from the specified binding.
	// Returns null if the binding isn't valid.
	// If called off the game thread the schema comes back flagged EInternalObjectFlags::Async and the caller must clear that flag otherwise it is never collected.
	[[nodiscard]] UE_API UUAFAttributeSchema* MakeAttributeSchema(TNonNullPtr<const UAbstractSkeletonSetBinding> Binding, const USkeletalMesh* SkeletalMesh);
}

// The baked attribute schema of an abstract skeleton set binding resolved for a specific skeletal mesh or skeleton.
// Owns the memory of every named and typed set it exposes.
// Schemas are baked by MakeAttributeSchema but callers should use UAbstractSkeletonSetBinding::GetOrAddAttributeSchema to cache the result.
UCLASS(MinimalAPI, Transient)
class UUAFAttributeSchema : public UObject
{
	GENERATED_BODY()

public:
	// Visits every named set at LOD 0, in set name order.
	// The named sets themselves are stored in topological order so this walks the sorted name lookup instead.
	using NamedSetMapType = TSortedMap<FName, UE::UAF::FNamedSetSchema*, FDefaultAllocator, FNameFastLess>;

	class FNamedSetIterator
	{
	public:
		[[nodiscard]] UE_FORCEINLINE_HINT explicit FNamedSetIterator(const UUAFAttributeSchema& InSchema)
			: NamedSets(InSchema.NamedSets.GetData())
			, NamedSetIndices(InSchema.NamedSetNameToIndexMap)
			, Index(0)
			, SchemaNumLODs(InSchema.NumLODs())
		{
		}

		UE_FORCEINLINE_HINT FNamedSetIterator& operator++()
		{
			++Index;
			return *this;
		}

		/** conversion to "bool" returning true if the iterator is valid. */
		[[nodiscard]] UE_FORCEINLINE_HINT explicit operator bool() const
		{
			return Index < NamedSetIndices.Num();
		}

		[[nodiscard]] UE_FORCEINLINE_HINT bool operator==(const FNamedSetIterator& Rhs) const
		{
			return NamedSets == Rhs.NamedSets && Index == Rhs.Index;
		}
		[[nodiscard]] UE_FORCEINLINE_HINT bool operator!=(const FNamedSetIterator& Rhs) const
		{
			return !(*this == Rhs);
		}

		[[nodiscard]] UE_FORCEINLINE_HINT const UE::UAF::FNamedSetSchema& operator*() const
		{
			return *operator->();
		}

		[[nodiscard]] UE_FORCEINLINE_HINT const UE::UAF::FNamedSetSchema* operator->() const
		{
			return NamedSets + (NamedSetIndices[Index].Get<1>() * SchemaNumLODs);
		}

	private:
		const UE::UAF::FNamedSetSchema* NamedSets;
		TConstArrayView<TTuple<FName, int32>> NamedSetIndices;
		int32 Index;
		int32 SchemaNumLODs;
	};

	// Returns the number of named sets, O(1)
	[[nodiscard]] UE_API int32 NumNamedSets() const;

	// Returns the number of LODs, O(1)
	[[nodiscard]] UE_API int32 NumLODs() const;

	// Returns whether or not this schema is empty, O(1)
	[[nodiscard]] UE_API bool IsEmpty() const;

	// Returns the number of attributes of the specified type, O(T)
	// Note that some attributes might not be part of any named/typed sets
	[[nodiscard]] UE_API int32 NumAttributes(const UScriptStruct* AttributeType) const;

	// Returns the named set with the specified name, O(logN)
	// Returns null if no set with that name is found
	[[nodiscard]] UE_API const UE::UAF::FNamedSetSchema* FindNamedSet(FName SetName) const;

	// Returns an iterator over all named sets contained within
	[[nodiscard]] UE_FORCEINLINE_HINT FNamedSetIterator CreateNamedSetIterator() const { return FNamedSetIterator(*this); }

	// Returns the attribute binding index for the specified attribute, O(T + logN)
	// Returns an invalid index if the attribute isn't found
	[[nodiscard]] UE_API UE::UAF::FAttributeBindingIndex FindBindingIndex(FName AttributeName, const UScriptStruct* AttributeType) const;

	// Returns a collection of the default attribute values for the specified named set
	// Returns null if no set with that name is found
	// The schema owns the bundle
	[[nodiscard]] UE_API const UE::UAF::FPoseValueBundle* GetDefaultAttributeValues(FName SetName) const;

	// Returns the per-bone translation retarget modes for the specified named set, indexed by the bone typed set's FAttributeSetIndex
	[[nodiscard]] UE_API TConstArrayView<UE::UAF::EUAFTranslationRetargetMode> GetDefaultRetargetModes(FName SetName) const;

	// Returns whether retarget modes should be read from the source skeleton instead of the baked defaults (compatible skeleton workflow)
	[[nodiscard]] UE_API bool GetUseSourceRetargetModes() const;

private:
	// Bakes the schema for the specified binding and skeletal mesh or skeleton.
	// Private because it must run exactly once on a freshly constructed instance.
	void Init(TNonNullPtr<const UAbstractSkeletonSetBinding> Binding, const USkeletalMesh* SkeletalMesh);

	// Returns the named set index of the set with the specified name, O(logN)
	// The index counts named sets, so the entry in NamedSets is at Index * NumLODs() rather than at Index
	// Returns INDEX_NONE if no set with that name is found
	[[nodiscard]] int32 FindNamedSetIndex(FName SetName) const;

	friend UUAFAttributeSchema* UE::UAF::MakeAttributeSchema(TNonNullPtr<const UAbstractSkeletonSetBinding> Binding, const USkeletalMesh* SkeletalMesh);

	struct FDeleterFree
	{
		void operator()(uint8* Ptr) const
		{
			FMemory::Free(Ptr);
		}
	};

	TUniquePtr<uint8, FDeleterFree> SchemaBlob;

	// The views below all point into SchemaBlob and are declared in the order Init lays those regions out.

	// Every distinct attribute type in this schema in discovery order.
	// This list is expected to be small so its not sorted and we traverse it in a linear scan.
	// If it gets too large it should be sorted and searched with a binary search.
	// A type's position here is its index into AttributeNamesByType and into each named set's typed sets.
	TArrayView<const UScriptStruct*> AttributeTypeTable;

	// Set name to its named set index, sorted by FNameFastLess.
	// Note the index does not include LODs so the named set position in NamedSets is Index * NumLODs().
	TArrayView<TTuple<FName, int32>> NamedSetNameToIndexMap;

	// A run of attribute names per attribute type, indexed by the type's position in AttributeTypeTable.
	// Bone attribute names aren't sorted, they are in the same order as in the skeleton.
	// All other attribute names are sorted by FName.
	TArrayView<TArrayView<FName>> AttributeNamesByType;

	// A named set entry per LOD (NumSets * NumLODs)
	// Using the LOD index within the named set, we can quickly navigate to other LODs using a pointer offset
	TArrayView<UE::UAF::FNamedSetSchema> NamedSets;

	// A typed set entry per type and LOD for each named set (NumSets * NumTypes * NumLODs)
	// Using the LOD index within the outer named set, we can quickly navigate to other LODs using a pointer offset
	TArrayView<UE::UAF::FTypedSetSchema> TypedSets;

	// Default per-bone translation retarget modes per named set, indexed by named set index.
	// Baked from the skeleton and indexed like the bind pose, so a run is as long as that set's bone typed set.
	TArrayView<TArrayView<UE::UAF::EUAFTranslationRetargetMode>> DefaultRetargetModesPerNamedSet;

	// The mesh bone index for each skeleton bone, indexed by FSkeletonPoseBoneIndex.
	// Only filled when executing with a skeletal mesh, and an entry is INDEX_NONE when the mesh has no such bone.
	TArrayView<FMeshPoseBoneIndex> SkeletonToMeshIndices;

	// Everything below lives outside the schema blob.

	// Any user-authored struct types can become collected so we must hold them.
	UPROPERTY()
	TArray<TObjectPtr<const UScriptStruct>> ReferencedAttributeTypes;

	// Default attribute values for each named set, indexed by named set index.
	// Could be stored in the schema blob instead.
	TArray<TUniquePtr<UE::UAF::FPoseValueBundleHeap>> DefaultAttributeValuesPerNamedSet;

	// The source binding asset used to create this schema
	// Note that the set binding asset may have been modified since this schema data was derived from it
	// It is generally not safe to read data from the binding after the schema has been derived
	// If you need data then it should be cached into the schema instead
	TWeakObjectPtr<const UAbstractSkeletonSetBinding> BindingAsset;

	// Whether the binding's skeleton defers retarget modes to the source (compatible) skeleton
	bool bUseSourceRetargetModes = false;

	uint8 CachedNumLODs = 0;

	friend class UE::UAF::FNamedSetSchema;
};

#undef UE_API
