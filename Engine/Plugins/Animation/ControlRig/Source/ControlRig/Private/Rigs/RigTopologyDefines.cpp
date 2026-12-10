// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Rigs/RigTopologyDefines.h"
#include "Rigs/RigHierarchyDefines.h"
#include "Rigs/RigHierarchyStorage.h"
#include "Rigs/RigHierarchyElements.h"

const TStaticArray<uint32, NumRigElementTypes> FRigHierarchyElementsInfo::TransformStridePerElementType = {
	GetNumRigTransformsPerElementType(ERigElementType::Bone),       // index 0
	GetNumRigTransformsPerElementType(ERigElementType::Null),       // index 1
	GetNumRigTransformsPerElementType(ERigElementType::Control),    // index 2
	GetNumRigTransformsPerElementType(ERigElementType::Reference),  // index 3
	GetNumRigTransformsPerElementType(ERigElementType::Socket),     // index 4
	GetNumRigTransformsPerElementType(ERigElementType::Curve),      // index 5
	GetNumRigTransformsPerElementType(ERigElementType::Connector),  // index 6
};

FRigHierarchyElementsInfo::FRigHierarchyElementsInfo(const FRigHierarchyElementsInfo& InOther)
	: NumElementsByType(InOther.NumElementsByType)
	, NumComponents(InOther.NumComponents)
	, NumElements(InOther.NumElements)
	, NumTransforms(InOther.NumTransforms)
	, NumRigTransforms(InOther.NumRigTransforms)
	, TransformOffsetPerElementType(InOther.TransformOffsetPerElementType)
	, TopologyRequiredMemory(InOther.TopologyRequiredMemory)
{
}

FRigHierarchyElementsInfo::FRigHierarchyElementsInfo(int32 InNumBones, int32 InNumCurves, int32 InNumControls) // Used by FKControlRig
{
	NumElementsByType[RigElementTypeToIndex(ERigElementType::Bone)]    = InNumBones;
	NumElementsByType[RigElementTypeToIndex(ERigElementType::Curve)]   = InNumCurves;
	NumElementsByType[RigElementTypeToIndex(ERigElementType::Control)] = InNumControls;

	RecalculateRequiredMemory();
}

FRigHierarchyElementsInfo::FRigHierarchyElementsInfo(const FElementsByTypeArray& InNumElementsByType) // Used by Topologies during serialize load or copy
	: NumElementsByType(InNumElementsByType)
{
	RecalculateRequiredMemory();
}

FRigHierarchyElementsInfo& FRigHierarchyElementsInfo::operator= (const FRigHierarchyElementsInfo& InOther)
{
	if (&InOther != this)
	{
		NumElementsByType = InOther.NumElementsByType;
		NumElements = InOther.NumElements;
		NumTransforms = InOther.NumTransforms;

		NumRigTransforms = InOther.NumRigTransforms;
		TransformOffsetPerElementType = InOther.TransformOffsetPerElementType;

		TopologyRequiredMemory = InOther.TopologyRequiredMemory;
		NumComponents = InOther.NumComponents;
	}
	return *this;
}

void FRigHierarchyElementsInfo::Reset()
{
	NumElementsByType = TStaticArray<uint32, NumRigElementTypes>(InPlace, 0);
	NumComponents = 0;
	NumElements = 0;
	NumTransforms = 0;
	NumRigTransforms = 0;
	TransformOffsetPerElementType = TStaticArray<uint32, NumRigElementTypes>(InPlace, 0);
	TopologyRequiredMemory = 0;
}

void FRigHierarchyElementsInfo::AddElementsType(ERigElementType InElementType, int32 InCount)
{
	const int32 TypeIndex = RigElementTypeToIndex(InElementType);
	check(TypeIndex != INDEX_NONE && InCount > 0);
	NumElementsByType[TypeIndex] += (uint32)InCount;
	RecalculateRequiredMemory();
}

void FRigHierarchyElementsInfo::RemoveElementsType(ERigElementType InElementType, int32 InCount)
{
	const int32 TypeIndex = RigElementTypeToIndex(InElementType);
	check(TypeIndex != INDEX_NONE && InCount > 0 && (uint32)InCount <= NumElementsByType[TypeIndex]);
	NumElementsByType[TypeIndex] -= (uint32)InCount;
	RecalculateRequiredMemory();
}

FArchive& operator <<(FArchive& Ar, FRigHierarchyElementsInfo& RigHierarchyElementsInfo)
{
	Ar << RigHierarchyElementsInfo.NumElementsByType[FRigHierarchyElementsInfo::RigElementTypeToIndex(ERigElementType::Bone)];
	Ar << RigHierarchyElementsInfo.NumElementsByType[FRigHierarchyElementsInfo::RigElementTypeToIndex(ERigElementType::Reference)];
	Ar << RigHierarchyElementsInfo.NumElementsByType[FRigHierarchyElementsInfo::RigElementTypeToIndex(ERigElementType::Socket)];
	Ar << RigHierarchyElementsInfo.NumElementsByType[FRigHierarchyElementsInfo::RigElementTypeToIndex(ERigElementType::Null)];
	Ar << RigHierarchyElementsInfo.NumElementsByType[FRigHierarchyElementsInfo::RigElementTypeToIndex(ERigElementType::Control)];
	Ar << RigHierarchyElementsInfo.NumElementsByType[FRigHierarchyElementsInfo::RigElementTypeToIndex(ERigElementType::Curve)];
	Ar << RigHierarchyElementsInfo.NumElementsByType[FRigHierarchyElementsInfo::RigElementTypeToIndex(ERigElementType::Connector)];
	Ar << RigHierarchyElementsInfo.NumComponents;

	if (Ar.IsLoading())
	{
		RigHierarchyElementsInfo.RecalculateRequiredMemory();
	}
	return Ar;
}

