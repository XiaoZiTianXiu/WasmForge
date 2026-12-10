// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Rigs/RigTopologyDefines.h"
#include "Rigs/RigHierarchyElementDefines.h"
#include "StructUtils/InstancedStruct.h"
#include "Containers/Array.h"
#include "Containers/BitArray.h"
#include "Containers/Map.h"
#include "Rigs/RigReusableElementStorage.h"

#define UE_API CONTROLRIG_API

LLM_DECLARE_TAG_API(ControlRig_Hierarchy_Storage, CONTROLRIG_API);

/**
 * Per-element metadata table. Stored as a separate struct so it can be reused across
 * elements with the same metadata footprint and pooled in FRigHierarchyStorage.
 * LastAccessName / LastAccessMetadata are a one-entry MRU cache for the typical
 * "lookup the same name twice in a row" access pattern.
 */
struct FRigHierarchyMetadataStorage
{
	TMap<FName, FRigBaseMetadata*> MetadataMap;
	FName LastAccessName = NAME_None;
	FRigBaseMetadata* LastAccessMetadata = nullptr;

	FRigHierarchyMetadataStorage() = default;
	UE_API FRigHierarchyMetadataStorage(const FRigHierarchyMetadataStorage& InOther);
	UE_API FRigHierarchyMetadataStorage& operator=(const FRigHierarchyMetadataStorage& InOther);
	FRigHierarchyMetadataStorage(FRigHierarchyMetadataStorage&&) = default;
	FRigHierarchyMetadataStorage& operator=(FRigHierarchyMetadataStorage&&) = default;
	UE_API ~FRigHierarchyMetadataStorage();

	void Reset();
	void Serialize(FArchive& Ar);

	friend FArchive& operator<<(FArchive& Ar, FRigHierarchyMetadataStorage& Storage)
	{
		Storage.Serialize(Ar);
		return Ar;
	}
};

/**
 * Runtime-data side of URigHierarchy: transforms, dirty flags, curves, components,
 * metadata, selection bits, and version counters. Separated from FRigHierarchyTopology
 * so topology can be shared between hierarchies via copy-on-write while each
 * URigHierarchy keeps its own per-frame state.
 *
 * Storage pools are TRigReusableStorage<T>: indices are stable across element lifetime
 * and are stored on the elements (StorageIndex on FRigComputedTransform, etc.).
 * Curves use a parallel SOA pair (CurveStorage + CurvesValueSetStorage) -- a single
 * sub-index addresses both pools, which must always be allocated in lockstep.
 */
struct FRigHierarchyStorage
{
	UE_NONCOPYABLE(FRigHierarchyStorage)

	template<typename T>
	using TRigReusableStorageType = FRigReusableElementStorage<T>;

	using FRigElementSelectedStorage = TBitArray<>;

	using FTransformsStorage = TRigReusableStorageType<FTransform>;
	using FTransformsDirtyStateStorage = TRigReusableStorageType<bool>;
	using FCurvesStorage = TRigReusableStorageType<float>;
	using FCurvesValueSetStorage = TRigReusableStorageType<bool>;
	using FMetadataStorage = TRigReusableStorageType<FRigHierarchyMetadataStorage>;

	using FMetadataVersion = FHierarchyVersionData;
	using FMetadataTagVersion = FHierarchyVersionData;
	using FParentWeightVersion = FHierarchyVersionData;

	using FComponentsStorage = TArray<FInstancedStruct>;

	using FChangedCurveIndicesArray = TArray<int32>;

	using FReferenceGetWorldTransformDelegateStorage = TRigReusableStorageType<FRigReferenceGetWorldTransformDelegate>;
	
	using FElementParentConstraintsDataStorage = TRigReusableStorageType<TArray<FRigElementParentConstraintData>>;

	using FElementControlSettingsData = TRigReusableStorageType<FControlSettingsData>;


	FRigHierarchyStorage();
	~FRigHierarchyStorage();

	// Destroys all storage pools and releases all allocated memory.
	void Empty();
	// Clears all storage pools to empty without releasing reserved capacity.
	void Reset();

	// Resets and reserves all storage pools using the provided element counts.
	// Post-condition: CurveStorage and CurvesValueSetStorage are both fully empty after this call.
	// These two pools form a parallel SOA pair, a single curve sub-index addresses both. They must
	// always be allocated in lockstep; do not pre-allocate one without the other.
	void Initialize(const FRigHierarchyElementsInfo& RigHierarchyElementsInfo);

