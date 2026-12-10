// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Rigs/RigHierarchyElements.h"
#include "Rigs/RigHierarchy.h"
#include "Rigs/RigControlHierarchy.h"
#include "RigVMCore/RigVMExecuteContext.h"
#include "ControlRigObjectVersion.h"
#include "ControlRigGizmoLibrary.h"
#include "AnimationCoreLibrary.h"
#include "Containers/ArrayView.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RigHierarchyElements)


////////////////////////////////////////////////////////////////////////////////
// FRigBaseElement
////////////////////////////////////////////////////////////////////////////////

const FRigBaseElement::EElementIndex FRigBaseElement::ElementTypeIndex = BaseElement;


void FRigBaseElement::Serialize(FArchive& Ar, URigHierarchy* OwnerHierarchy, const FRigHierarchySerializationSettings& InSettings)
{
	Ar.UsingCustomVersion(FControlRigObjectVersion::GUID);

	if (Ar.IsLoading())
	{
		Load(Ar, OwnerHierarchy, InSettings);
	}
	else
	{
		Save(Ar, OwnerHierarchy, InSettings);
	}
}

void FRigBaseElement::Save(FArchive& Ar, URigHierarchy* OwnerHierarchy, const FRigHierarchySerializationSettings& InSettings)
{
	if(InSettings.SerializationPhase == FRigHierarchySerializationSettings::StaticData)
	{
		Ar << Key;
	}
}

void FRigBaseElement::Load(FArchive& Ar, URigHierarchy* OwnerHierarchy, const FRigHierarchySerializationSettings& InSettings)
{
	checkf(OwnerHierarchy != nullptr, TEXT("Loading should not happen on a rig element without an owner"));
	
	if(InSettings.SerializationPhase == FRigHierarchySerializationSettings::StaticData)
	{
		FRigElementKey LoadedKey;
	
		Ar << LoadedKey;

		ensure(LoadedKey.Type == Key.Type);
		Key = LoadedKey;

		ChildCacheIndex = INDEX_NONE;
		CachedNameString.Reset();

		if (Ar.CustomVer(FControlRigObjectVersion::GUID) >= FControlRigObjectVersion::HierarchyElementMetadata &&
			Ar.CustomVer(FControlRigObjectVersion::GUID) < FControlRigObjectVersion::RigHierarchyStoresElementMetadata)
		{
			static const UEnum* MetadataTypeEnum = StaticEnum<ERigMetadataType>();

			int32 MetadataNum = 0;
			Ar << MetadataNum;

			for(int32 MetadataIndex = 0; MetadataIndex < MetadataNum; MetadataIndex++)
			{
				FName MetadataName;
				FName MetadataTypeName;
				Ar << MetadataName;
				Ar << MetadataTypeName;

				const ERigMetadataType MetadataType = static_cast<ERigMetadataType>(MetadataTypeEnum->GetValueByName(MetadataTypeName));

				FRigBaseMetadata* Md = OwnerHierarchy->FindOrCreateMetadataForElement(this, MetadataName, MetadataType, false);
				Md->Serialize(Ar);
			}
		}
	}
}

void FRigBaseElement::InitializeFrom(FRigHierarchyTopology* InTopology, const URigHierarchy* InOtherHierarchy, const FRigBaseElement* InOtherElement)
{
	Key = InOtherElement->Key;
	// Dense indices, valid because FRigHierarchyTopology::CopyFrom is the only caller and copies the tables first.
	Index = InOtherElement->Index;
	SubIndex = InOtherElement->SubIndex;
	CreatedAtInstructionIndex = InOtherElement->CreatedAtInstructionIndex;
	SpawnIndex = InOtherElement->SpawnIndex;
	SpawnKeyIndex = InOtherElement->SpawnKeyIndex;
	ComponentStorageIndex = InOtherElement->ComponentStorageIndex;
}

void FRigBaseElement::CopyFrom(FRigHierarchyTopology* InTopology, const FRigHierarchyTopology* InOtherTopology, const FRigBaseElement* InOtherElement)
{
}

void FRigBaseElement::AllocateStorage(const FRigHierarchyTopology& InTopology, FRigHierarchyStorage& InStorage)
{
	// Add selected data storage for all types
	const int32 SelectedIndex = InStorage.AddSelectedData(GetIndex());
	check(SelectedIndex == GetIndex());
	InStorage.AddMetadataIndexData(GetIndex());
}

void FRigBaseElement::ReleaseStorage(const FRigHierarchyTopology& InTopology, FRigHierarchyStorage& InStorage)
{
	InStorage.RemoveSelectedData(GetIndex());
	InStorage.RemoveMetadataIndexData(GetIndex());
}

////////////////////////////////////////////////////////////////////////////////
// FRigTransformElement
////////////////////////////////////////////////////////////////////////////////

const FRigBaseElement::EElementIndex FRigTransformElement::ElementTypeIndex = TransformElement;

void FRigTransformElement::Save(FArchive& Ar, URigHierarchy* OwnerHierarchy, const FRigHierarchySerializationSettings& InSettings)
{
	Super::Save(Ar, OwnerHierarchy, InSettings);

	if(InSettings.SerializationPhase == FRigHierarchySerializationSettings::StaticData)
	{
		GetTransform().Save(Ar, OwnerHierarchy->GetRigHierarchyStorage(), InSettings, GetDirtyState());
	}
}

void FRigTransformElement::Load(FArchive& Ar, URigHierarchy* OwnerHierarchy, const FRigHierarchySerializationSettings& InSettings)
{
	Super::Load(Ar, OwnerHierarchy, InSettings);

	if(InSettings.SerializationPhase == FRigHierarchySerializationSettings::StaticData)
	{
		GetTransform().Load(Ar, OwnerHierarchy->GetRigHierarchyStorage(), InSettings, GetDirtyState());
	}
}

void FRigTransformElement::CopyPose(FRigHierarchyStorage& InStorage, const FRigHierarchyStorage& InOtherStorage, FRigBaseElement* InOther, bool bCurrent, bool bInitial, bool bWeights)
{
	Super::CopyPose(InStorage, InOtherStorage, InOther, bCurrent, bInitial, bWeights);

	if(FRigTransformElement* Other = Cast<FRigTransformElement>(InOther))
	{
		if(bCurrent)
		{
			GetTransform().Current.CopyFrom(InStorage, InOtherStorage, Other->GetTransform().Current);
			GetDirtyState().Current.CopyFrom(InStorage, InOtherStorage, Other->GetDirtyState().Current); 
		}
		if(bInitial)
		{
			GetTransform().Initial.CopyFrom(InStorage, InOtherStorage, Other->GetTransform().Initial);
			GetDirtyState().Initial.CopyFrom(InStorage, InOtherStorage, Other->GetDirtyState().Initial);
		}
	}
}


