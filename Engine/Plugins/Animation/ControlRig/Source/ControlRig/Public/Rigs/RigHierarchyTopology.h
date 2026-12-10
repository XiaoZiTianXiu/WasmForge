// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "RigTopologyDefines.h"
#include "RigHierarchyElements.h"
#include "Containers/Array.h"
#include "Containers/Map.h"

#include "Rigs/RigHierarchyDefines.h"
#include "Rigs/RigHierarchyMemory.h"
#include "Rigs/RigSpawnKey.h"
#include "Rigs/RigReusableElementStorage.h"
#include "AutoRTFM.h"
#include <atomic>
#include "Misc/TransactionallySafeCriticalSection.h"
#include "Misc/ScopeLock.h"

struct FRigHierarchySerializationSettings;
struct FRigHierarchyStorage;
struct FRigControlSettings;
struct FRigConnectorSettings;
struct FRigBaseElement;

#define UE_API CONTROLRIG_API

using FHierarchyElementsArray = TArray<FRigBaseElement*>;
using FHierarchyComponentsArray = FRigReusableElementStorage<FRigBaseComponentTopologyData>;

/**
 * Topology side of URigHierarchy: owns elements, components, and the topology hash.
 * Holds no per-frame runtime data (transforms, dirty bits, curves, metadata) -- those
 * live in FRigHierarchyStorage. The split lets multiple URigHierarchy instances share
 * a single immutable FRigHierarchyTopology via copy-on-write while each maintaining
 * private FRigHierarchyStorage. Element memory is owned by LocalAllocator (a slab
 * allocator) and is pre-sized from FRigHierarchyElementsInfo::TopologyRequiredMemory.
 */
struct FRigHierarchyTopology
{
public:
	UE_NONCOPYABLE(FRigHierarchyTopology)

	using FTopologyVersion = FHierarchyVersionData;

	FRigHierarchyTopology();
	~FRigHierarchyTopology();

	// Destroys all elements and components and releases all allocated memory.
	void Empty();
	// Clears elements and components to empty without releasing reserved capacity.
	void Reset();

	// Compares element and component definitions only; does not compare runtime transform state.
	bool IsEqualTo(const FRigHierarchyTopology& Other) const;

	// Deep-copies InOther, wiring InOwner as the new element owner.
	// Pre-sizes LocalAllocator from InOther's TopologyRequiredMemory to avoid per-element mallocs.
	void CopyFrom(URigHierarchy* InOwner, const URigHierarchy* InOtherOwner, const FRigHierarchyTopology& InOther);

	// Resets, then pre-reserves all per-type arrays for the counts in InElementsInfo without adding elements.
	void Initialize(const FRigHierarchyElementsInfo& InElementsInfo);

	// Returns the dense index of InKey, adding it where this run has not spawned through it before.
	// Elements record that index to name the spawn which made them.
	int32 FindOrAddSpawnKeyIndex(const FRigSpawnKey& InKey);

	// Returns the spawn key at InIndex, or null for any index this topology does not hold.
	// Adding a key can move the array, which makes an older pointer invalid.
	const FRigSpawnKey* GetSpawnKey(int32 InIndex) const
	{
		return SpawnKeys.IsValidIndex(InIndex) ? &SpawnKeys[InIndex] : nullptr;
	}

	// Deterministic content hash from element structure (depth-order DFS, siblings sorted by key).
	// Lazy: only recomputed when TopologyVersion changes since last call.
	uint32 GetTopologyHash() const
	{
		const int32 CurrentVersion = (int32)TopologyVersion.GetVersion();
		// Both cache fields are atomic with default (seq_cst) ordering. The version load is
		// totally ordered with the version store below, so if we observe a freshly-stamped
		// version, the matching hash store is also visible. Two concurrent readers may both
		// recompute the same deterministic hash; the writes are idempotent so the race is benign.
		if (CachedAtTopologyVersion.load() != CurrentVersion)
		{
			const uint32 NewHash = ComputeHash();
			UE_AUTORTFM_OPEN
			{
				CachedContentHash.store(NewHash);
				CachedAtTopologyVersion.store(CurrentVersion);
			};
		}
		return CachedContentHash.load();
	}

	// Same DFS hash as GetTopologyHash() but optionally excludes transient controls.
	// bIncludeTransientControls=true returns the cached hash (free); false re-walks the
	// hierarchy skipping transient control elements (mirrors the pre-5.8 flat-skip behavior).
	UE_API uint32 GetTopologyHash(bool bIncludeTransientControls) const;

