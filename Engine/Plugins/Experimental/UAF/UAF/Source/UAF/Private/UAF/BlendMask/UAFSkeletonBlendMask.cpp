// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/BlendMask/UAFSkeletonBlendMask.h"

#if WITH_EDITOR
#include "Animation/Skeleton.h"
#include "SkeletonHierarchyTableType.h"
#include "UObject/AssetRegistryTagsContext.h"
#include "UObject/NoExportTypes.h"
#include "UObject/ObjectSaveContext.h"
#include "StructUtils/InstancedStruct.h"
#include "Misc/Optional.h"
#endif // WITH_EDITOR

#include "UAF/Attributes/EngineAttributes.h"
#include "UAF/BlendMask/PerValueWeightUtils.h"
#include "UAF/ValueRuntime/AttributeMappingKey.h"
#include "UAF/ValueRuntime/BoundValueMap.h"
#include "UAF/ValueRuntime/ValueBundle.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFBlendMask)

#if WITH_EDITOR

void UUAFSkeletonBlendMask::BeginDestroy()
{
	if (Skeleton && !IsTemplate())
	{
		Skeleton->UnregisterOnSkeletonHierarchyChanged(this);
	}

	Super::BeginDestroy();
}

void UUAFSkeletonBlendMask::HandleSkeletonHierarchyChanged()
{
	UpdateHierarchy();
	UpdateCachedData();
}