	// Allocates OutIndexes.Num() contiguous transform slots; writes the indices to OutIndexes.
	// bStartDirty marks every allocated slot dirty so the first evaluation recomputes from the parent.
	int32 AllocateTransforms(TArrayView<int32> OutIndexes, const FTransform& DefaultValue = FTransform::Identity, bool bStartDirty = true);

	// Deep-copies all storage pools from InOther, using InOtherElementsInfo to size reservations.
	void CopyFrom(const FRigHierarchyElementsInfo& InOtherElementsInfo, const FRigHierarchyStorage& InOther);

	// --- Transform Storage ---
	const FTransformsStorage& GetTransformsStorage() const
	{
		return TransformsStorage;
	}
	FTransformsStorage& GetTransformsStorage()
	{
		return TransformsStorage;
	}

	// --- Transform Dirty States Storage ---
	const FTransformsDirtyStateStorage& GetTransformsDirtyStateStorage() const
	{
		return TransformsDirtyState;
	}
	FTransformsDirtyStateStorage& GetTransformsDirtyStateStorage()
	{
		return TransformsDirtyState;
	}

	// --- Curves Storage ---
	const FCurvesStorage& GetCurvesStorage() const
	{
		return CurveStorage;
	}
	FCurvesStorage& GetCurvesStorage()
	{
		return CurveStorage;
	}

	const FCurvesValueSetStorage& GetCurvesValueSetStorage() const
	{
		return CurvesValueSetStorage;
	}
	FCurvesValueSetStorage& GetCurvesValueSetStorage()
	{
		return CurvesValueSetStorage;
	}

	// --- Changed Curve Indices ---
	const TConstArrayView<int32> GetChangedCurveIndicesView() const
	{
		return TConstArrayView<int32>(ChangedCurveIndices.GetData(), ChangedCurveIndices.Num());
	}

	void ResetChangedCurveIndices(int32 NewSize = 0)
	{
		ChangedCurveIndices.Reset(NewSize);
	}

	int32 AddChangedCurveIndex(int32 InIndex)
	{
		return ChangedCurveIndices.Add(InIndex);
	}

	int32 RemoveChangedCurveIndex(int32 InIndex)
	{
		return ChangedCurveIndices.Remove(InIndex);
	}

	//  --- Components ---
	const FComponentsStorage& GetComponentsStorage() const
	{
		return ElementComponents;
	}
	FComponentsStorage& GetComponentsStorage()
	{
		return ElementComponents;
	}

	// --- Metadata ---
	const FMetadataVersion& GetMetadataVersion() const
	{
		return MetadataVersion;
	}
	FMetadataVersion& GetMetadataVersion()
	{
		return MetadataVersion;
	}
	
	const FMetadataTagVersion& GetMetadataTagVersion() const
	{
		return MetadataTagVersion;
	}
	FMetadataTagVersion& GetMetadataTagVersion()
	{
		return MetadataTagVersion;
	}

	const FParentWeightVersion& GetParentWeightVersion() const
	{
		return ParentWeightVersion;
	}
	FParentWeightVersion& GetParentWeightVersion()
	{
		return ParentWeightVersion;
	}

	const TBitArray<>& GetResetPoseIsFilteredOut() const
	{
		return ResetPoseIsFilteredOut;
	}
	TBitArray<>& GetResetPoseIsFilteredOut()
	{
		return ResetPoseIsFilteredOut;
	}

	const FMetadataStorage& GetElementMetadataStorage() const
	{
		return ElementMetadataStorage;
	}
	FMetadataStorage& GetElementMetadataStorage()
	{
		return ElementMetadataStorage;
	}

	// Validates storage pool consistency in debug builds; no-op in shipping.
	void CheckMemory() const;

	// --- Element Selected ---
	// Grows the selection bit array to accommodate InElementIndex; initialises to bInSelectedState.
	int32 AddSelectedData(int32 InElementIndex, bool bInSelectedState = false);
	// Mirror of AddSelectedData -- frees the bit at InElementIndex; callers must not access the bit after this returns.
	void RemoveSelectedData(int32 InElementIndex);