	// Stamps the lazy cache with a pre-computed hash (e.g. loaded from archive). Marks the
	// cache valid for the current TopologyVersion so GetTopologyHash() returns InHash without rewalking.
	void StampContentHashCache(uint32 InHash)
	{
		const int32 CurrentVersion = (int32)TopologyVersion.GetVersion();
		UE_AUTORTFM_OPEN
		{
			CachedContentHash.store(InHash);
			CachedAtTopologyVersion.store(CurrentVersion);
		};
	}

	uint32 GetTopologyVersion() const
	{
		return TopologyVersion.GetVersion();
	}
	void ResetTopologyVersion(uint32 InValue = 0)
	{
		TopologyVersion.ResetVersion(InValue);
	}
	// Bumps the topology version and invalidates KeyCollectionCache -- callers do not need to clear the cache separately.
	void IncrementTopologyVersion(uint32 InIncrease = 1)
	{
		TopologyVersion.IncrementVersion(InIncrease);
		KeyCollectionCache.Reset();
	}

	uint32 GetStorageLayoutVersion() const { return StorageLayoutVersion.GetVersion(); }
	void ResetStorageLayoutVersion(uint32 InValue = 0) { StorageLayoutVersion.ResetVersion(InValue); }
	void IncrementStorageLayoutVersion() { StorageLayoutVersion.IncrementVersion(); }

	// Number of URigHierarchy instances sharing this topology (creator starts at 1).
	// Mutex is held across the whole AutoRTFM transaction nest, so a reader never sees a count that a
	// later transactional abort would undo. Recursive to allow nested hierarchy ops.
	void AcquireSharedInstance() const
	{
		UE::TScopeLock Lock(SharedInstanceCountMutex);
		++SharedInstanceCount;
	}
	void ReleaseSharedInstance() const
	{
		UE::TScopeLock Lock(SharedInstanceCountMutex);
		--SharedInstanceCount;
	}
	int32 GetSharedInstanceCount() const
	{
		UE::TScopeLock Lock(SharedInstanceCountMutex);
		return SharedInstanceCount;
	}

	UE_API const FRigHierarchyElementsInfo& GetElementsInfo() const;
	UE_API FRigHierarchyElementsInfo& GetElementsInfo();

	int32 GetNumElements() const
	{
		return Elements.Num();
	}

	const FHierarchyElementsArray& GetElements() const
	{
		return Elements;
	}

	template<typename T>
	TArray<T*>& GetElementsPerType()
	{
		static_assert(sizeof(T) == 0,
			"GetElementsPerType<T>: no specialization for T. "
			"Supported: FRigBoneElement, FRigNullElement, FRigControlElement, "
			"FRigCurveElement, FRigReferenceElement, FRigConnectorElement, FRigSocketElement.");
		checkNoEntry();
		return *static_cast<TArray<T*>*>(nullptr);
	}
	template<typename T>
	const TArray<T*>& GetElementsPerType() const
	{
		return const_cast<FRigHierarchyTopology*>(this)->GetElementsPerType<T>();
	}

	// Returns a flat array view of all elements of the given type. O(1) -- backed by the per-type
	// filtered arrays maintained alongside Elements.
	TArrayView<FRigBaseElement*> GetTypedElementArray(ERigElementType InType);
	TConstArrayView<FRigBaseElement*> GetTypedElementArray(ERigElementType InType) const
	{
		return const_cast<FRigHierarchyTopology*>(this)->GetTypedElementArray(InType);
	}
	int32 GetNumElementsOfType(ERigElementType InType) const;

	const TMap<FRigElementKey, int32>& GetElementIndexLookup() const
	{
		return ElementIndexLookup;
	}

	const TMap<FRigComponentKey, int32>& GetComponentIndexLookup() const
	{
		return ComponentIndexLookup;
	}
	TMap<FRigComponentKey, int32>& GetComponentIndexLookup()
	{
		return ComponentIndexLookup;
	}

	// Type-erased element allocation: dispatches to the correct typed AllocateElement<T> based on InElementType.
	// Cold path -- typed AllocateElement<T> is preferred when the type is known at compile time.
	FRigBaseElement* AllocateElement(ERigElementType InElementType, const FName& InName);