void UUAFSkeletonBlendMask::UpdateHierarchy()
{
	/* Skeleton hierarchy tables take a snapshot of the currently bound skeleton's hierarchy.
	 *  When the skeleton hierarchy changes and this function is called we do the following:
	 *		1. Make a note of all the bone table entries with overridden values.
	 *		2. Make a note of all the curves and attributes in the table and their location in the hierarchy.
	 *		3. Clear the hierarchy table contents
	 *		4. Reconstruct the bone hierarchy using the new skeleton hierarchy and insert the old blend values 
	 *		   for the old overridden bones.
	 *		5. Reconstruct the curves and attributes hierarchy.
	 */

	if (!Table)
	{
		return;
	}

	const FHierarchyTable_TableType_Skeleton& Metadata = Table->GetTableMetadata<FHierarchyTable_TableType_Skeleton>();
	SetSkeleton(Metadata.Skeleton);

	const FReferenceSkeleton& RefSkeleton = GetSkeleton()->GetReferenceSkeleton();
	const int32 BoneCount = RefSkeleton.GetNum();

	struct FCurveAttributeBlendData
	{
		bool bIsCurve;
		FName Identifier;
		FName ParentIdentifier;
		TOptional<FInstancedStruct> Payload;
	};

	TMap<FName, FInstancedStruct> BoneData;
	TArray<FCurveAttributeBlendData> CurveAndAttributeData;
	{
		for (const FHierarchyTableEntryData& TableEntry : Table->GetTableData())
		{
			const auto& EntryMetadata = TableEntry.GetMetadata<FHierarchyTable_TablePayloadType_Skeleton>();
			if (EntryMetadata.EntryType == ESkeletonHierarchyTable_TablePayloadEntryType::Bone)
			{
				if (TableEntry.IsOverridden())
				{
					BoneData.Add(TableEntry.Identifier, TableEntry.GetPayload().GetValue());
				}
			}
			if (EntryMetadata.EntryType == ESkeletonHierarchyTable_TablePayloadEntryType::Curve)
			{
				check(TableEntry.HasParent()); // Curves must be parented
				const int32 ParentIndex = TableEntry.Parent;

				const FHierarchyTableEntryData* ParentEntry = Table->GetTableEntry(ParentIndex);
				check(ParentEntry);

				CurveAndAttributeData.Add({ true, TableEntry.Identifier, ParentEntry->Identifier, TableEntry.GetPayload() });
			}
			else if (EntryMetadata.EntryType == ESkeletonHierarchyTable_TablePayloadEntryType::Attribute)
			{
				check(TableEntry.HasParent()); // Attributes must be parented
				const int32 ParentIndex = TableEntry.Parent;

				const FHierarchyTableEntryData* ParentEntry = Table->GetTableEntry(ParentIndex);
				check(ParentEntry);

				CurveAndAttributeData.Add({ false, TableEntry.Identifier, ParentEntry->Identifier, TableEntry.GetPayload() });
			}
		}
	}

	Table->EmptyTable();

	// Re-add bone data
	{
		FInstancedStruct DefaultTablePayload;
		DefaultTablePayload.InitializeAs<FHierarchyTable_TablePayloadType_Skeleton>();
		DefaultTablePayload.GetMutable<FHierarchyTable_TablePayloadType_Skeleton>().EntryType = ESkeletonHierarchyTable_TablePayloadEntryType::Bone;

		for (int32 BoneIndex = 0; BoneIndex < BoneCount; ++BoneIndex)
		{
			const FName BoneName = RefSkeleton.GetBoneName(BoneIndex);

			FHierarchyTableEntryData EntryData;
			EntryData.Parent = RefSkeleton.GetParentIndex(BoneIndex);
			EntryData.Identifier = BoneName;
			EntryData.TablePayload = DefaultTablePayload;
			EntryData.OwnerTable = Table;

			if (BoneData.Contains(BoneName))
			{
				EntryData.Payload = BoneData[BoneName];
			}
			else
			{
				EntryData.Payload = (BoneIndex == 0) ? Table->CreateDefaultValue() : TOptional<FInstancedStruct>();
			}

			Table->AddEntry(EntryData);
		}
	}

	// Re-add curve and attribute data
	{
		FInstancedStruct DefaultTablePayload_Curve;
		DefaultTablePayload_Curve.InitializeAs<FHierarchyTable_TablePayloadType_Skeleton>();
		DefaultTablePayload_Curve.GetMutable<FHierarchyTable_TablePayloadType_Skeleton>().EntryType = ESkeletonHierarchyTable_TablePayloadEntryType::Curve;

		FInstancedStruct DefaultTablePayload_Attribute;
		DefaultTablePayload_Attribute.InitializeAs<FHierarchyTable_TablePayloadType_Skeleton>();
		DefaultTablePayload_Attribute.GetMutable<FHierarchyTable_TablePayloadType_Skeleton>().EntryType = ESkeletonHierarchyTable_TablePayloadEntryType::Attribute;

		for (const FCurveAttributeBlendData& Entry : CurveAndAttributeData)
		{
			const FHierarchyTableEntryData* const ParentEntry = Table->GetTableEntry(Entry.ParentIdentifier);
			if (ParentEntry)
			{
				FHierarchyTableEntryData EntryData;
				EntryData.Identifier = Entry.Identifier;
				EntryData.Parent = Table->GetTableEntryIndex(ParentEntry->Identifier);
				EntryData.TablePayload = Entry.bIsCurve ? DefaultTablePayload_Curve : DefaultTablePayload_Attribute;
				EntryData.OwnerTable = Table;
				EntryData.Payload = Entry.Payload;

				Table->AddEntry(EntryData);
			}
			else
			{
				// This curve/attribute was attached to a parent that no longer exists
			}
		}
	}

	Table->RegenerateEntriesGuid();
}

void UUAFSkeletonBlendMask::UpdateCachedData()
{
	CachedBlendProfileData.Reset();

	if (Table)
	{
		CachedBlendProfileData.Init(Table, EBlendProfileMode::BlendMask);

		const FHierarchyTable_TableType_Skeleton& Metadata = Table->GetTableMetadata<FHierarchyTable_TableType_Skeleton>();
		SetSkeleton(Metadata.Skeleton);
	}
}

#endif // WITH_EDITOR

TObjectPtr<USkeleton> UUAFSkeletonBlendMask::GetSkeleton() const
{
	return Skeleton;
}

