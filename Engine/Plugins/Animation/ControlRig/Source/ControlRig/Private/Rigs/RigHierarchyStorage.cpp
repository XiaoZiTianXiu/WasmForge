// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Rigs/RigHierarchyStorage.h"
#include "Rigs/RigHierarchyMetadata.h"

//////////////////////////////////////////////////////////////////////////////
// 
//////////////////////////////////////////////////////////////////////////////

FRigHierarchyMetadataStorage::FRigHierarchyMetadataStorage(const FRigHierarchyMetadataStorage& InOther)
{
	LLM_SCOPE_BYTAG(ControlRig_Hierarchy_Metadata);
	for (const TTuple<FName, FRigBaseMetadata*>& Item : InOther.MetadataMap)
	{
		MetadataMap.Add(Item.Key, FRigBaseMetadata::CopyMetadata(Item.Value));
	}
	// Do not copy the LastAccess cache -- the deep-copied pointers differ from the source's.
}

FRigHierarchyMetadataStorage& FRigHierarchyMetadataStorage::operator=(const FRigHierarchyMetadataStorage& InOther)
{
	LLM_SCOPE_BYTAG(ControlRig_Hierarchy_Metadata);
	if (this != &InOther)
	{
		Reset();
		for (const TTuple<FName, FRigBaseMetadata*>& Item : InOther.MetadataMap)
		{
			MetadataMap.Add(Item.Key, FRigBaseMetadata::CopyMetadata(Item.Value));
		}
		LastAccessName = NAME_None;
		LastAccessMetadata = nullptr;
	}
	return *this;
}

FRigHierarchyMetadataStorage::~FRigHierarchyMetadataStorage()
{
	Reset();
}

void FRigHierarchyMetadataStorage::Reset()
{
	for (TTuple<FName, FRigBaseMetadata*>& Item : MetadataMap)
	{
		FRigBaseMetadata::DestroyMetadata(&Item.Value);
	}
	MetadataMap.Reset();
	LastAccessName = NAME_None;
	LastAccessMetadata = nullptr;
}

void FRigHierarchyMetadataStorage::Serialize(FArchive& Ar)
{
	LLM_SCOPE_BYTAG(ControlRig_Hierarchy_Metadata);
	static const UEnum* MetadataTypeEnum = StaticEnum<ERigMetadataType>();

	if (Ar.IsLoading())
	{
		Reset();

		int32 NumEntries = 0;
		Ar << NumEntries;
		MetadataMap.Reserve(NumEntries);
		for (int32 Index = 0; Index < NumEntries; Index++)
		{
			FName ItemName, TypeName;
			Ar << ItemName;
			Ar << TypeName;

			const ERigMetadataType Type = static_cast<ERigMetadataType>(MetadataTypeEnum->GetValueByName(TypeName));
			FRigBaseMetadata* Metadata = FRigBaseMetadata::MakeMetadata(ItemName, Type);
			Metadata->Serialize(Ar);

			MetadataMap.Add(ItemName, Metadata);
		}
	}
	else
	{
		int32 NumEntries = MetadataMap.Num();
		Ar << NumEntries;
		for (const TTuple<FName, FRigBaseMetadata*>& Item : MetadataMap)
		{
			FName ItemName = Item.Key;
			FName TypeName = MetadataTypeEnum->GetNameByValue(static_cast<int64>(Item.Value->GetType()));
			Ar << ItemName;
			Ar << TypeName;
			Item.Value->Serialize(Ar);
		}
	}
}

//////////////////////////////////////////////////////////////////////////////
// 
//////////////////////////////////////////////////////////////////////////////

FRigHierarchyStorage::FRigHierarchyStorage()
{
}

FRigHierarchyStorage::~FRigHierarchyStorage()
{
	Empty();
}

void FRigHierarchyStorage::Empty()
{
	TransformsStorage.Empty();
	TransformsDirtyState.Empty();
	CurveStorage.Empty();
	CurvesValueSetStorage.Empty();
	ChangedCurveIndices.Empty();
	ElementComponents.Empty();
	ElementMetadataStorage.Empty();
	ReferenceGetWorldTransformDelegateStorage.Empty();
	ElementSelectedStorage.Empty();
	ElementMetadataIndexLookup.Empty();
	ElementParentConstraintsDataStorage.Empty();
	ElementControlSettingsDataStorage.Empty();
	ParentWeightVersion.ResetVersion();
	ResetPoseIsFilteredOut.Empty();
}