bool FRigTransformElement::IsElementDirty(const FRigHierarchyStorage& InStorage, ERigTransformType::Type InTransformType) const
{
	return PoseDirtyState.IsDirty(InStorage, InTransformType);
}

void FRigTransformElement::MarkElementDirty(FRigHierarchyStorage& InStorage, ERigTransformType::Type InTransformType)
{
	PoseDirtyState.MarkDirty(InStorage, InTransformType);
}

int32 FRigTransformElement::GetTransformIndex(ERigTransformStorageType::Type InStorageType, ERigTransformType::Type InTransformType) const
{
	int32 TransformIndex = INDEX_NONE;

	const FRigCurrentAndInitialTransform* Storage = nullptr;

	switch (InStorageType)
	{
		case ERigTransformStorageType::Pose:
		{
			Storage = &PoseStorage;
			break;
		}
		default:
		{
			checkNoEntry();
			break;
		}
	}

	if (Storage)
	{
		switch (InTransformType)
		{
			case ERigTransformType::InitialLocal:
			{
				TransformIndex = Storage->Initial.Local.GetStorageIndex();
				break;
			}
			case ERigTransformType::InitialGlobal:
			{
				TransformIndex = Storage->Initial.Global.GetStorageIndex();
				break;
			}
			case ERigTransformType::CurrentLocal:
			{
				TransformIndex = Storage->Current.Local.GetStorageIndex();
				break;
			}
			case ERigTransformType::CurrentGlobal:
			{
				TransformIndex = Storage->Current.Global.GetStorageIndex();
				break;
			}
			default:
			{
				checkNoEntry();
				break;
			}
		}
	}

	return TransformIndex;
}

void FRigTransformElement::CopyFrom(FRigHierarchyTopology* InTopology, const FRigHierarchyTopology* InOtherTopology, const FRigBaseElement* InOtherElement)
{
	Super::CopyFrom(InTopology, InOtherTopology, InOtherElement);

	const FRigTransformElement* SourceTransformElement = CastChecked<FRigTransformElement>(InOtherElement);

	// copy transform & dirty state storage indexes
	PoseStorage = SourceTransformElement->PoseStorage;
	PoseDirtyState = SourceTransformElement->PoseDirtyState;

	// copy elements to dirty
	ElementsToDirty.Reset();
	ElementsToDirty.Reserve(SourceTransformElement->ElementsToDirty.Num());

	for (int32 ElementToDirtyIndex = 0; ElementToDirtyIndex < SourceTransformElement->ElementsToDirty.Num(); ElementToDirtyIndex++)
	{
		const FElementToDirty& Source = SourceTransformElement->ElementsToDirty[ElementToDirtyIndex];
		FRigTransformElement* TargetTransformElement = Cast<FRigTransformElement>(InTopology->GetElement(Source.Element->Index));
		if (ensure(TargetTransformElement != nullptr))
		{
			const FElementToDirty Target(TargetTransformElement, Source.HierarchyDistance);
			ElementsToDirty.Add(Target);
			check(ElementsToDirty[ElementToDirtyIndex].Element->GetKey() == Source.Element->GetKey());
		}
	}
}

void FRigTransformElement::AllocateStorage(const FRigHierarchyTopology& InTopology, FRigHierarchyStorage& InStorage)
{
	Super::AllocateStorage(InTopology, InStorage);

	// Do not allocate if we have done a batch load
	if (PoseStorage.Initial.Local.StorageIndex == INDEX_NONE && PoseDirtyState.Initial.Local.StorageIndex == INDEX_NONE)
	{
		FRigHierarchyStorage::FTransformsStorage& ElementTransforms = InStorage.GetTransformsStorage();
		FRigHierarchyStorage::FTransformsDirtyStateStorage& ElementDirtyStates = InStorage.GetTransformsDirtyStateStorage();

		static constexpr const int32 NumTransforms = ERigTransformType::NumTransformTypes;

		const TArray<int32, TInlineAllocator<NumTransforms>> TransformIndices = ElementTransforms.Allocate<NumTransforms>(NumTransforms, FTransform::Identity);
		check(TransformIndices.Num() == NumTransforms);
		const TArray<int32, TInlineAllocator<NumTransforms>> DirtyStateIndices = ElementDirtyStates.Allocate<NumTransforms>(NumTransforms, false);
		check(DirtyStateIndices.Num() == NumTransforms);

		PoseStorage.SetIndices(TransformIndices);
		PoseDirtyState.SetIndices(DirtyStateIndices);
	}
}

void FRigTransformElement::ReleaseStorage(const FRigHierarchyTopology& InTopology, FRigHierarchyStorage& InStorage)
{
	Super::ReleaseStorage(InTopology, InStorage);

	FRigHierarchyStorage::FTransformsStorage& ElementTransforms = InStorage.GetTransformsStorage();
	FRigHierarchyStorage::FTransformsDirtyStateStorage& ElementDirtyStates = InStorage.GetTransformsDirtyStateStorage();

	ElementTransforms.Deallocate(TConstArrayView<int32>(PoseStorage.GetIndices()));
	ElementDirtyStates.Deallocate(TConstArrayView<int32>(PoseDirtyState.GetIndices()));
}


////////////////////////////////////////////////////////////////////////////////
// FRigSingleParentElement
////////////////////////////////////////////////////////////////////////////////

const FRigBaseElement::EElementIndex FRigSingleParentElement::ElementTypeIndex = SingleParentElement;

void FRigSingleParentElement::Save(FArchive& Ar, URigHierarchy* OwnerHierarchy, const FRigHierarchySerializationSettings& InSettings)
{
	Super::Save(Ar, OwnerHierarchy, InSettings);

	if(InSettings.SerializationPhase == FRigHierarchySerializationSettings::InterElementData)
	{
		FRigElementKey TmpParentKey = GetParentKey();
		Ar << TmpParentKey;
	}
}

void FRigSingleParentElement::Load(FArchive& Ar, URigHierarchy* OwnerHierarchy, const FRigHierarchySerializationSettings& InSettings)
{
	Super::Load(Ar, OwnerHierarchy, InSettings);

	if(InSettings.SerializationPhase == FRigHierarchySerializationSettings::InterElementData)
	{
		FRigElementKey TmpParentKey;
		Ar << TmpParentKey;

		if(TmpParentKey.IsValid())
		{
			SetParent(OwnerHierarchy->FindChecked<FRigTransformElement>(TmpParentKey));
		}
	}
}