	// Allocates a single unnamed instance from LocalAllocator.
	template<typename ElementType>
	ElementType* AllocateElement()
	{
		static_assert(alignof(ElementType) <= FLocalBlockAllocator::MAX_SUPPORTED_ALIGNMENT,
		    "Element alignment exceeds allocator maximum (16). Add another padding tier and marker to FLocalBlockAllocator::Allocate/Free to raise it.");
		ElementType* NewElement = static_cast<ElementType*>(reinterpret_cast<FRigBaseElement*>(LocalAllocator.Allocate(sizeof(ElementType), alignof(ElementType))));
		check(NewElement != nullptr);
		new(NewElement) ElementType(NAME_None);
		return NewElement;
	}

	// Allocates a single named element instance from LocalAllocator.
	template<typename ElementType>
	ElementType* AllocateElement(const FName& InName)
	{
		static_assert(alignof(ElementType) <= FLocalBlockAllocator::MAX_SUPPORTED_ALIGNMENT,
		    "Element alignment exceeds allocator maximum (16). Add another padding tier and marker to FLocalBlockAllocator::Allocate/Free to raise it.");
		void* ElementMemory = LocalAllocator.Allocate(sizeof(ElementType), alignof(ElementType));
		check(ElementMemory != nullptr);

		ElementType* NewElement = new(ElementMemory) ElementType(InName);
		return NewElement;
	}

	// Destructs the element and optionally returns the block to the allocator.
	// Pass bFreeMemory=false when the caller will bulk-reset the allocator after the loop.
	template<typename ElementType>
	void FreeElement(ElementType* InElement, bool bFreeMemory = true)
	{
		check(InElement != nullptr);
		InElement->~ElementType();
		if (bFreeMemory)
		{
			LocalAllocator.Free(InElement);
		}
	}

	// Type-erased AllocateElement -- allocates InCount instances; writes sizeof(ElementType) to OutStructureSize if provided.
	FRigBaseElement* MakeElement(ERigElementType InElementType, int32* OutStructureSize = nullptr);
	// Type-erased FreeElement -- dispatches to the correct typed destructor based on element type.
	void FreeElement(FRigBaseElement* InElement, bool bFreeMemory = true);

	// Registers NewElement in Elements, per-type arrays, ElementIndexLookup, and InParentKey's dirty list.
	// Returns the element's new index in Elements.
	int32 AddElement(FRigBaseElement* NewElement, const FRigElementKey& InParentKey);

	// Unregisters the element from all lookup structures and per-type arrays. Does not free memory.
	void RemoveElement(int32 InElementIndex);
	void RemoveElement(FRigBaseElement* InElement);

	const FRigBaseElement* GetElement(int32 InElementIndex) const
	{
		return Elements.IsValidIndex(InElementIndex) ? Elements[InElementIndex] : nullptr;
	}

	FRigBaseElement* GetElement(int32 InElementIndex)
	{
		return Elements.IsValidIndex(InElementIndex) ? Elements[InElementIndex] : nullptr;
	}

	// Returns the element's index in Elements, or INDEX_NONE if no element with that key exists.
	int32 GetElementIndex(const FRigElementKey& InRigElementKey) const;

	// Returns the element with the given key, or nullptr if not found. O(1) via ElementIndexLookup.
	const FRigBaseElement* FindElement(const FRigElementKey& InRigElementKey) const;
	FRigBaseElement* FindElement(const FRigElementKey& InRigElementKey);

	// Wires InSingleParentElement to InTransformParent and adds it to InTransformParent's dirty-propagation list.
	void SetElementParent(FRigSingleParentElement* InSingleParentElement, FRigTransformElement* InTransformParent);
	void RemoveElementParent(FRigSingleParentElement* InSingleParentElement, FRigTransformElement* InTransformParent);

	// Adds InParentElement as a weighted constraint on InMultiParentElement.
	// Returns the constraint's index within InMultiParentElement (not the element index).
	int32 AddElementConstraint(FRigMultiParentElement* InMultiParentElement, FRigTransformElement* InParentElement, const FName& InDisplayLabel);
	void RemoveElementConstraint(FRigMultiParentElement* InMultiParentElement, FRigTransformElement* InParentElement, int32 InParentIndexInElement);

	// Registers InElementToAdd in InParent's dirty list so dirtying InParent cascades to InElementToAdd.
	void AddElementToDirty(FRigBaseElement* InParent, FRigBaseElement* InElementToAdd, int32 InHierarchyDistance = 1) const;
	void RemoveElementToDirty(FRigBaseElement* InParent, FRigBaseElement* InElementToRemove);