void FRigHierarchyStorage::Reset()
{
	// Pool capacities are retained intentionally to preserve the sizes calculated by Initialize().
	TransformsStorage.Reset();
	TransformsDirtyState.Reset();
	CurveStorage.Reset();
	CurvesValueSetStorage.Reset();
	ChangedCurveIndices.Reset();
	ElementComponents.Reset();
	ElementMetadataStorage.Reset();
	ReferenceGetWorldTransformDelegateStorage.Reset();
	ElementSelectedStorage.Reset();
	ElementMetadataIndexLookup.Reset();
	ElementParentConstraintsDataStorage.Reset();
	ElementControlSettingsDataStorage.Reset();
	ParentWeightVersion.ResetVersion();
	ResetPoseIsFilteredOut.Reset();
}

void FRigHierarchyStorage::Initialize(const FRigHierarchyElementsInfo& InRigHierarchyElementsInfo)
{
	Reset();
	if (InRigHierarchyElementsInfo.GetNumElements() == 0)
	{
		return;
	}

	TRACE_CPUPROFILER_EVENT_SCOPE(FRigHierarchyStorage::Initialize);
	LLM_SCOPE_BYTAG(ControlRig_Hierarchy_Storage);

	const int32 NumElements = InRigHierarchyElementsInfo.GetNumElements();
	const int32 NumTransforms = InRigHierarchyElementsInfo.GetNumTransforms();
	const int32 NumCurves = InRigHierarchyElementsInfo.GetNumCurves();
	const int32 NumComponents = InRigHierarchyElementsInfo.GetNumComponents();
	const int32 NumReferences = 1 + InRigHierarchyElementsInfo.GetNumReferences();
	const int32 NumMultiparentElements = InRigHierarchyElementsInfo.GetNumControls() + InRigHierarchyElementsInfo.GetNumNulls();
	const int32 NumControlElements = InRigHierarchyElementsInfo.GetNumControls();

	TransformsStorage.Reserve(NumTransforms);
	TransformsDirtyState.Reserve(NumTransforms);

	CurveStorage.Reserve(NumCurves);
	CurvesValueSetStorage.Reserve(NumCurves);
	ChangedCurveIndices.Reserve(NumCurves);

	ElementComponents.Reserve(NumComponents);

	// Metadata is primarily used on controls; reserve to that count as a heuristic.
	// Non-control elements with metadata will trigger a reallocation on first access.
	ElementMetadataStorage.Reserve(InRigHierarchyElementsInfo.GetNumControls());

	ReferenceGetWorldTransformDelegateStorage.Reserve(NumReferences);

	ElementSelectedStorage.Reserve(NumElements);
	ElementMetadataIndexLookup.Reserve(NumElements);

	ElementParentConstraintsDataStorage.Reserve(NumMultiparentElements);

	ElementControlSettingsDataStorage.Reserve(NumControlElements);
}

int32 FRigHierarchyStorage::AllocateTransforms(TArrayView<int32> OutIndexes, const FTransform& DefaultValue, bool bStartDirty)
{
	LLM_SCOPE_BYTAG(ControlRig_Hierarchy_Storage);
	const int32 NumTransforms = OutIndexes.Num();
	for (int32 Index = 0; Index < NumTransforms; Index++)
	{
		const int32 TransformIndex = TransformsStorage.Add(DefaultValue);
		const int32 DirtyIndex = TransformsDirtyState.Add(bStartDirty);
		OutIndexes[Index] = TransformIndex;
		check(TransformIndex == DirtyIndex);
	}
	return NumTransforms;
}

void FRigHierarchyStorage::CopyFrom(const FRigHierarchyElementsInfo& InOtherElementsInfo, const FRigHierarchyStorage& InOtherStorage)
{
	LLM_SCOPE_BYTAG(ControlRig_Hierarchy_Storage);
	if (&InOtherStorage == this)
	{
		return;
	}

	Reset();

	TransformsStorage = InOtherStorage.TransformsStorage;
	TransformsDirtyState = InOtherStorage.TransformsDirtyState;

	CurveStorage = InOtherStorage.CurveStorage;
	CurvesValueSetStorage = InOtherStorage.CurvesValueSetStorage;
	ChangedCurveIndices = InOtherStorage.ChangedCurveIndices;

	ElementComponents = InOtherStorage.ElementComponents;

	ElementMetadataStorage = InOtherStorage.ElementMetadataStorage;

	ReferenceGetWorldTransformDelegateStorage = InOtherStorage.ReferenceGetWorldTransformDelegateStorage;
	ElementSelectedStorage = InOtherStorage.ElementSelectedStorage;
	ElementMetadataIndexLookup = InOtherStorage.ElementMetadataIndexLookup;

	ElementParentConstraintsDataStorage = InOtherStorage.ElementParentConstraintsDataStorage;

	ElementControlSettingsDataStorage = InOtherStorage.ElementControlSettingsDataStorage;
	ParentWeightVersion = InOtherStorage.ParentWeightVersion;
	ResetPoseIsFilteredOut = InOtherStorage.ResetPoseIsFilteredOut;
}