void FRigSingleParentElement::CopyFrom(FRigHierarchyTopology* InTopology, const FRigHierarchyTopology* InOtherTopology, const FRigBaseElement* InOtherElement)
{
	Super::CopyFrom(InTopology, InOtherTopology, InOtherElement);
	const FRigElementKey ParentKey = CastChecked<const FRigSingleParentElement>(InOtherElement)->GetParentKey();
	ParentTransformElement = ParentKey.IsValid()
		? Cast<FRigTransformElement>(InTopology->FindElement(ParentKey))
		: nullptr;
}

////////////////////////////////////////////////////////////////////////////////
// FRigMultiParentElement
////////////////////////////////////////////////////////////////////////////////

const FRigBaseElement::EElementIndex FRigMultiParentElement::ElementTypeIndex = MultiParentElement;

void FRigMultiParentElement::Save(FArchive& Ar, URigHierarchy* OwnerHierarchy, const FRigHierarchySerializationSettings& InSettings)
{
	Super::Save(Ar, OwnerHierarchy, InSettings);

	TArray<FRigElementParentConstraintTopology>& ParentConstraintsTopology = GetParentConstraintsTopology();
	TArray<FRigElementParentConstraintData>& ParentConstraintsData = OwnerHierarchy->GetRigElementParentConstraintsData(this);

	if(InSettings.SerializationPhase == FRigHierarchySerializationSettings::StaticData)
	{
		int32 NumParents = ParentConstraintsTopology.Num();
		Ar << NumParents;
	}
	else if(InSettings.SerializationPhase == FRigHierarchySerializationSettings::InterElementData)
	{
		for(int32 ParentIndex = 0; ParentIndex < ParentConstraintsTopology.Num(); ParentIndex++)
		{
			ParentConstraintsTopology[ParentIndex].Save(Ar);
			ParentConstraintsData[ParentIndex].Save(Ar);
		}
	}
}

void FRigMultiParentElement::Load(FArchive& Ar, URigHierarchy* OwnerHierarchy, const FRigHierarchySerializationSettings& InSettings)
{
	Super::Load(Ar, OwnerHierarchy, InSettings);

	TArray<FRigElementParentConstraintTopology>& ParentConstraintsTopology = GetParentConstraintsTopology();
	TArray<FRigElementParentConstraintData>& ParentConstraintData = OwnerHierarchy->GetRigElementParentConstraintsData(this);

	if(InSettings.SerializationPhase == FRigHierarchySerializationSettings::StaticData)
	{
		if (Ar.CustomVer(FControlRigObjectVersion::GUID) < FControlRigObjectVersion::RemovedMultiParentParentCache)
		{
			FRigCurrentAndInitialTransform Parent;
			FRigCurrentAndInitialDirtyState DirtyState;
			Parent.Load(Ar, OwnerHierarchy->GetRigHierarchyStorage(), InSettings, DirtyState);
		}

		int32 NumParents = 0;
		Ar << NumParents;

		ParentConstraintsTopology.SetNum(NumParents);
		ParentConstraintData.SetNum(NumParents);
	}
	else if(InSettings.SerializationPhase == FRigHierarchySerializationSettings::InterElementData)
	{
		if (Ar.CustomVer(FControlRigObjectVersion::GUID) >= FControlRigObjectVersion::RigHierarchyTopology)
		{
			for(int32 ParentIndex = 0; ParentIndex < ParentConstraintsTopology.Num(); ParentIndex++)
			{
				ParentConstraintsTopology[ParentIndex].Load(Ar, OwnerHierarchy);
				ParentConstraintData[ParentIndex].Load(Ar);
				GetParentIndexLookup().Add(ParentConstraintsTopology[ParentIndex].GetParentElementKey(), ParentIndex);
			}
		}
		else
		{
			for(int32 ParentIndex = 0; ParentIndex < ParentConstraintsTopology.Num(); ParentIndex++)
			{
				FRigElementKey TmpParentKey;
				Ar << TmpParentKey;
				ensure(TmpParentKey.IsValid());

				ParentConstraintsTopology[ParentIndex].SetParent(OwnerHierarchy->FindChecked<FRigTransformElement>(TmpParentKey));
				ParentConstraintData[ParentIndex].SetCacheDirty();

				if (Ar.CustomVer(FControlRigObjectVersion::GUID) >= FControlRigObjectVersion::RigHierarchyMultiParentConstraints)
				{
					Ar << ParentConstraintData[ParentIndex].InitialWeight;
					Ar << ParentConstraintData[ParentIndex].CurrentWeight;
				}
				else
				{
					float InitialWeight = 0.f;
					Ar << InitialWeight;
					ParentConstraintData[ParentIndex].SetInitialWeight(FRigElementWeight(InitialWeight));

					float Weight = 0.f;
					Ar << Weight;
					ParentConstraintData[ParentIndex].SetCurrentWeight(FRigElementWeight(Weight));
				}

				if (Ar.CustomVer(FControlRigObjectVersion::GUID) < FControlRigObjectVersion::RigHierarchyParentContraintWithLabel)
				{
					ParentConstraintsTopology[ParentIndex].DisplayLabel = NAME_None;
				}
				else
				{
					Ar << ParentConstraintsTopology[ParentIndex].DisplayLabel;
				}

				GetParentIndexLookup().Add(TmpParentKey, ParentIndex);
			}
		}
	}
}

void FRigMultiParentElement::CopyFrom(FRigHierarchyTopology* InTopology, const FRigHierarchyTopology* InOtherTopology, const FRigBaseElement* InOtherElement)
{
	Super::CopyFrom(InTopology, InOtherTopology, InOtherElement);

	const FRigMultiParentElement* Source = CastChecked<FRigMultiParentElement>(InOtherElement);

	ConstraintsDataStorageIndex = Source->ConstraintsDataStorageIndex;

	ParentConstraintsTopologyStorage = Source->ParentConstraintsTopologyStorage;

	for (FRigElementParentConstraintTopology& Constraint : ParentConstraintsTopologyStorage)
	{
		const FRigElementKey& ParentKey = Constraint.GetParentElementKey();
		FRigTransformElement* ParentElement = Cast<FRigTransformElement>(InTopology->FindElement(ParentKey));
		ensure(ParentElement != nullptr);
		Constraint.SetParent(ParentElement);
	}

	ParentIndexLookup = Source->ParentIndexLookup;
}