	int32 GetNumComponents() const
	{
		return Components.Num();
	}

	// Allocates a component slot, associates it with InElement, and registers it in ComponentIndexLookup.
	FRigBaseComponentTopologyData* MakeComponent(FRigBaseElement* InElement, const FName& InName, uint32 ScriptStructHash, int32 InCreatedAtInstructionIndex);
	// Registers a pre-built component without associating it with an element -- used during deserialization.
	// Returns the new component index.
	int32 AddComponent(const FRigBaseComponentTopologyData& InTopologyComponent);
	
	// Removes the component from Components and ComponentIndexLookup, runs its destructor, and frees its
	// storage slot. Returns false if the key is unknown.
	bool DestroyComponent(const FRigComponentKey& InComponentKey);
	bool DestroyComponent(FRigBaseComponentTopologyData* InBaseComponentTopologyData);

	// Returns the component with the given key, or nullptr if not found. O(1) via ComponentIndexLookup.
	FRigBaseComponentTopologyData* FindComponent(const FRigComponentKey& InComponentKey);
	const FRigBaseComponentTopologyData* FindComponent(const FRigComponentKey& InComponentKey) const
	{
		return const_cast<FRigHierarchyTopology*>(this)->FindComponent(InComponentKey);
	}

	// Returns the component's index in Components, or INDEX_NONE if no component with that key exists.
	int32 FindComponentIndex(const FRigComponentKey& InComponentKey) const;

	const FHierarchyComponentsArray& GetComponentsArray() const
	{
		return Components;
	}
	FHierarchyComponentsArray& GetComponentsArray()
	{
		return Components;
	}

	const FRigElementComponentIndices& GetElementComponentIndices(const FRigBaseElement* InElement) const
	{
		check(InElement != nullptr);
		if (InElement->ComponentStorageIndex == INDEX_NONE)
		{
			static const FRigElementComponentIndices EmptyElementComponentIndices;
			return EmptyElementComponentIndices;
		}
		return ComponentIndicesStorage[InElement->ComponentStorageIndex];
	}

	// Returns the list of component storage indices associated with InElement.
	UE_API FRigElementComponentIndices& GetElementComponentIndices(FRigBaseElement* InElement);

	// Deallocates the ComponentIndicesStorage slot for InElement (sets ComponentStorageIndex to
	// INDEX_NONE). Must be called after all per-component cleanup is done.
	void ReleaseElementComponentIndices(FRigBaseElement* InElement)
	{
		ComponentIndicesStorage.Deallocate(InElement->ComponentStorageIndex);
	}

	// Validates allocator integrity in debug builds; no-op in shipping.
	void CheckMemory() const;

	// Monotonically-increasing insertion-order counter; equals the spawn index that would be assigned to the next AddElement call.
	int32 GetNextSpawnIndex() const;

	TMap<uint32, FRigElementKeyCollection>& GetKeyCollectionCache() const
	{
		return KeyCollectionCache;
	}

private:
	// Mutable accessors are private. Callers must go through URigHierarchy's *Mutable wrappers
	// (e.g. GetElementIndexLookupMutable), which enforce the COW invariant that topology is
	// uniquely owned before mutation.
	FHierarchyElementsArray& GetElements()
	{
		return Elements;
	}

	TMap<FRigElementKey, int32>& GetElementIndexLookup()
	{
		return ElementIndexLookup;
	}

protected:
	// Shared cleanup body for Empty() and Reset(). bFreeMemory=true returns LocalAllocator blocks to the OS;
	// false retains them for reuse.
	void ResetStateImpl(bool bFreeMemory = true);

	// Depth-order DFS hash over elements, then a sorted pass over components.
	uint32 ComputeHash() const;
	// Per-element structural hash excluding storage indices and element array position.
	uint32 ComputeElementHash(const FRigBaseElement* InElement) const;
	// Components hash, sorted by component key for order-independence. Positional fields
	// (IndexInHierarchy / IndexInElement) are excluded -- same reason FRigBaseElement::Index is
	// excluded from ComputeElementHash. HashCombine into the element-walk hash.
	// bIncludeTransientControls=false skips components whose owning element is a transient control,
	// mirroring the element-side filter in GetTopologyHash(bool).
	uint32 ComputeComponentsHash(bool bIncludeTransientControls = true) const;