int32 FRigHierarchyElementsInfo::GetTransformIndex(ERigElementType InElementType, int32 InElementSubIndex, ERigTransformStorageType::Type InStorageType, ERigTransformType::Type InTransformType) const
{
	const int32 FlatElementIndex = RigElementTypeToIndex(InElementType);
	const int32 TransformTypeIndex = static_cast<int32>(InTransformType);
	const int32 StorageTypeIndex = static_cast<int32>(InStorageType);

	const int32 TransformIndex =
		TransformTypeIndex * NumRigTransforms +
		(TransformOffsetPerElementType[FlatElementIndex] + InElementSubIndex * TransformStridePerElementType[FlatElementIndex]) +
		StorageTypeIndex;

	return TransformIndex;
}

// Computes the exact slice size FLocalBlockAllocator will consume for an element of type T.
// Standard path (alignof(T) <= 8):  Align(sizeof(FSliceHeader)   + sizeof(T), 8)  = Align(8  + sizeof(T), 8)
// Over-aligned path (alignof(T) > 8): Align(2*sizeof(FSliceHeader) + sizeof(T), alignof(T)) = Align(alignof(T) + sizeof(T), alignof(T))
// In both cases overhead == effective alignment, so the formula is Align(sizeof(T) + alignment, alignment).
template<typename T>
static constexpr uint32 TopologySliceSize()
{
	constexpr uint32 Alignment = (alignof(T) > 8u) ? alignof(T) : 8u;
	return Align(static_cast<uint32>(sizeof(T)) + Alignment, Alignment);
}

void FRigHierarchyElementsInfo::RecalculateRequiredMemory()
{
	constexpr const int32 PoseTransforms = ERigTransformType::NumTransformTypes;
	constexpr const int32 ControlAdditionalTransforms = ERigTransformType::NumTransformTypes * 2;

	NumElements = GetNumBones() + GetNumNulls() + GetNumControls() + GetNumCurves() + GetNumReferences() + GetNumConnectors() + GetNumSockets();
	const uint32 NumTransformElements = GetNumBones() + GetNumNulls() + GetNumControls() + GetNumReferences() + GetNumSockets();
	NumTransforms = NumTransformElements * PoseTransforms + GetNumControls() * ControlAdditionalTransforms;
	NumRigTransforms = NumTransformElements + GetNumControls() * 2;

	TransformOffsetPerElementType[0] = 0;
	for (int32 TypeIndex = 1; TypeIndex < NumRigElementTypes; TypeIndex++)
	{
		const int32 PrevIndex = TypeIndex - 1;
		const uint32 NumRigTransformsForPrevType = NumElementsByType[PrevIndex] * TransformStridePerElementType[PrevIndex];
		const uint32 OffsetForPrefType = TransformOffsetPerElementType[PrevIndex];
		TransformOffsetPerElementType[TypeIndex] = OffsetForPrefType + NumRigTransformsForPrevType;
	}

	// FLocalBlockAllocator overhead per element depends on alignment:
	//   Standard path (alignment == 8): Align(sizeof(FSliceHeader) + ElemSize, 8)  = Align(8  + ElemSize, 8)
	//   Over-aligned path (alignment > 8): Align(2*sizeof(FSliceHeader) + ElemSize, alignment) = Align(alignment + ElemSize, alignment)
	// In both cases overhead == effective alignment, so: Align(sizeof(T) + alignment, alignment)
	// where alignment = max(alignof(T), ALLOC_MIN_ALIGNMENT=8).
	// sizeof(FSliceHeader) == 8 is enforced by static_assert in RigHierarchyMemory.h.
	TopologyRequiredMemory =
		GetNumBones()      * TopologySliceSize<FRigBoneElement>()      +
		GetNumNulls()      * TopologySliceSize<FRigNullElement>()      +
		GetNumControls()   * TopologySliceSize<FRigControlElement>()   +
		GetNumCurves()     * TopologySliceSize<FRigCurveElement>()     +
		GetNumReferences() * TopologySliceSize<FRigReferenceElement>() +
		GetNumConnectors() * TopologySliceSize<FRigConnectorElement>() +
		GetNumSockets()    * TopologySliceSize<FRigSocketElement>();
}

uint32 FRigHierarchyElementsInfo::GetNumRigTransformsPerElementType(ERigElementType InElementType)
{
	switch (InElementType)
	{
		case ERigElementType::Bone:
		case ERigElementType::Null:
		case ERigElementType::Reference:
		case ERigElementType::Socket:
		{
			return 1;
		}

		case ERigElementType::Control:
		{
			return 3;
		}

		case ERigElementType::Curve:
		case ERigElementType::Connector:
		{
			return 0;
		}

		default:
		{
			check(false);
			return 0;
		}
	}
}

static_assert(NumRigElementTypes == 7);