void FRigMultiParentElement::AllocateStorage(const FRigHierarchyTopology& InTopology, FRigHierarchyStorage& InStorage)
{
	Super::AllocateStorage(InTopology, InStorage);

	ConstraintsDataStorageIndex = InStorage.AddElementParentConstraintsDataStorage();
	check(ConstraintsDataStorageIndex != INDEX_NONE);
}

void FRigMultiParentElement::ReleaseStorage(const FRigHierarchyTopology& InTopology, FRigHierarchyStorage& InStorage)
{
	Super::ReleaseStorage(InTopology, InStorage);

	InStorage.RemoveElementParentConstraintsDataStorage(ConstraintsDataStorageIndex);
}

void FRigMultiParentElement::CopyPose(FRigHierarchyStorage& InStorage, const FRigHierarchyStorage& InOtherStorage, FRigBaseElement* InOther, bool bCurrent, bool bInitial, bool bWeights)
{
	Super::CopyPose(InStorage, InOtherStorage, InOther, bCurrent, bInitial, bWeights);

	if(bWeights)
	{
		FRigMultiParentElement* Source = Cast<FRigMultiParentElement>(InOther);
		if(ensure(Source))
		{
			const TArray<FRigElementParentConstraintTopology>& ParentConstraintsTopology = GetParentConstraintsTopology();

			TArray<FRigElementParentConstraintData>& ParentConstraintsData = InStorage.GetRigElementParentConstraintsData(ConstraintsDataStorageIndex);
			const TArray<FRigElementParentConstraintTopology>& SourceParentConstraintsTopology = Source->GetParentConstraintsTopology();
			const TArray<FRigElementParentConstraintData>& SourceParentConstraintsData = InOtherStorage.GetRigElementParentConstraintsData(Source->ConstraintsDataStorageIndex);

			// Find the map between constraint indices
			TMap<int32, int32> ConstraintIndexToSourceConstraintIndex;
			for (int32 ConstraintIndex = 0; ConstraintIndex < ParentConstraintsTopology.Num(); ConstraintIndex++)
			{
				const FRigElementParentConstraintTopology& ParentConstraint = ParentConstraintsTopology[ConstraintIndex];
				int32 SourceConstraintIndex = SourceParentConstraintsTopology.IndexOfByPredicate([ParentConstraint](const FRigElementParentConstraintTopology& Constraint)
				{
					return Constraint.GetParentElementKey() == ParentConstraint.GetParentElementKey();
				});
				if (SourceConstraintIndex != INDEX_NONE)
				{
					ConstraintIndexToSourceConstraintIndex.Add(ConstraintIndex, SourceConstraintIndex);
				}
			}
			
			const int32 NumConstraints = ParentConstraintsData.Num();
			for (int32 ParentIndex = 0; ParentIndex < NumConstraints; ParentIndex++)
			{
				if (int32* SourceConstraintIndex = ConstraintIndexToSourceConstraintIndex.Find(ParentIndex))
				{
					ParentConstraintsData[ParentIndex].CopyPose(SourceParentConstraintsData[*SourceConstraintIndex], bCurrent, bInitial);
				}
				else
				{
					// Otherwise, reset the weights to 0
					if (bCurrent)
					{
						ParentConstraintsData[ParentIndex].CurrentWeight = 0.f;
					}
					if (bInitial)
					{
						ParentConstraintsData[ParentIndex].InitialWeight = 0.f;
					}
				}
			}
		}
	}
}

bool FRigMultiParentElement::IsElementDirty(const FRigHierarchyStorage& InStorage, ERigTransformType::Type InTransformType) const
{
	return PoseDirtyState.IsDirty(InStorage, InTransformType);
}

void FRigMultiParentElement::MarkElementDirty(FRigHierarchyStorage& InStorage, ERigTransformType::Type InTransformType)
{
	PoseDirtyState.MarkDirty(InStorage, InTransformType);
}


////////////////////////////////////////////////////////////////////////////////
// FRigBoneElement
////////////////////////////////////////////////////////////////////////////////
#if !UE_DETECT_DELEGATES_RACE_CONDITIONS // race detector increases mem footprint but is compiled out from test/shipping builds
static_assert(sizeof(FRigBoneElement) <= 736, "FRigBoneElement was optimized to fit into 736 bytes bin of MallocBinned3");
#endif

const FRigBaseElement::EElementIndex FRigBoneElement::ElementTypeIndex = BoneElement;

void FRigBoneElement::Save(FArchive& Ar, URigHierarchy* OwnerHierarchy, const FRigHierarchySerializationSettings& InSettings)
{
	Super::Save(Ar, OwnerHierarchy, InSettings);

	if(InSettings.SerializationPhase == FRigHierarchySerializationSettings::StaticData)
	{
		static const UEnum* BoneTypeEnum = StaticEnum<ERigBoneType>();
		FName TypeName = BoneTypeEnum->GetNameByValue((int64)BoneType);
		Ar << TypeName;
	}
}

void FRigBoneElement::Load(FArchive& Ar, URigHierarchy* OwnerHierarchy, const FRigHierarchySerializationSettings& InSettings)
{
	Super::Load(Ar, OwnerHierarchy, InSettings);

	if(InSettings.SerializationPhase == FRigHierarchySerializationSettings::StaticData)
	{
		static const UEnum* BoneTypeEnum = StaticEnum<ERigBoneType>();
		FName TypeName;
		Ar << TypeName;
		BoneType = (ERigBoneType)BoneTypeEnum->GetValueByName(TypeName);
	}
}

void FRigBoneElement::CopyFrom(FRigHierarchyTopology* InTopology, const FRigHierarchyTopology* InOtherTopology, const FRigBaseElement* InOtherElement)
{
	Super::CopyFrom(InTopology, InOtherTopology, InOtherElement);
	
	const FRigBoneElement* Source = CastChecked<FRigBoneElement>(InOtherElement);
	BoneType = Source->BoneType;
}

////////////////////////////////////////////////////////////////////////////////
// FRigNullElement
////////////////////////////////////////////////////////////////////////////////

const FRigBaseElement::EElementIndex FRigNullElement::ElementTypeIndex = NullElement;

////////////////////////////////////////////////////////////////////////////////
// FRigControlElement
////////////////////////////////////////////////////////////////////////////////

const FRigBaseElement::EElementIndex FRigControlElement::ElementTypeIndex = ControlElement;