	// Slab allocator for element instances. Pre-sized by TopologyRequiredMemory in CopyFrom
	// to consolidate all per-element allocations into one contiguous block.
	FLocalBlockAllocator LocalAllocator;

	// Incremented whenever elements or components are added or removed.
	FTopologyVersion TopologyVersion;
	// Incremented only when element storage indices or parent structure changes: element
	// add/remove, parent add/remove, element reorder (PostConstruction). Stable across
	// renames, settings changes, and component operations.
	FTopologyVersion StorageLayoutVersion;
	// Lazy content hash cache. Valid when CachedAtTopologyVersion == (int32)TopologyVersion.GetVersion();
	// otherwise stale. INDEX_NONE is the initial default, not the canonical staleness sentinel.
	// Both fields are atomic with default (seq_cst) ordering so concurrent readers on a shared
	// topology see a consistent (hash, version) pair without manual memory_order plumbing.
	mutable std::atomic<uint32> CachedContentHash{0};
	mutable std::atomic<int32> CachedAtTopologyVersion{INDEX_NONE};

	mutable int32 SharedInstanceCount = 1;
	mutable FTransactionallySafeCriticalSection SharedInstanceCountMutex;

	// Element counts and per-type layout metadata -- updated in lockstep with Elements
	// to drive storage reservation and LocalAllocator sizing.
	FRigHierarchyElementsInfo ElementsInfo;

	// Flat array of all elements; raw pointers into LocalAllocator-owned memory.
	FHierarchyElementsArray Elements;

	FHierarchyComponentsArray Components;

	// Per-element component index lists. Slot is allocated on first MakeComponent call for that
	// element; INDEX_NONE in element->ComponentStorageIndex means no components yet.
	FRigReusableElementStorage<FRigElementComponentIndices> ComponentIndicesStorage;

	// Per-type filtered views into Elements -- avoids linear scans when iterating a single type.
	TArray<FRigBoneElement*>      BoneElements;
	TArray<FRigNullElement*>      NullElements;
	TArray<FRigControlElement*>   ControlElements;
	TArray<FRigCurveElement*>     CurveElements;
	TArray<FRigReferenceElement*> ReferenceElements;
	TArray<FRigConnectorElement*> ConnectorElements;
	TArray<FRigSocketElement*>    SocketElements;

	// Managed lookup from Element Key to Index
	TMap<FRigElementKey, int32> ElementIndexLookup;

	// Managed lookup from Component Key to Index
	TMap<FRigComponentKey, int32> ComponentIndexLookup;

	// Monotonically increasing counter tracking element insertion order.
	int32 NextSpawnIndex = 0;

	// The spawns this run reached, one entry per distinct spawn key, with a lookup from key to index.
	TArray<FRigSpawnKey> SpawnKeys;

	// Managed lookup from Spawn Key to Index
	TMap<FRigSpawnKey, int32> SpawnKeyIndexLookup;

	// Lazily populated query cache, keyed by a hash of the query parameters.
	// Invalidated on topology change; mutable so const query methods can populate it.
	mutable TMap<uint32, FRigElementKeyCollection> KeyCollectionCache;

	friend class URigHierarchy;
};


template<>
inline TArray<FRigBoneElement*>& FRigHierarchyTopology::GetElementsPerType<FRigBoneElement>()
{
	return BoneElements;
}
template<>
inline TArray<FRigNullElement*>& FRigHierarchyTopology::GetElementsPerType<FRigNullElement>()
{
	return NullElements;
}
template<>
inline TArray<FRigControlElement*>& FRigHierarchyTopology::GetElementsPerType<FRigControlElement>()
{
	return ControlElements;
}
template<>
inline TArray<FRigCurveElement*>& FRigHierarchyTopology::GetElementsPerType<FRigCurveElement>()
{
	return CurveElements;
}
template<>
inline TArray<FRigReferenceElement*>& FRigHierarchyTopology::GetElementsPerType<FRigReferenceElement>()
{
	return ReferenceElements;
}
template<>
inline TArray<FRigConnectorElement*>& FRigHierarchyTopology::GetElementsPerType<FRigConnectorElement>()
{
	return ConnectorElements;
}
template<>
inline TArray<FRigSocketElement*>& FRigHierarchyTopology::GetElementsPerType<FRigSocketElement>()
{
	return SocketElements;
}

#undef UE_API