void UUAFSkeletonBlendMask::PopulateWeightsBundle(UE::UAF::FValueBundle& PerValueWeights) const
{
	using namespace UE::UAF;
	
	// For blend masks we fill PerValueWeights once as pre-multiplied weights.
	// The transformer multiplies these weights by the eased layer weight.
	// i.e.
	// FinalBoneInterpolationWeightB = Lerp(A, B, BoneLinearWeightB * ApplyEasing(GlobalLinearWeightB, BlendOption))
	FAttributeMappingKey MappingKey = FAttributeMappingKey::MakeFromTo<FBoneTransformAnimationAttribute, FFloatAnimationAttribute>();
	TBoundValueMap<FFloatAnimationAttribute>* BoneWeightsMap = PerValueWeights.GetBoundValueMaps().Add<FFloatAnimationAttribute>(MappingKey);

	const UUAFSkeletonBlendMask::FSkeletonBoneWeightArray& MaskBoneWeights = GetSkeletonBoneWeights();
	BoneWeightsMap->FillWithValue(FFloatAnimationAttribute{ 1.0f });

	const FTypedSetSchema* BoneTransforms = PerValueWeights.GetNamedSet().FindTypedSet<FBoneTransformAnimationAttribute>();
	const FReferenceSkeleton& RefSkeleton = GetSkeleton()->GetReferenceSkeleton();
				
	for (int32 BoneIndex = 0; BoneIndex < MaskBoneWeights.Num(); ++BoneIndex)
	{
		const FName BoneName = RefSkeleton.GetBoneName(BoneIndex);

		const FAttributeSetIndex Index = BoneTransforms->FindIndex(BoneName); // O(log n)
		if (Index.IsValid())
		{
			const float MaskValue = MaskBoneWeights[BoneIndex];
			check(MaskValue >= 0.0f && MaskValue <= 1.0f);

			// We store the linear weight in the weights map and then apply the eased layer weight as a scale factor in the transformer.
			const float BoneLinearWeightB = MaskValue;

			BoneWeightsMap->SetValue(Index, FFloatAnimationAttribute{ BoneLinearWeightB });
		}
	}

	// Curves and attributes pass through unless the mask has an entry for them.
	PopulateCurveAndAttributeWeights(PerValueWeights, GetSkeletonCurveWeights(), GetSkeletonAttributeWeights(), 1.0f, [](float MaskValue)
		{
			return MaskValue;
		});
}

void UUAFSkeletonBlendMask::PostLoad()
{
	Super::PostLoad();

#if WITH_EDITOR
	// Update the hierarchy to reflect any changes made to the skeleton
	UpdateHierarchy();
	// Cache the flattened data for runtime use
	UpdateCachedData();
#endif // WITH_EDITOR

	CachedBlendProfileData.UnpackCachedData();
}

#if WITH_EDITOR

void UUAFSkeletonBlendMask::PreSave(FObjectPreSaveContext ObjectSaveContext)
{
	UpdateCachedData();
	
	Super::PreSave(ObjectSaveContext);
}

void UUAFSkeletonBlendMask::PostEditUndo()
{
	Super::PostEditUndo();

	// Undo restores the table and the serialized weights, but not the runtime-only curve and attribute weights.
	// The restored table can also predate a skeleton change that no transaction recorded, so it is fitted to the skeleton first.
	if (Table && Table->GetTableMetadata<FHierarchyTable_TableType_Skeleton>().Skeleton)
	{
		UpdateHierarchy();
		UpdateCachedData();
	}
}

void UUAFSkeletonBlendMask::SetSkeleton(TObjectPtr<USkeleton> InSkeleton)
{
	if (Skeleton)
	{
		Skeleton->UnregisterOnSkeletonHierarchyChanged(this);
	}
	
	if (ensure(InSkeleton))
	{
		Skeleton = InSkeleton;

		Skeleton->RegisterOnSkeletonHierarchyChanged(
			USkeleton::FOnSkeletonHierarchyChanged::CreateUObject(this, &UUAFSkeletonBlendMask::HandleSkeletonHierarchyChanged));
	}
}

#endif // WITH_EDITOR

const UUAFSkeletonBlendMask::FSkeletonBoneWeightArray& UUAFSkeletonBlendMask::GetSkeletonBoneWeights() const
{
	return CachedBlendProfileData.GetBoneBlendWeights();
}

const UUAFSkeletonBlendMask::FSkeletonCurveWeightArray& UUAFSkeletonBlendMask::GetSkeletonCurveWeights() const
{
	return CachedBlendProfileData.GetCurveBlendWeights();
}

const UUAFSkeletonBlendMask::FSkeletonAttributeWeightArray& UUAFSkeletonBlendMask::GetSkeletonAttributeWeights() const
{
	return CachedBlendProfileData.GetAttributeBlendWeights();
}