int32 FRigHierarchyStorage::AddSelectedData(int32 InElementIndex, bool bInSelectedState)
{
	LLM_SCOPE_BYTAG(ControlRig_Hierarchy_Storage);
	const int32 SelectedIndex = ElementSelectedStorage.Add(bInSelectedState);
	check(SelectedIndex == InElementIndex);
	return SelectedIndex;
}

void FRigHierarchyStorage::RemoveSelectedData(int32 InElementIndex)
{
	check(ElementSelectedStorage.IsValidIndex(InElementIndex));
	ElementSelectedStorage.RemoveAt(InElementIndex);
}

int32 FRigHierarchyStorage::AddMetadataIndexData(int32 InElementIndex)
{
	LLM_SCOPE_BYTAG(ControlRig_Hierarchy_Storage);
	const int32 AddedIndex = ElementMetadataIndexLookup.Add(INDEX_NONE);
	check(AddedIndex == InElementIndex);
	return AddedIndex;
}

void FRigHierarchyStorage::RemoveMetadataIndexData(int32 InElementIndex)
{
	check(ElementMetadataIndexLookup.IsValidIndex(InElementIndex));
	int32 MetadataStorageIndex = ElementMetadataIndexLookup[InElementIndex];
	if (ElementMetadataStorage.IsValidIndex(MetadataStorageIndex))
	{
		// Free the FRigBaseMetadata* pointers before returning the slot to the freelist.
		ElementMetadataStorage[MetadataStorageIndex].Reset();
		ElementMetadataStorage.Deallocate(MetadataStorageIndex, nullptr);
	}
	ElementMetadataIndexLookup.RemoveAt(InElementIndex);
}

int32 FRigHierarchyStorage::AddRigReferenceGetWorldTransformDelegate(int32 InElementSubIndex)
{
	LLM_SCOPE_BYTAG(ControlRig_Hierarchy_Storage);
	const int32 SelectedSubIndex = ReferenceGetWorldTransformDelegateStorage.Add(FRigReferenceGetWorldTransformDelegate());
	check(SelectedSubIndex == InElementSubIndex);
	return SelectedSubIndex;
}

void FRigHierarchyStorage::RemoveRigReferenceGetWorldTransformDelegate(int32 InElementSubIndex)
{
	check(ReferenceGetWorldTransformDelegateStorage.IsValidIndex(InElementSubIndex));
	ReferenceGetWorldTransformDelegateStorage.Deallocate(InElementSubIndex);
}

void FRigHierarchyStorage::SetRigReferenceGetWorldTransformDelegate(int32 InElementSubIndex, const FRigReferenceGetWorldTransformDelegate& InGetWorldTransformDelegate)
{
	ReferenceGetWorldTransformDelegateStorage[InElementSubIndex] = InGetWorldTransformDelegate;
}

int32 FRigHierarchyStorage::AddElementParentConstraintsDataStorage()
{
	LLM_SCOPE_BYTAG(ControlRig_Hierarchy_Storage);
	const int32 StorageIndex = ElementParentConstraintsDataStorage.Add(TArray<FRigElementParentConstraintData>());
	check(StorageIndex != INDEX_NONE);
	return StorageIndex;
}

void FRigHierarchyStorage::RemoveElementParentConstraintsDataStorage(int32 InElementStorageIndex)
{
	check(ElementParentConstraintsDataStorage.IsValidIndex(InElementStorageIndex));
	ElementParentConstraintsDataStorage.Deallocate(InElementStorageIndex);
}

int32 FRigHierarchyStorage::AddElementControlSettingsData()
{
	LLM_SCOPE_BYTAG(ControlRig_Hierarchy_Storage);
	const int32 StorageIndex = ElementControlSettingsDataStorage.Add(FControlSettingsData());
	check(StorageIndex != INDEX_NONE);
	return StorageIndex;
}

void FRigHierarchyStorage::RemoveElementControlSettingsData(int32 InControlSettingsDataStorageIndex)
{
	check(ElementControlSettingsDataStorage.IsValidIndex(InControlSettingsDataStorageIndex));
	ElementControlSettingsDataStorage.Deallocate(InControlSettingsDataStorageIndex);
}

void FRigHierarchyStorage::CheckMemory() const
{
}
