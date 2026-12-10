// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Rigs/RigHierarchyElementDefines.h"
#include "Containers/StaticArray.h"

#define UE_API CONTROLRIG_API

DECLARE_DELEGATE_RetVal_ThreeParams(FTransform, FRigReferenceGetWorldTransformDelegate, const FRigVMExecuteContext*, const FRigElementKey& /* Key */, bool /* bInitial */);

static constexpr int32 NumRigElementTypes = 7;
using FElementsByTypeArray = TStaticArray<uint32, NumRigElementTypes>;

/**
 * Monotonic uint32 version counter used by URigHierarchy to invalidate caches and
 * detect changes. Bumped on the relevant mutation; readers compare against a
 * previously-cached value to decide whether they need to rewalk the hierarchy.
 */
struct FHierarchyVersionData
{
	uint32 GetVersion() const
	{
		return Version;
	}

	void ResetVersion(uint32 InValue = 0)
	{
		Version = InValue;
	}

	uint32 IncrementVersion(uint32 InIncrease = 1)
	{
		Version += InIncrease;
		return Version;
	}

	bool operator == (const FHierarchyVersionData& InOther) const
	{
		return Version == InOther.GetVersion();
	}

	bool operator != (const FHierarchyVersionData& InOther) const
	{
		return !(Version == InOther.GetVersion());
	}

private:
	uint32 Version = 0;
};

/**
 * Per-type element counts and derived storage layout info (transform offsets, total
 * required memory). Maintained in lockstep with FRigHierarchyTopology::Elements --
 * AddElementsType / RemoveElementsType keep the counts and TopologyRequiredMemory
 * coherent so FRigHierarchyTopology can pre-size LocalAllocator and storage pools
 * in CopyFrom without per-element re-mallocs.
 */
struct FRigHierarchyElementsInfo
{
	FRigHierarchyElementsInfo() = default;
	UE_API FRigHierarchyElementsInfo(const FRigHierarchyElementsInfo& InOther);

	UE_API FRigHierarchyElementsInfo(int32 InNumBones, int32 InNumCurves, int32 InNumControls); // Used by FKControlRig

	UE_API explicit FRigHierarchyElementsInfo(const FElementsByTypeArray& InNumElementsByType); // Used by Topologies during serialize load or copy

	UE_API FRigHierarchyElementsInfo& operator= (const FRigHierarchyElementsInfo& InOther);

	// Zeroes all counts and offset tables. Does NOT touch the static stride table.
	UE_API void Reset();

	// Adds InCount elements of InElementType to the running totals and recalculates TopologyRequiredMemory.
	UE_API void AddElementsType(ERigElementType InElementType, int32 InCount);

	// Mirror of AddElementsType -- subtracts InCount and recalculates TopologyRequiredMemory.
	UE_API void RemoveElementsType(ERigElementType InElementType, int32 InCount);

	friend UE_API FArchive& operator <<(FArchive& Ar, FRigHierarchyElementsInfo& RigHierarchyElementsInfo);

	uint32 GetTopologyRequiredMemory() const
	{
		return TopologyRequiredMemory;
	}

	TConstArrayView<uint32> GetNumElementsByType() const
	{
		return NumElementsByType;
	}

	uint32 GetNumElements() const
	{
		return NumElements;
	}

	uint32 GetNumTransforms() const
	{
		return NumTransforms;
	}

	uint32 GetNumBones() const
	{
		return NumElementsByType[RigElementTypeToIndex(ERigElementType::Bone)];
	}

	uint32 GetNumReferences() const
	{
		return NumElementsByType[RigElementTypeToIndex(ERigElementType::Reference)];
	}

	uint32 GetNumSockets() const
	{
		return NumElementsByType[RigElementTypeToIndex(ERigElementType::Socket)];
	}

	uint32 GetNumNulls() const
	{
		return NumElementsByType[RigElementTypeToIndex(ERigElementType::Null)];
	}

	uint32 GetNumControls() const
	{
		return NumElementsByType[RigElementTypeToIndex(ERigElementType::Control)];
	}

	uint32 GetNumCurves() const
	{
		return NumElementsByType[RigElementTypeToIndex(ERigElementType::Curve)];
	}

	uint32 GetNumConnectors() const
	{
		return NumElementsByType[RigElementTypeToIndex(ERigElementType::Connector)];
	}

	uint32 GetNumTransformElements() const
	{
		return NumElements - GetNumCurves() - GetNumConnectors();
	}

	uint32 GetNumComponents() const
	{
		return NumComponents;
	}

	void IncrementComponentCount()
	{
		NumComponents++;
	}

	void DecrementComponentCount()
	{
		if (NumComponents > 0)
		{
			NumComponents--;
		}
	}

	// Computes a flat per-element transform index from (type, sub-index, storage type, transform type).
	// The result indexes into FRigHierarchyStorage::TransformsStorage.
	UE_API int32 GetTransformIndex(ERigElementType InElementType, int32 InElementSubIndex, ERigTransformStorageType::Type InStorageType, ERigTransformType::Type InTransformType) const;

private:
	// Recomputes TopologyRequiredMemory by summing per-type element sizes -- called by AddElementsType /
	// RemoveElementsType to keep the field coherent with NumElementsByType.
	UE_API void RecalculateRequiredMemory();

	// Maps a single-bit ERigElementType value to a dense 0-based array index.
	// Order must remain stable across serialization: Bone=0 Null=1 Control=2 Reference=3 Socket=4 Curve=5 Connector=6.
	static int32 RigElementTypeToIndex(ERigElementType InType)
	{
		switch (InType)
		{
			case ERigElementType::Bone:      { return 0; }
			case ERigElementType::Null:      { return 1; }
			case ERigElementType::Control:   { return 2; }
			case ERigElementType::Reference: { return 3; }
			case ERigElementType::Socket:    { return 4; }
			case ERigElementType::Curve:     { return 5; }
			case ERigElementType::Connector: { return 6; }
			default:                         { checkNoEntry(); return INDEX_NONE; }
		}
	}

	FElementsByTypeArray NumElementsByType = TStaticArray<uint32, NumRigElementTypes>(InPlace, 0);
	uint32 NumComponents = 0;

	uint32 NumElements = 0;
	uint32 NumTransforms = 0;

	uint32 NumRigTransforms = 0;
	TStaticArray<uint32, NumRigElementTypes> TransformOffsetPerElementType = TStaticArray<uint32, NumRigElementTypes>(InPlace, 0);
	static const TStaticArray<uint32, NumRigElementTypes> TransformStridePerElementType;

	uint32 TopologyRequiredMemory = 0;

	static UE_API uint32 GetNumRigTransformsPerElementType(ERigElementType InElementType);
};

UE_API FArchive& operator <<(FArchive& Ar, FRigHierarchyElementsInfo& RigHierarchyElementsInfo);

#undef UE_API