void FRigControlElement::Save(FArchive& Ar, URigHierarchy* OwnerHierarchy, const FRigHierarchySerializationSettings& InSettings)
{
	Super::Save(Ar, OwnerHierarchy, InSettings);
	
	Ar.UsingCustomVersion(FControlRigObjectVersion::GUID);

	if(InSettings.SerializationPhase == FRigHierarchySerializationSettings::StaticData)
	{
		FRigHierarchyStorage& HierarchyStorage = OwnerHierarchy->GetRigHierarchyStorage();

		// Save only reads the topology -- use the const accessor to avoid the IsUnique() check in
		// GetMutableHierarchyControlSettingsTopology, which fires when FArchiveReplaceObjectRefBase
		// serializes a listening hierarchy whose topology is COW-shared (IsUnique() == false).
		const_cast<FControlSettingsTopology&>(OwnerHierarchy->GetControlSettingsTopology(this)).Save(Ar);
		OwnerHierarchy->GetControlSettingsData(this).Save(Ar);

		GetOffsetTransform().Save(Ar, HierarchyStorage, InSettings, GetOffsetDirtyState());
		GetShapeTransform().Save(Ar, HierarchyStorage, InSettings, GetShapeDirtyState());

		PreferredEulerAngles.Save(Ar);
	}
}

void FRigControlElement::Load(FArchive& Ar, URigHierarchy* OwnerHierarchy, const FRigHierarchySerializationSettings& InSettings)
{
	Super::Load(Ar, OwnerHierarchy, InSettings);

	Ar.UsingCustomVersion(FControlRigObjectVersion::GUID);

	if(InSettings.SerializationPhase == FRigHierarchySerializationSettings::StaticData)
	{
		FRigHierarchyStorage& HierarchyStorage = OwnerHierarchy->GetRigHierarchyStorage();

		if (Ar.CustomVer(FControlRigObjectVersion::GUID) < FControlRigObjectVersion::RigHierarchyTopology)
		{
			FRigControlSettings TmpSettings;
			TmpSettings.Load(Ar);

			OwnerHierarchy->GetMutableHierarchyControlSettingsTopology(this).CopyFrom(TmpSettings);
			OwnerHierarchy->GetControlSettingsData(this).CopyFrom(TmpSettings);
		}
		else
		{
			OwnerHierarchy->GetMutableHierarchyControlSettingsTopology(this).Load(Ar);
			OwnerHierarchy->GetControlSettingsData(this).Load(Ar);
		}

		GetOffsetTransform().Load(Ar, HierarchyStorage, InSettings, GetOffsetDirtyState());
		GetShapeTransform().Load(Ar, HierarchyStorage, InSettings, GetShapeDirtyState());

	if (Ar.CustomVer(FControlRigObjectVersion::GUID) >= FControlRigObjectVersion::PreferredEulerAnglesForControls)
	{
			PreferredEulerAngles.Load(Ar);
	}
	else
	{
			PreferredEulerAngles.Reset();
	}
		PreferredEulerAngles.SetRotationOrder(TopologyControlSettings.PreferredRotationOrder);
	}
}

const FName& FRigControlElement::GetDisplayName() const
{
	if (!TopologyControlSettings.DisplayName.IsNone())
	{
		return TopologyControlSettings.DisplayName;
	}
	return FRigMultiParentElement::GetDisplayName();
}

void FRigControlElement::CopyFrom(FRigHierarchyTopology* InTopology, const FRigHierarchyTopology* InOtherTopology, const FRigBaseElement* InOtherElement)
{
	Super::CopyFrom(InTopology, InOtherTopology, InOtherElement);

	const FRigControlElement* Source = CastChecked<FRigControlElement>(InOtherElement);
	
	OffsetStorage = Source->OffsetStorage;
	OffsetDirtyState = Source->OffsetDirtyState;
	ShapeStorage = Source->ShapeStorage;
	ShapeDirtyState = Source->ShapeDirtyState;

	TopologyControlSettings = Source->TopologyControlSettings;
	PreferredEulerAngles = Source->PreferredEulerAngles;

	ControlSettingsDataStorageIndex = Source->ControlSettingsDataStorageIndex;
}

void FRigControlElement::CopyPose(FRigHierarchyStorage& InStorage, const FRigHierarchyStorage& InOtherStorage, FRigBaseElement* InOther, bool bCurrent, bool bInitial, bool bWeights)
{
	Super::CopyPose(InStorage, InOtherStorage, InOther, bCurrent, bInitial, bWeights);
	
	if(FRigControlElement* Other = Cast<FRigControlElement>(InOther))
	{
		if(bCurrent)
		{			
			GetOffsetTransform().Current.CopyFrom(InStorage, InOtherStorage, Other->GetOffsetTransform().Current);
			GetOffsetDirtyState().Current.CopyFrom(InStorage, InOtherStorage, Other->GetOffsetDirtyState().Current);
			GetShapeTransform().Current.CopyFrom(InStorage, InOtherStorage, Other->GetShapeTransform().Current);
			GetShapeDirtyState().Current.CopyFrom(InStorage, InOtherStorage, Other->GetShapeDirtyState().Current);
			PreferredEulerAngles.SetAngles(Other->PreferredEulerAngles.GetAngles(false), false);
		}
		if(bInitial)
		{
			GetOffsetTransform().Initial.CopyFrom(InStorage, InOtherStorage, Other->GetOffsetTransform().Initial);
			GetOffsetDirtyState().Initial.CopyFrom(InStorage, InOtherStorage, Other->GetOffsetDirtyState().Initial);
			GetShapeTransform().Initial.CopyFrom(InStorage, InOtherStorage, Other->GetShapeTransform().Initial);
			GetShapeDirtyState().Initial.CopyFrom(InStorage, InOtherStorage, Other->GetShapeDirtyState().Initial);
			PreferredEulerAngles.SetAngles(Other->PreferredEulerAngles.GetAngles(true), true);
		}
	}
}

bool FRigControlElement::IsElementDirty(const FRigHierarchyStorage& InStorage, ERigTransformType::Type InTransformType) const
{
	if (IsAnimationChannel())
	{
		// animation channels never dirty their local value
		InTransformType = ERigTransformType::MakeGlobal(InTransformType);
	}

	if (ERigTransformType::IsGlobal(InTransformType))
	{
		// Returns true only when all three dirty flags are set. Used by the dirty propagation
		// loop to short-circuit when the element is already fully dirty -- using && ensures
		// propagation stops only once every component (offset, pose, shape) is known-dirty,
		// so no component can be missed by a partially-completed propagation pass.
		return (GetOffsetDirtyState().IsDirty(InStorage, InTransformType)
			&& GetDirtyState().IsDirty(InStorage, InTransformType)
			&& GetShapeDirtyState().IsDirty(InStorage, InTransformType));
	}

	return PoseDirtyState.IsDirty(InStorage, InTransformType);
}