	// --- Element Metadata Index Lookup ---
	// Indexed by topology element Index. INDEX_NONE means no metadata in this hierarchy instance.
	const TArray<int32>& GetElementMetadataIndexLookup() const { return ElementMetadataIndexLookup; }
	TArray<int32>& GetElementMetadataIndexLookup() { return ElementMetadataIndexLookup; }
	// Grows ElementMetadataIndexLookup to accommodate InElementIndex, initialised to INDEX_NONE.
	int32 AddMetadataIndexData(int32 InElementIndex);
	// Mirror of AddMetadataIndexData -- clears the lookup entry at InElementIndex back to INDEX_NONE.
	void RemoveMetadataIndexData(int32 InElementIndex);
	bool IsElementSelected(int32 InElementIndex) const
	{
		return ElementSelectedStorage[InElementIndex];
	}
	void SetElementSelected(int32 InElementIndex, bool bInSelected)
	{
		ElementSelectedStorage[InElementIndex] = bInSelected;
	}
	void ClearAllSelections()
	{
		ElementSelectedStorage.SetRange(0, ElementSelectedStorage.Num(), false);
	}

	// --- Reference Delegate ---
	// InElementSubIndex is the sub-index on FRigReferenceElement, not the topology element index.
	// Index 0 is always reserved as the null delegate and must not be used for a real element.
	int32 AddRigReferenceGetWorldTransformDelegate(int32 InElementSubIndex);
	// Mirror of AddRigReferenceGetWorldTransformDelegate -- frees the delegate slot at InElementSubIndex
	// (must not be 0 -- index 0 is the reserved null delegate).
	void RemoveRigReferenceGetWorldTransformDelegate(int32 InElementSubIndex);
	// Replaces the delegate at InElementSubIndex. Caller is responsible for ensuring the slot was
	// previously allocated via AddRigReferenceGetWorldTransformDelegate.
	void SetRigReferenceGetWorldTransformDelegate(int32 InElementSubIndex, const FRigReferenceGetWorldTransformDelegate& InGetWorldTransformDelegate);
	const FRigReferenceGetWorldTransformDelegate& GetRigReferenceGetWorldTransformDelegate(int32 InElementSubIndex) const
	{
		return ReferenceGetWorldTransformDelegateStorage[InElementSubIndex];
	}
	FRigReferenceGetWorldTransformDelegate& GetRigReferenceGetWorldTransformDelegate(int32 InElementSubIndex)
	{
		return ReferenceGetWorldTransformDelegateStorage[InElementSubIndex];
	}

	// --- Element Parent Constraints Data---
	// Returns a sub-index that must be stored on the element -- not the topology element index.
	int32 AddElementParentConstraintsDataStorage();
	// Mirror of AddElementParentConstraintsDataStorage -- frees the array slot at InStorageIndex.
	void RemoveElementParentConstraintsDataStorage(int32 InStorageIndex);
	const TArray<FRigElementParentConstraintData>& GetRigElementParentConstraintsData(int32 InConstraintsDataStorageIndex) const
	{
		check(ElementParentConstraintsDataStorage.IsValidIndex(InConstraintsDataStorageIndex));
		return ElementParentConstraintsDataStorage[InConstraintsDataStorageIndex];
	}
	TArray<FRigElementParentConstraintData>& GetRigElementParentConstraintsData(int32 InConstraintsDataStorageIndex)
	{
		check(ElementParentConstraintsDataStorage.IsValidIndex(InConstraintsDataStorageIndex));
		return ElementParentConstraintsDataStorage[InConstraintsDataStorageIndex];
	}

	// --- Element Control Settings Data---
	// Returns a sub-index that must be stored on FRigControlElement -- not the topology element index.
	int32 AddElementControlSettingsData();
	// Mirror of AddElementControlSettingsData -- frees the data slot at InControlSettingsDataStorageIndex.
	void RemoveElementControlSettingsData(int32 InControlSettingsDataStorageIndex);
	const FControlSettingsData& GetRigElementControlSettingsData(int32 InControlSettingsDataStorageIndex) const
	{
		check(ElementControlSettingsDataStorage.IsValidIndex(InControlSettingsDataStorageIndex));
		return ElementControlSettingsDataStorage[InControlSettingsDataStorageIndex];
	}
	FControlSettingsData& GetRigElementControlSettingsData(int32 InControlSettingsDataStorageIndex)
	{
		check(ElementControlSettingsDataStorage.IsValidIndex(InControlSettingsDataStorageIndex));
		return ElementControlSettingsDataStorage[InControlSettingsDataStorageIndex];
	}	

private:

	// --- Transforms ---
	// Flat SOA array indexed by the StorageIndex baked into FRigComputedTransform.
	FTransformsStorage TransformsStorage;
	// Parallel dirty flags -- true means the transform needs recomputation from its parent chain.
	FTransformsDirtyStateStorage TransformsDirtyState;

	// --- Curves ---
	// Parallel SOA pair -- a single curve sub-index addresses both; always allocated in lockstep.
	FCurvesStorage CurveStorage;
	FCurvesValueSetStorage CurvesValueSetStorage;

	// Scratch list of curve sub-indices modified this evaluation; cleared each update to avoid full-array scans.
	FChangedCurveIndicesArray ChangedCurveIndices;

	// -- Components Data Storage---
	// Component storage. Storage is defined here rather than on the elements
	// to reduce memory consumption. Only components created by MakeComponent point to
	// the component storage.
	// Note: when a component is destroyed the slot's FInstancedStruct is reset/cleared
	// but the TArray slot remains until the next storage Reset(). FInstancedStruct retains
	// its inner heap allocation until the slot is destroyed (not just reset), so cleared
	// slots hold dead heap pages. Standard TArray semantics, not a leak.
	FComponentsStorage ElementComponents;

	// --- Metadata ---
	/**
	 * The metadata version of the hierarchy changes when metadata is being
	 * created or removed (not when the metadata values changes)
	 */
	FMetadataVersion MetadataVersion;

	/**
	 * Changes when a metadata tag is added or removed on an element
	 * (distinct from general metadata value changes).
	 */
	FMetadataTagVersion MetadataTagVersion;

	/**
	 * The parent weight version of this hierarchy changes whenever parents are
	 * added / removed or when the weights of a parent relationship changes.
	 */
	FParentWeightVersion ParentWeightVersion;

	// Per-element filter flags for reset pose -- rebuilt on demand, not source-of-truth data.
	TBitArray<> ResetPoseIsFilteredOut;

	// Per-element metadata storage; allocated via MakeElement on URigHierarchy and not part
	// of the topology arena. Defined here rather than on each element to reduce memory.
	FMetadataStorage ElementMetadataStorage;

	// One delegate per FRigReferenceElement; index 0 is always reserved as the null delegate.
	FReferenceGetWorldTransformDelegateStorage ReferenceGetWorldTransformDelegateStorage;

	// Per-element selection bits, indexed by topology element index.
	FRigElementSelectedStorage ElementSelectedStorage;

	// Per-element metadata storage index, indexed by topology element Index.
	// INDEX_NONE means the element has no metadata in this hierarchy instance.
	TArray<int32> ElementMetadataIndexLookup;

	// Per-multiparent-element parent constraint arrays (Nulls + Controls).
	// Indexed by a sub-index stored on the element, not by topology element index.
	FElementParentConstraintsDataStorage ElementParentConstraintsDataStorage;

	// Per-control settings (shape, limits, driven channels).
	// Indexed by a sub-index stored on FRigControlElement, not by topology element index.
	FElementControlSettingsData ElementControlSettingsDataStorage;

};

#undef UE_API

// FRigTransformDirtyState::Get() is inlined here (after FRigHierarchyStorage is fully defined)
// to avoid the circular include between RigHierarchyElementDefines.h and RigHierarchyStorage.h.
inline const bool& FRigTransformDirtyState::Get(const FRigHierarchyStorage& InStorage) const
{
	check(StorageIndex != INDEX_NONE);
	return InStorage.GetTransformsDirtyStateStorage()[StorageIndex];
}

inline bool& FRigTransformDirtyState::Get(FRigHierarchyStorage& InStorage)
{
	check(StorageIndex != INDEX_NONE);
	return InStorage.GetTransformsDirtyStateStorage()[StorageIndex];
}

// FRigComputedTransform::Get() is inlined here for the same reason -- after FRigHierarchyStorage
// is fully defined. Also eliminates the const_cast double-dispatch in the original out-of-line impl.
inline const FTransform& FRigComputedTransform::Get(const FRigHierarchyStorage& InStorage) const
{
	check(StorageIndex != INDEX_NONE);
	return InStorage.GetTransformsStorage()[StorageIndex];
}

inline FTransform& FRigComputedTransform::Get(FRigHierarchyStorage& InStorage)
{
	check(StorageIndex != INDEX_NONE);
	return InStorage.GetTransformsStorage()[StorageIndex];
}