void FRigControlElement::MarkElementDirty(FRigHierarchyStorage& InStorage, ERigTransformType::Type InTransformType)
{
	const ERigTransformType::Type GlobalType = ERigTransformType::MakeGlobal(InTransformType);

	if (IsAnimationChannel())
	{
		// animation channels never dirty their local value
		InTransformType = GlobalType;
	}

	PoseDirtyState.MarkDirty(InStorage, InTransformType);
	GetOffsetDirtyState().MarkDirty(InStorage, GlobalType);
	GetShapeDirtyState().MarkDirty(InStorage, GlobalType);
}

void FRigControlElement::AllocateStorage(const FRigHierarchyTopology& InTopology, FRigHierarchyStorage& InStorage)
{
	Super::AllocateStorage(InTopology, InStorage);

	// do not allocate transforms if we have done a batch load
	if (OffsetStorage.Initial.Local.StorageIndex == INDEX_NONE && OffsetDirtyState.Initial.Local.StorageIndex == INDEX_NONE)
	{
		FRigHierarchyStorage::FTransformsStorage& ElementTransforms = InStorage.GetTransformsStorage();
		FRigHierarchyStorage::FTransformsDirtyStateStorage& ElementDirtyStates = InStorage.GetTransformsDirtyStateStorage();

		static constexpr const int32 NumTransforms = ERigTransformType::NumTransformTypes * 2;

		const TArray<int32, TInlineAllocator<NumTransforms>> TransformIndices = ElementTransforms.Allocate<NumTransforms>(NumTransforms, FTransform::Identity);
		check(TransformIndices.Num() == NumTransforms);
		const TArray<int32, TInlineAllocator<NumTransforms>> DirtyStateIndices = ElementDirtyStates.Allocate<NumTransforms>(NumTransforms, false);
		check(DirtyStateIndices.Num() == NumTransforms);

		static constexpr int32 N = ERigTransformType::NumTransformTypes;
		OffsetStorage.SetIndices(TConstArrayView<int32>(TransformIndices).Slice(0, N));
		ShapeStorage.SetIndices(TConstArrayView<int32>(TransformIndices).Slice(N, N));
		OffsetDirtyState.SetIndices(TConstArrayView<int32>(DirtyStateIndices).Slice(0, N));
		ShapeDirtyState.SetIndices(TConstArrayView<int32>(DirtyStateIndices).Slice(N, N));
	}

	ControlSettingsDataStorageIndex = InStorage.AddElementControlSettingsData();
	check(ControlSettingsDataStorageIndex != INDEX_NONE);
}

void FRigControlElement::ReleaseStorage(const FRigHierarchyTopology& InTopology, FRigHierarchyStorage& InStorage)
{
	Super::ReleaseStorage(InTopology, InStorage);

	InStorage.RemoveElementControlSettingsData(ControlSettingsDataStorageIndex);

	FRigHierarchyStorage::FTransformsStorage& ElementTransforms = InStorage.GetTransformsStorage();
	FRigHierarchyStorage::FTransformsDirtyStateStorage& ElementDirtyStates = InStorage.GetTransformsDirtyStateStorage();

	ElementTransforms.Deallocate(TConstArrayView<int32>(OffsetStorage.GetIndices()));
	ElementTransforms.Deallocate(TConstArrayView<int32>(ShapeStorage.GetIndices()));
	ElementDirtyStates.Deallocate(TConstArrayView<int32>(OffsetDirtyState.GetIndices()));
	ElementDirtyStates.Deallocate(TConstArrayView<int32>(ShapeDirtyState.GetIndices()));
}

int32 FRigControlElement::GetTransformIndex(ERigTransformStorageType::Type InStorageType, ERigTransformType::Type InTransformType) const
{
	int32 TransformIndex = INDEX_NONE;

	const FRigCurrentAndInitialTransform* Storage = nullptr;

	switch (InStorageType)
	{
		case ERigTransformStorageType::Pose:
		{
			Storage = &PoseStorage;
			break;
		}
		case ERigTransformStorageType::Offset:
		{
			Storage = &OffsetStorage;
			break;
		}
		case ERigTransformStorageType::Shape:
		{
			Storage = &ShapeStorage;
			break;
		}
		default:
		{
			checkNoEntry();
			break;
		}
	}

	if (Storage)
	{
		switch (InTransformType)
		{
			case ERigTransformType::InitialLocal:
			{
				TransformIndex = Storage->Initial.Local.GetStorageIndex();
				break;
			}
			case ERigTransformType::InitialGlobal:
			{
				TransformIndex = Storage->Initial.Global.GetStorageIndex();
				break;
			}
			case ERigTransformType::CurrentLocal:
			{
				TransformIndex = Storage->Current.Local.GetStorageIndex();
				break;
			}
			case ERigTransformType::CurrentGlobal:
			{
				TransformIndex = Storage->Current.Global.GetStorageIndex();
				break;
			}
			default:
			{
				checkNoEntry();
				break;
			}
		}
	}

	return TransformIndex;
}


////////////////////////////////////////////////////////////////////////////////
// FRigCurveElement
////////////////////////////////////////////////////////////////////////////////

const FRigBaseElement::EElementIndex FRigCurveElement::ElementTypeIndex = CurveElement;

void FRigCurveElement::Save(FArchive& Ar, URigHierarchy* OwnerHierarchy, const FRigHierarchySerializationSettings& InSettings)
{
	Super::Save(Ar, OwnerHierarchy, InSettings);

	if(InSettings.SerializationPhase == FRigHierarchySerializationSettings::StaticData)
	{
		const FRigHierarchyStorage& HierarchyStorage = OwnerHierarchy->GetRigHierarchyStorage();

		float Value = Get(HierarchyStorage);
		bool bIsValueSet = IsValueSet(HierarchyStorage);
		Ar << bIsValueSet;
		Ar << Value;
	}
}

void FRigCurveElement::Load(FArchive& Ar, URigHierarchy* OwnerHierarchy, const FRigHierarchySerializationSettings& InSettings)
{
	Super::Load(Ar, OwnerHierarchy, InSettings);

	if(InSettings.SerializationPhase == FRigHierarchySerializationSettings::StaticData)
	{
		bool bIsValueSet = true;
		if (Ar.CustomVer(FControlRigObjectVersion::GUID) >= FControlRigObjectVersion::CurveElementValueStateFlag)
		{
			Ar << bIsValueSet;
		}

		float Value = 0.f;
		Ar << Value;

		Set(OwnerHierarchy->GetRigHierarchyStorage(), Value, bIsValueSet);
	}
}

void FRigCurveElement::CopyPose(FRigHierarchyStorage& InStorage, const FRigHierarchyStorage& InOtherStorage, FRigBaseElement* InOther, bool bCurrent, bool bInitial, bool bWeights)
{
	Super::CopyPose(InStorage, InOtherStorage, InOther, bCurrent, bInitial, bWeights);
	
	if(const FRigCurveElement* Other = Cast<FRigCurveElement>(InOther))
	{
		Set(InStorage, Other->Get(InOtherStorage), Other->IsValueSet(InOtherStorage));
	}
}

const float& FRigCurveElement::Get(const FRigHierarchyStorage& InStorage) const
{
	const FRigHierarchyStorage::FCurvesStorage& CurveStorage = InStorage.GetCurvesStorage();
	if(CurveStorage.IsValidIndex(StorageIndex))
	{
		return CurveStorage[StorageIndex];
	}
	ensure(false);
	static constexpr float DefaultCurve = 0.f;
	return DefaultCurve;
}

void FRigCurveElement::Set(FRigHierarchyStorage& InStorage, const float& InValue, bool bInValueIsSet)
{
	FRigHierarchyStorage::FCurvesStorage& CurveStorage = InStorage.GetCurvesStorage();
	FRigHierarchyStorage::FCurvesValueSetStorage& CurvesValueSetStorage = InStorage.GetCurvesValueSetStorage();

	if(CurveStorage.IsValidIndex(StorageIndex) && CurvesValueSetStorage.IsValidIndex(StorageIndex))
	{
		CurveStorage[StorageIndex] = InValue;
		CurvesValueSetStorage[StorageIndex] = bInValueIsSet;
	}
}

bool FRigCurveElement::IsValueSet(const FRigHierarchyStorage& InStorage) const
{
	const FRigHierarchyStorage::FCurvesValueSetStorage& CurvesValueSetStorage = InStorage.GetCurvesValueSetStorage();
	if (CurvesValueSetStorage.IsValidIndex(StorageIndex))
	{
		return CurvesValueSetStorage[StorageIndex];
	}
	ensure(false);
	return false;
}

void FRigCurveElement::SetValueIsSet(FRigHierarchyStorage& InStorage, bool bInValueIsSet)
{
	FRigHierarchyStorage::FCurvesValueSetStorage& CurvesValueSetStorage = InStorage.GetCurvesValueSetStorage();
	if (CurvesValueSetStorage.IsValidIndex(StorageIndex))
	{
		CurvesValueSetStorage[StorageIndex] = bInValueIsSet;
	}
}

void FRigCurveElement::AllocateStorage(const FRigHierarchyTopology& InTopology, FRigHierarchyStorage& InStorage)
{
	Super::AllocateStorage(InTopology, InStorage);

	// Do not allocate curves if we have done a batch load	
	if (StorageIndex == INDEX_NONE)
	{
		FRigHierarchyStorage::FCurvesStorage& ElementCurves = InStorage.GetCurvesStorage();
		FRigHierarchyStorage::FCurvesValueSetStorage& CurvesValueSetStorage = InStorage.GetCurvesValueSetStorage();

		const TArray<int32, TInlineAllocator<NUM_CURVES>> CurveIndices = ElementCurves.Allocate<NUM_CURVES>(NUM_CURVES, 0.f);
		check(CurveIndices.Num() == NUM_CURVES);
		const TArray<int32, TInlineAllocator<NUM_CURVES>> CurveIsValueSetIndices = CurvesValueSetStorage.Allocate<NUM_CURVES>(NUM_CURVES, 0.f);
		check(CurveIsValueSetIndices.Num() == NUM_CURVES);

		static_assert(NUM_CURVES == 1);
		check(CurveIsValueSetIndices[0] == CurveIndices[0]);

		StorageIndex = CurveIndices[0];
	}
}

void FRigCurveElement::ReleaseStorage(const FRigHierarchyTopology& InTopology, FRigHierarchyStorage& InStorage)
{
	Super::ReleaseStorage(InTopology, InStorage);

	FRigHierarchyStorage::FCurvesStorage& InCurves = InStorage.GetCurvesStorage();
	FRigHierarchyStorage::FCurvesValueSetStorage& InCurvesValueSetStorage = InStorage.GetCurvesValueSetStorage();

	// Capture before the first Deallocate -- Deallocate(int32&) zeroes its argument,
	// so the second call would see INDEX_NONE and skip freeing the value-set slot.
	const int32 IndexToFree = StorageIndex;
	InCurves.Deallocate(IndexToFree);
	InCurvesValueSetStorage.Deallocate(IndexToFree);
	StorageIndex = INDEX_NONE;
}

void FRigCurveElement::CopyFrom(FRigHierarchyTopology* InTopology, const FRigHierarchyTopology* InOtherTopology, const FRigBaseElement* InOtherElement)
{
	Super::CopyFrom(InTopology, InOtherTopology, InOtherElement);
	
	const FRigCurveElement* OtherCurve = CastChecked<FRigCurveElement>(InOtherElement);
	StorageIndex = OtherCurve->StorageIndex;
}

////////////////////////////////////////////////////////////////////////////////
// FRigReferenceElement
////////////////////////////////////////////////////////////////////////////////

const FRigBaseElement::EElementIndex FRigReferenceElement::ElementTypeIndex = ReferenceElement;

void FRigReferenceElement::Save(FArchive& Ar, URigHierarchy* OwnerHierarchy, const FRigHierarchySerializationSettings& InSettings)
{
	Super::Save(Ar, OwnerHierarchy, InSettings);
}

void FRigReferenceElement::Load(FArchive& Ar, URigHierarchy* OwnerHierarchy, const FRigHierarchySerializationSettings& InSettings)
{
	Super::Load(Ar, OwnerHierarchy, InSettings);
}

void FRigReferenceElement::AllocateStorage(const FRigHierarchyTopology& InTopology, FRigHierarchyStorage& InStorage)
{
	Super::AllocateStorage(InTopology, InStorage);

	// Add GetWorldTransform Delegate to the storage
	const int32 GetWorldTransformDelegateIndex = InStorage.AddRigReferenceGetWorldTransformDelegate(GetSubIndex());
	check(GetWorldTransformDelegateIndex == GetSubIndex());
}

void FRigReferenceElement::ReleaseStorage(const FRigHierarchyTopology& InTopology, FRigHierarchyStorage& InStorage)
{
	Super::ReleaseStorage(InTopology, InStorage);

	InStorage.RemoveRigReferenceGetWorldTransformDelegate(GetSubIndex());
}


////////////////////////////////////////////////////////////////////////////////
// FRigConnectorElement
////////////////////////////////////////////////////////////////////////////////

const FRigBaseElement::EElementIndex FRigConnectorElement::ElementTypeIndex = ConnectorElement;

void FRigConnectorElement::Save(FArchive& Ar, URigHierarchy* OwnerHierarchy, const FRigHierarchySerializationSettings& InSettings)
{
	Super::Save(Ar, OwnerHierarchy, InSettings);

	if(InSettings.SerializationPhase == FRigHierarchySerializationSettings::StaticData)
	{
		Settings.Save(Ar);
	}
}

void FRigConnectorElement::Load(FArchive& Ar, URigHierarchy* OwnerHierarchy, const FRigHierarchySerializationSettings& InSettings)
{
	Super::Load(Ar, OwnerHierarchy, InSettings);

	if(InSettings.SerializationPhase == FRigHierarchySerializationSettings::StaticData)
	{
		Settings.Load(Ar);
	}
}

FRigConnectorState FRigConnectorElement::GetConnectorState(const URigHierarchy* InHierarchy) const
{
	FRigConnectorState State;
	State.Name = Key.Name;
	State.ResolvedTarget = InHierarchy->GetResolvedTarget(Key);
	State.Settings = Settings;
	return State;
}

void FRigConnectorElement::CopyFrom(FRigHierarchyTopology* InTopology, const FRigHierarchyTopology* InOtherTopology, const FRigBaseElement* InOtherElement)
{
	Super::CopyFrom(InTopology, InOtherTopology, InOtherElement);
	
	const FRigConnectorElement* Source = CastChecked<FRigConnectorElement>(InOtherElement);
	Settings = Source->Settings;
}


////////////////////////////////////////////////////////////////////////////////
// FRigSocketElement
////////////////////////////////////////////////////////////////////////////////

FRigSocketState::FRigSocketState()
	: Name(NAME_None)
	, InitialLocalTransform(FTransform::Identity)
	, Color(FRigSocketElement::SocketDefaultColor)
{
}

const FRigBaseElement::EElementIndex FRigSocketElement::ElementTypeIndex = SocketElement;
const FName FRigSocketElement::ColorMetaName = TEXT("SocketColor");
const FName FRigSocketElement::DescriptionMetaName = TEXT("SocketDescription");
const FName FRigSocketElement::DesiredParentMetaName = TEXT("SocketDesiredParent");
const FLinearColor FRigSocketElement::SocketDefaultColor = FLinearColor::White;

void FRigSocketElement::Save(FArchive& Ar, URigHierarchy* OwnerHierarchy, const FRigHierarchySerializationSettings& InSettings)
{
	Super::Save(Ar, OwnerHierarchy, InSettings);

	if (InSettings.SerializationPhase == FRigHierarchySerializationSettings::StaticData)
	{
		Settings.Save(Ar);
	}
}

void FRigSocketElement::Load(FArchive& Ar, URigHierarchy* OwnerHierarchy, const FRigHierarchySerializationSettings& InSettings)
{
	Super::Load(Ar, OwnerHierarchy, InSettings);

	if (InSettings.SerializationPhase == FRigHierarchySerializationSettings::StaticData)
	{
		if (Ar.CustomVer(FControlRigObjectVersion::GUID) >= FControlRigObjectVersion::RigHierarchySocketSettings)
		{
			Settings.Load(Ar);
		}
	}
}

FRigSocketState FRigSocketElement::GetSocketState(const URigHierarchy* InHierarchy) const
{
	FRigSocketState State;
	State.Name = GetFName();
	State.Parent = InHierarchy->GetRigElementKeyMetadata(GetKey(), DesiredParentMetaName, FRigElementKey());
	if(!State.Parent.IsValid())
	{
		State.Parent = InHierarchy->GetFirstParent(GetKey());
	}
	State.InitialLocalTransform = InHierarchy->GetInitialLocalTransform(GetIndex());
	State.Color = GetColor(InHierarchy);
	State.Description = GetDescription(InHierarchy);
	return State;
}

FLinearColor FRigSocketElement::GetColor(const URigHierarchy* InHierarchy) const
{
	return InHierarchy->GetLinearColorMetadata(GetKey(), ColorMetaName, SocketDefaultColor);
}

void FRigSocketElement::SetColor(const FLinearColor& InColor, URigHierarchy* InHierarchy, bool bNotify)
{
	if(InHierarchy->GetLinearColorMetadata(GetKey(), ColorMetaName, SocketDefaultColor).Equals(InColor))
	{
		return;
	}
	InHierarchy->SetLinearColorMetadata(GetKey(), ColorMetaName, InColor);
	InHierarchy->PropagateMetadata(GetKey(), ColorMetaName, bNotify);
	if(bNotify)
	{
		InHierarchy->Notify(ERigHierarchyNotification::SocketColorChanged, this);
	}
}

FString FRigSocketElement::GetDescription(const URigHierarchy* InHierarchy) const
{
	const FName Description = InHierarchy->GetNameMetadata(GetKey(), DescriptionMetaName, NAME_None);
	if(Description.IsNone())
	{
		return FString();
	}
	return Description.ToString();
}

void FRigSocketElement::SetDescription(const FString& InDescription, URigHierarchy* InHierarchy, bool bNotify)
{
	const FName Description = InDescription.IsEmpty() ? FName(NAME_None) : *InDescription;
	if(InHierarchy->GetNameMetadata(GetKey(), DescriptionMetaName, NAME_None).IsEqual(Description, ENameCase::CaseSensitive))
	{
		return;
	}
	InHierarchy->SetNameMetadata(GetKey(), DescriptionMetaName, *InDescription);
	InHierarchy->PropagateMetadata(this, DescriptionMetaName, bNotify);
	if(bNotify)
	{
		InHierarchy->Notify(ERigHierarchyNotification::SocketDescriptionChanged, this);
	}
}

void FRigSocketElement::CopyFrom(FRigHierarchyTopology* InTopology, const FRigHierarchyTopology* InOtherTopology, const FRigBaseElement* InOtherElement)
{
	Super::CopyFrom(InTopology, InOtherTopology, InOtherElement);

	Settings = CastChecked<FRigSocketElement>(InOtherElement)->Settings;
}

