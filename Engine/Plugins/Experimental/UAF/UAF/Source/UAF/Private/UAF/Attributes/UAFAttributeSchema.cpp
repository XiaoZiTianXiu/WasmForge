// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/Attributes/UAFAttributeSchema.h"

#include "Algo/Accumulate.h"
#include "Algo/BinarySearch.h"
#include "Algo/Sort.h"
#include "Animation/BuiltInAttributeTypes.h"
#include "Animation/Skeleton.h"
#include "Containers/ArrayView.h"
#include "Containers/Set.h"
#include "Engine/SkeletalMesh.h"
#include "EngineLogs.h"
#include "Templates/MemoryOps.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonSetBinding.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonSetCollection.h"
#include "UAF/Attributes/EngineAttributes.h"
#include "UObject/GarbageCollection.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFAttributeSchema)

namespace UE::UAF
{
	// Converts the engine's per-bone translation retarget mode to the lightweight UAF mirror enum.
	// The static_asserts guarantee the two enums stay value-compatible.
	static EUAFTranslationRetargetMode ToUAFTranslationRetargetMode(EBoneTranslationRetargetingMode::Type Mode)
	{
		static_assert((uint8)EBoneTranslationRetargetingMode::Animation == (uint8)EUAFTranslationRetargetMode::Animation, "EUAFTranslationRetargetMode out of sync with EBoneTranslationRetargetingMode");
		static_assert((uint8)EBoneTranslationRetargetingMode::Skeleton == (uint8)EUAFTranslationRetargetMode::Skeleton, "EUAFTranslationRetargetMode out of sync with EBoneTranslationRetargetingMode");
		static_assert((uint8)EBoneTranslationRetargetingMode::AnimationScaled == (uint8)EUAFTranslationRetargetMode::AnimationScaled, "EUAFTranslationRetargetMode out of sync with EBoneTranslationRetargetingMode");
		static_assert((uint8)EBoneTranslationRetargetingMode::AnimationRelative == (uint8)EUAFTranslationRetargetMode::AnimationRelative, "EUAFTranslationRetargetMode out of sync with EBoneTranslationRetargetingMode");
		static_assert((uint8)EBoneTranslationRetargetingMode::OrientAndScale == (uint8)EUAFTranslationRetargetMode::OrientAndScale, "EUAFTranslationRetargetMode out of sync with EBoneTranslationRetargetingMode");
		return static_cast<EUAFTranslationRetargetMode>(static_cast<uint8>(Mode));
	}

	namespace Private
	{
		// A partition of attributes for each type within our named set
		struct FNamedSetPartition
		{
			FName Name;

			TMap<const UScriptStruct*, TArray<FAttributeDescription>> AttributesPerType;
		};

		// A partition for each named set at our specific LOD
		struct FLODPartition
		{
			int32 LOD = 0;

			TMap<FUAFSetGuid, FNamedSetPartition> NamedSets;
		};

		static TArray<FUAFSet> CollectSets(const UAbstractSkeletonSetBinding* Binding)
		{
			TArray<FUAFSet> Sets;

			// We always have a special set that contains everything, the everything-set has no name
			FUAFSet EverythingSet;
			EverythingSet.Guid = FUAFSetGuid();
			EverythingSet.ParentGuid = FUAFSetGuid();
			EverythingSet.SetName = NAME_None;

			Sets.Add(EverythingSet);

			if (const UAbstractSkeletonSetCollection* SetCollection = Binding->GetSetCollection())
			{
				const int32 NumCollectionSets = SetCollection->GetSetHierarchy().Num();
				Sets.Reserve(NumCollectionSets + 1);

				for (const FUAFSet& Set : SetCollection->GetSetHierarchy())
				{
					ensure(!Set.SetName.IsNone()); // TODO: The set collection should maintain this invariant
					Sets.Add(Set);
				}
			}

			return Sets;
		}

		static TArray<const UScriptStruct*> CollectAttributeTypes(const USkeleton* Skeleton, const FReferenceSkeleton& RefSkeleton, const TConstArrayView<FAbstractSkeleton_AttributeBinding>& AttributeBindings)
		{
			TArray<const UScriptStruct*> AttributeTypes;

			// If we have any bones, then we'll need the type for the everything set (and others)
			if (RefSkeleton.GetNum() > 0)
			{
				AttributeTypes.AddUnique(FBoneTransformAnimationAttribute::StaticStruct());
			}

			// If the skeleton has any curves, add the float attribute type
			if (Skeleton && Skeleton->GetNumCurveMetaData() > 0)
			{
				AttributeTypes.AddUnique(FFloatAnimationAttribute::StaticStruct());
			}

			for (const FAbstractSkeleton_AttributeBinding& AttributeBinding : AttributeBindings)
			{
				check(AttributeBinding.GetAttributeType() != nullptr);
				check(AttributeBinding.GetAttributeType() != FBoneTransformAnimationAttribute::StaticStruct());
				AttributeTypes.AddUnique(AttributeBinding.GetAttributeType());
			}

			return AttributeTypes;
		}

		static void AddAttribute(const FAttributeDescription& Attribute, FUAFSetGuid SetGuid, const UAbstractSkeletonSetCollection* SetCollection, TArray<FLODPartition>& LODPartitions)
		{
			// TODO: We shouldn't add to every higher LOD to allow them to be disjoint meaning attributes should explicitly repeat in every LOD we want them in
			int32 LODIndex = Attribute.LOD;

			// Add our attribute to its LOD and higher LODs (e.g. something at LOD 2 is also present at LOD 0 and 1
			while (LODIndex >= 0)
			{
				FUAFSetGuid CurrentSetGuid = SetGuid;
				FLODPartition& LODPartition = LODPartitions[LODIndex];

				// Add our attribute to its set and supersets
				do
				{
					FNamedSetPartition& SetPartition = LODPartition.NamedSets.FindChecked(CurrentSetGuid);

					TArray<FAttributeDescription>& Attributes = SetPartition.AttributesPerType.FindChecked(Attribute.Type);
					Attributes.Add(Attribute);

					if (SetCollection != nullptr && CurrentSetGuid.IsValid())
					{
						// Add our attribute to the parent sets as well
						const FUAFSet* CurrentSet = SetCollection->FindSet(CurrentSetGuid);
						check(CurrentSet);

						CurrentSetGuid = CurrentSet->ParentGuid;
					}
					else
					{
						CurrentSetGuid = FUAFSetGuid();
					}
				}
				while (CurrentSetGuid.IsValid());

				// Move to our next LOD
				LODIndex--;
			}
		}

		// Returns a partition per LOD
		static TArray<FLODPartition> PartitionAttributes(TNonNullPtr<const UAbstractSkeletonSetBinding> Binding, const USkeleton* Skeleton, const FReferenceSkeleton& RefSkeleton, const TArray<FUAFSet>& Sets, const TArray<const UScriptStruct*>& AttributeTypes)
		{
			const UAbstractSkeletonSetCollection* SetCollection = Binding->GetSetCollection();

			const TConstArrayView<FAbstractSkeleton_BoneBinding> BoneBindings = Binding->GetBoneBindings();
			const TConstArrayView<FAbstractSkeleton_AttributeBinding> AttributeBindings = Binding->GetAttributeBindings();

			// TODO: Hook up LODs
			const int32 NumLODs = 1;

			TArray<FLODPartition> LODPartitions;
			LODPartitions.AddDefaulted(NumLODs);

			// Init our partitions
			for (int32 LODIndex = 0; LODIndex < NumLODs; ++LODIndex)
			{
				FLODPartition& LODPartition = LODPartitions[LODIndex];

				LODPartition.LOD = LODIndex;
				LODPartition.NamedSets.Reserve(Sets.Num());

				for (const FUAFSet& Set : Sets)
				{
					FNamedSetPartition& NamedSetPartition = LODPartition.NamedSets.Add(Set.Guid);

					NamedSetPartition.Name = Set.SetName;
					NamedSetPartition.AttributesPerType.Reserve(AttributeTypes.Num());

					for (const UScriptStruct* AttributeType : AttributeTypes)
					{
						NamedSetPartition.AttributesPerType.Add(AttributeType);
					}
				}
			}

			const UScriptStruct* BoneTransformType = FBoneTransformAnimationAttribute::StaticStruct();

			for (const FAbstractSkeleton_BoneBinding& BoneBinding : BoneBindings)
			{
				const int32 SkeletonBoneIndex = RefSkeleton.FindBoneIndex(BoneBinding.BoneName);
				if (SkeletonBoneIndex == INDEX_NONE)
				{
					// Unknown bone
					continue;
				}

				const int32 ParentSkeletonBoneIndex = RefSkeleton.GetParentIndex(SkeletonBoneIndex);
				const FName ParentBoneName = ParentSkeletonBoneIndex != INDEX_NONE ? RefSkeleton.GetBoneName(ParentSkeletonBoneIndex) : NAME_None;

				FAttributeDescription Attribute;
				Attribute.Name = BoneBinding.BoneName;
				Attribute.ParentName = ParentBoneName;
				Attribute.Type = BoneTransformType;

				// TODO: Hook up LODs
				Attribute.LOD = 0;

				// Add the attribute to its set if it has one
				if (BoneBinding.SetGuid.IsValid())
				{
					AddAttribute(Attribute, BoneBinding.SetGuid, SetCollection, LODPartitions);
				}
			}

			for (const FAbstractSkeleton_AttributeBinding& AttributeBinding : AttributeBindings)
			{
				FAttributeDescription Attribute;
				Attribute.Name = AttributeBinding.AttributeName;
				Attribute.ParentName = NAME_None;
				Attribute.Type = AttributeBinding.GetAttributeType();

				// TODO: Hook up LODs
				Attribute.LOD = 0;

				// Add the attribute to its set if it has one
				if (AttributeBinding.SetGuid.IsValid())
				{
					AddAttribute(Attribute, AttributeBinding.SetGuid, SetCollection, LODPartitions);
				}

				// Add the attribute to the everything set
				AddAttribute(Attribute, FUAFSetGuid(), SetCollection, LODPartitions);
			}

			// Add all our bones to the everything set
			const int32 NumBones = RefSkeleton.GetNum();
			for (int32 SkeletonBoneIndex = 0; SkeletonBoneIndex < NumBones; ++SkeletonBoneIndex)
			{
				const int32 ParentSkeletonBoneIndex = RefSkeleton.GetParentIndex(SkeletonBoneIndex);
				const FName ParentBoneName = ParentSkeletonBoneIndex != INDEX_NONE ? RefSkeleton.GetBoneName(ParentSkeletonBoneIndex) : NAME_None;

				FAttributeDescription Attribute;
				Attribute.Name = RefSkeleton.GetBoneName(SkeletonBoneIndex);
				Attribute.ParentName = ParentBoneName;
				Attribute.Type = BoneTransformType;

				// TODO: Hook up LODs
				Attribute.LOD = 0;

				AddAttribute(Attribute, FUAFSetGuid(), SetCollection, LODPartitions);
			}

			// Add all skeleton curves to the everything set
			if (Skeleton)
			{
				const UScriptStruct* FloatType = FFloatAnimationAttribute::StaticStruct();

				Skeleton->ForEachCurveMetaData([&](FName CurveName, const FCurveMetaData&)
				{
					FAttributeDescription Attribute;
					Attribute.Name = CurveName;
					Attribute.ParentName = NAME_None;
					Attribute.Type = FloatType;

					// TODO: Hook up LODs
					Attribute.LOD = 0;

					AddAttribute(Attribute, FUAFSetGuid(), SetCollection, LODPartitions);
				});
			}

			return LODPartitions;
		}
	}
}

void UUAFAttributeSchema::Init(TNonNullPtr<const UAbstractSkeletonSetBinding> Binding, const USkeletalMesh* SkeletalMesh)
{
	using namespace UE::UAF;
	using namespace UE::UAF::Private;

	checkf(NamedSets.IsEmpty() && TypedSets.IsEmpty(), TEXT("An attribute schema can only be baked once."));

	const USkeleton* Skeleton = Binding->GetSkeleton();
	check(Skeleton); // MakeAttributeSchema has already rejected a binding with no skeleton

	const FReferenceSkeleton& SkeletonRefSkeleton = Skeleton->GetReferenceSkeleton();
	const FReferenceSkeleton* SkeletalMeshRefSkeleton = SkeletalMesh ? &SkeletalMesh->GetRefSkeleton() : nullptr;
	const int32 NumSkeletonToMeshIndices = SkeletalMeshRefSkeleton ? SkeletonRefSkeleton.GetNum() : 0;

	const TConstArrayView<FAbstractSkeleton_AttributeBinding> AttributeBindings = Binding->GetAttributeBindings();

	// Collect every set name and attribute type
	const TArray<FUAFSet> Sets = CollectSets(Binding);
	const TArray<const UScriptStruct*> AttributeTypes = CollectAttributeTypes(Skeleton, SkeletonRefSkeleton, AttributeBindings);

	const TArray<FLODPartition> LODPartitions = PartitionAttributes(Binding, Skeleton, SkeletonRefSkeleton, Sets, AttributeTypes);

	const int32 NumLODs = LODPartitions.Num();
	const int32 NumNamedSets = Sets.Num();
	const int32 NumAttributeTypes = AttributeTypes.Num();

	const UScriptStruct* const BoneTransformType = FBoneTransformAnimationAttribute::StaticStruct();
	const UScriptStruct* const FloatTransformType = FFloatAnimationAttribute::StaticStruct();

	const int32 BoneTransformTypeIndex = AttributeTypes.IndexOfByKey(BoneTransformType);
	const bool bSchemaIncludesBoneTransformType = BoneTransformTypeIndex != INDEX_NONE;

	// Count how many attributes exist for each attribute type
	TArray<int32> NumUniqueAttributeNamesPerType;
	using FAttributeTypeAndName = TTuple<const UScriptStruct*, FName>;
	TSet<FAttributeTypeAndName, DefaultKeyFuncs<FAttributeTypeAndName>> UniqueAttributeNamesPerType; // Doesn't include bone transform type
	{
		NumUniqueAttributeNamesPerType.AddZeroed(NumAttributeTypes);

		if (bSchemaIncludesBoneTransformType)
		{
			NumUniqueAttributeNamesPerType[BoneTransformTypeIndex] = SkeletonRefSkeleton.GetNum();
		}

		Skeleton->ForEachCurveMetaData([FloatTransformType, &UniqueAttributeNamesPerType](FName CurveName, const FCurveMetaData&)
		{
			UniqueAttributeNamesPerType.Add(FAttributeTypeAndName(FloatTransformType, CurveName));
		});

		for (const FAbstractSkeleton_AttributeBinding& AttributeBinding : AttributeBindings)
		{
			check(AttributeBinding.GetAttributeType() != BoneTransformType);

			UniqueAttributeNamesPerType.Add(FAttributeTypeAndName(AttributeBinding.GetAttributeType(), AttributeBinding.AttributeName));
		}

		for (const FAttributeTypeAndName& Item : UniqueAttributeNamesPerType)
		{
			const int32 AttributeIndex = AttributeTypes.IndexOfByKey(Item.Get<0>());
			check(AttributeIndex != INDEX_NONE);

			++NumUniqueAttributeNamesPerType[AttributeIndex];
		}
	}

	int32 TotalUniqueAttributeNameTypePairs = Algo::Accumulate(NumUniqueAttributeNamesPerType, 0);

	// Measure the attribute streams each typed set needs before the blob is sized
	TArray<int32> AttributeCountPerTypedSet;
	TArray<size_t> StreamOffsetPerTypedSet;
	size_t TotalStreamBytes = 0;
	{
		const int32 NumTypedSets = NumNamedSets * NumLODs * NumAttributeTypes;
		AttributeCountPerTypedSet.AddZeroed(NumTypedSets);
		StreamOffsetPerTypedSet.AddZeroed(NumTypedSets);

		for (int32 NamedSetIndex = 0; NamedSetIndex < NumNamedSets; ++NamedSetIndex)
		{
			const FUAFSetGuid SetGuid = Sets[NamedSetIndex].Guid;

			for (int32 LODIndex = 0; LODIndex < NumLODs; ++LODIndex)
			{
				const FNamedSetPartition& SetPartition = LODPartitions[LODIndex].NamedSets[SetGuid];

				for (int32 AttributeTypeIndex = 0; AttributeTypeIndex < NumAttributeTypes; ++AttributeTypeIndex)
				{
					const int32 TypedSetIndex = (NamedSetIndex * NumAttributeTypes * NumLODs) + (AttributeTypeIndex * NumLODs) + LODIndex;

					const int32 NumSetAttributes = SetPartition.AttributesPerType[AttributeTypes[AttributeTypeIndex]].Num();
					AttributeCountPerTypedSet[TypedSetIndex] = NumSetAttributes;
					StreamOffsetPerTypedSet[TypedSetIndex] = TotalStreamBytes;

					TotalStreamBytes += FTypedSetSchema::GetStreamBytes(NumSetAttributes, NumUniqueAttributeNamesPerType[AttributeTypeIndex]);
				}
			}
		}
	}

	// A named set's retarget modes run parallel to its LOD 0 bone typed set, so it has one mode per bone in that set.
	auto GetNumRetargetModes = [&](int32 NamedSetIndex) -> int32
	{
		if (!bSchemaIncludesBoneTransformType)
		{
			return 0;
		}

		return AttributeCountPerTypedSet[(NamedSetIndex * NumAttributeTypes * NumLODs) + (BoneTransformTypeIndex * NumLODs)];
	};

	size_t TotalRetargetModes = 0;
	for (int32 NamedSetIndex = 0; NamedSetIndex < NumNamedSets; ++NamedSetIndex)
	{
		TotalRetargetModes += GetNumRetargetModes(NamedSetIndex);
	}

	// Base pointers for the regions that have no schema member of their own.
	// The other regions are reached through their member view once it points at the blob.
	FName* AttributeNamesData = nullptr;
	uint8* TypedSetStreamsData = nullptr;
	EUAFTranslationRetargetMode* RetargetModesData = nullptr;

	// Allocate the schema data as a single blob
	{
		const size_t NamedSetsNumElements = NumNamedSets * NumLODs;
		const size_t TypedSetsNumElements = NumNamedSets * NumLODs * NumAttributeTypes;

		size_t Offset = 0;
		constexpr uint32 SchemaBlobAlignment = PLATFORM_CACHE_LINE_SIZE;

		// Note: Nothing in the blob is ever destructed, it is only ever freed.

		// Region 0: Attribute Types
		// Every type lookup scans this table, so it starts on a cache line and is placed first.
		const size_t AttributeTypesOffset = Align(Offset, PLATFORM_CACHE_LINE_SIZE);
		Offset = AttributeTypesOffset + NumAttributeTypes * sizeof(const UScriptStruct*);

		// Region 1: Names of Named Sets
		const size_t NamedSetNameToIndexOffset = Align(Offset, alignof(TTuple<FName, int32>));
		Offset = NamedSetNameToIndexOffset + NumNamedSets * sizeof(TTuple<FName, int32>);
		static_assert(alignof(TTuple<FName, int32>) <= SchemaBlobAlignment);

		// Region 2: Attribute Names By Type
		const size_t AttributeNamesByTypeOffset = Align(Offset, alignof(TArrayView<FName>));
		Offset = AttributeNamesByTypeOffset + NumAttributeTypes * sizeof(TArrayView<FName>);
		static_assert(alignof(TArrayView<FName>) <= SchemaBlobAlignment);

		// Region 3: Attribute Names backing region 2
		const size_t AttributeNamesOffset = Align(Offset, alignof(FName));
		Offset = AttributeNamesOffset + TotalUniqueAttributeNameTypePairs * sizeof(FName);
		static_assert(alignof(FName) <= SchemaBlobAlignment);

		// Region 4: NamedSets
		const size_t NamedSetsOffset = Align(Offset, alignof(FNamedSetSchema));
		Offset = NamedSetsOffset + NamedSetsNumElements * sizeof(FNamedSetSchema);
		static_assert(std::is_trivially_destructible_v<FNamedSetSchema>, "FNamedSetSchema lives in the schema blob and must stay trivially destructible.");
		static_assert(alignof(FNamedSetSchema) <= SchemaBlobAlignment);

		// Region 5: TypedSets
		const size_t TypedSetsOffset = Align(Offset, alignof(FTypedSetSchema));
		Offset = TypedSetsOffset + TypedSetsNumElements * sizeof(FTypedSetSchema);
		static_assert(std::is_trivially_destructible_v<FTypedSetSchema>, "FTypedSetSchema lives in the schema blob and must stay trivially destructible.");
		static_assert(alignof(FTypedSetSchema) <= SchemaBlobAlignment);

		// Region 6: Per typed set attribute streams backing region 5
		const size_t TypedSetStreamsOffset = Align(Offset, FTypedSetSchema::StreamAlignment);
		Offset = TypedSetStreamsOffset + TotalStreamBytes;
		static_assert(FTypedSetSchema::StreamAlignment <= SchemaBlobAlignment);

		// Region 7: Retarget modes view per named set
		const size_t DefaultRetargetModesOffset = Align(Offset, alignof(TArrayView<EUAFTranslationRetargetMode>));
		Offset = DefaultRetargetModesOffset + NumNamedSets * sizeof(TArrayView<EUAFTranslationRetargetMode>);
		static_assert(alignof(TArrayView<EUAFTranslationRetargetMode>) <= SchemaBlobAlignment);

		// Region 8: Flat retarget mode run backing region 7
		const size_t RetargetModesOffset = Align(Offset, alignof(EUAFTranslationRetargetMode));
		Offset = RetargetModesOffset + TotalRetargetModes * sizeof(EUAFTranslationRetargetMode);
		static_assert(alignof(EUAFTranslationRetargetMode) <= SchemaBlobAlignment);

		// Region 9: Mesh bone index per skeleton bone
		const size_t SkeletonToMeshIndicesOffset = Align(Offset, alignof(FMeshPoseBoneIndex));
		Offset = SkeletonToMeshIndicesOffset + NumSkeletonToMeshIndices * sizeof(FMeshPoseBoneIndex);
		static_assert(alignof(FMeshPoseBoneIndex) <= SchemaBlobAlignment);

		const size_t SchemaBlobTotalBytes = Offset;
		uint8* SchemaBlobBase = static_cast<uint8*>(FMemory::Malloc(SchemaBlobTotalBytes, SchemaBlobAlignment));
		SchemaBlob = TUniquePtr<uint8, FDeleterFree>(SchemaBlobBase);

		// Point every region at the blob, in region order. Nothing is initialized yet, the fill below does that.

		// Region 0: Attribute Types
		AttributeTypeTable = TArrayView<const UScriptStruct*>(reinterpret_cast<const UScriptStruct**>(SchemaBlobBase + AttributeTypesOffset), NumAttributeTypes);

		// Region 1: Names of Named Sets
		NamedSetNameToIndexMap = TArrayView<TTuple<FName, int32>>(reinterpret_cast<TTuple<FName, int32>*>(SchemaBlobBase + NamedSetNameToIndexOffset), NumNamedSets);

		// Region 2: Attribute Names By Type
		AttributeNamesByType = TArrayView<TArrayView<FName>>(reinterpret_cast<TArrayView<FName>*>(SchemaBlobBase + AttributeNamesByTypeOffset), NumAttributeTypes);

		// Region 3: Attribute Names backing region 2
		AttributeNamesData = reinterpret_cast<FName*>(SchemaBlobBase + AttributeNamesOffset);

		// Region 4: NamedSets
		NamedSets = TArrayView<FNamedSetSchema>(reinterpret_cast<FNamedSetSchema*>(SchemaBlobBase + NamedSetsOffset), NamedSetsNumElements);

		// Region 5: TypedSets
		TypedSets = TArrayView<FTypedSetSchema>(reinterpret_cast<FTypedSetSchema*>(SchemaBlobBase + TypedSetsOffset), TypedSetsNumElements);

		// Region 6: Per typed set attribute streams backing region 5
		TypedSetStreamsData = SchemaBlobBase + TypedSetStreamsOffset;

		// Region 7: Retarget modes view per named set
		DefaultRetargetModesPerNamedSet = TArrayView<TArrayView<EUAFTranslationRetargetMode>>(reinterpret_cast<TArrayView<EUAFTranslationRetargetMode>*>(SchemaBlobBase + DefaultRetargetModesOffset), NumNamedSets);

		// Region 8: Flat retarget mode run backing region 7
		RetargetModesData = reinterpret_cast<EUAFTranslationRetargetMode*>(SchemaBlobBase + RetargetModesOffset);

		// Region 9: Mesh bone index per skeleton bone
		SkeletonToMeshIndices = TArrayView<FMeshPoseBoneIndex>(reinterpret_cast<FMeshPoseBoneIndex*>(SchemaBlobBase + SkeletonToMeshIndicesOffset), NumSkeletonToMeshIndices);
	}

	// Fill region 0: the attribute type table, plus the strong references that keep those types alive
	{
		ConstructItems<const UScriptStruct*>(const_cast<const UScriptStruct**>(AttributeTypeTable.GetData()), AttributeTypes.GetData(), NumAttributeTypes);

		ReferencedAttributeTypes.Reserve(NumAttributeTypes);
		for (const UScriptStruct* AttributeType : AttributeTypeTable)
		{
			ReferencedAttributeTypes.Add(AttributeType);
		}
	}

	// Fill region 1: the set name lookup, sorted so FindNamedSetIndex can binary search it
	{
		for (int32 NamedSetIndex = 0; NamedSetIndex < NumNamedSets; ++NamedSetIndex)
		{
			NamedSetNameToIndexMap[NamedSetIndex] = TTuple<FName, int32>(Sets[NamedSetIndex].SetName, NamedSetIndex);
		}

		Algo::SortBy(NamedSetNameToIndexMap, [](const TTuple<FName, int32>& Entry) { return Entry.Get<0>(); }, FNameFastLess());
	}

	// Fill regions 2 and 3: one name run per attribute type, then the names within each run.
	// The typed sets below are built from these runs, so they have to be complete and sorted first.
	{
		int32 NameRunOffset = 0;
		for (int32 AttributeTypeIndex = 0; AttributeTypeIndex < NumAttributeTypes; ++AttributeTypeIndex)
		{
			const int32 NumNamesForThisType = NumUniqueAttributeNamesPerType[AttributeTypeIndex];

			AttributeNamesByType[AttributeTypeIndex] = TArrayView<FName>(AttributeNamesData + NameRunOffset, NumNamesForThisType);
			NameRunOffset += NumNamesForThisType;
		}

		// Bone names must stay in skeleton order because a bone's position here is its skeleton bone index.
		// CollectAttributeTypes only registers the bone transform type when the skeleton actually has bones.
		const TArray<FMeshBoneInfo>& BoneInfoList = SkeletonRefSkeleton.GetRefBoneInfo();
		const int32 NumSkeletonBones = BoneInfoList.Num();

		if (NumSkeletonBones > 0)
		{
			check(bSchemaIncludesBoneTransformType);

			TArrayView<FName>& BoneAttributeNames = AttributeNamesByType[BoneTransformTypeIndex];
			check(BoneAttributeNames.Num() == NumSkeletonBones);

			for (int32 SkeletonBoneIndex = 0; SkeletonBoneIndex < NumSkeletonBones; ++SkeletonBoneIndex)
			{
				BoneAttributeNames[SkeletonBoneIndex] = BoneInfoList[SkeletonBoneIndex].Name;
			}
		}

		TArray<int32> NextInsertionIndexForNamePerAttributeType;
		NextInsertionIndexForNamePerAttributeType.AddZeroed(NumAttributeTypes);

		for (const FAttributeTypeAndName& Attribute : UniqueAttributeNamesPerType)
		{
			const int32 AttributeTypeIndex = AttributeTypeTable.IndexOfByKey(Attribute.Get<0>());
			check(AttributeTypeIndex != INDEX_NONE);

			const int32 NameInsertIndex = NextInsertionIndexForNamePerAttributeType[AttributeTypeIndex]++;

			TArrayView<FName>& AttributeNames = AttributeNamesByType[AttributeTypeIndex];
			AttributeNames[NameInsertIndex] = Attribute.Get<1>();
		}

		// Every type except bone transforms is found by binary search, so those runs have to be sorted
		for (int32 AttributeTypeIndex = 0; AttributeTypeIndex < NumAttributeTypes; ++AttributeTypeIndex)
		{
			if (AttributeTypeTable[AttributeTypeIndex] == BoneTransformType)
			{
				continue;
			}

			TArrayView<FName>& AttributeNames = AttributeNamesByType[AttributeTypeIndex];
			AttributeNames.Sort(FNameFastLess());
		}
	}

	// Fill regions 4, 5 and 6: the named sets, their typed sets, and the attribute streams those sets carve up
	for (int32 NamedSetIndex = 0; NamedSetIndex < NumNamedSets; ++NamedSetIndex)
	{
		const FUAFSet Set = Sets[NamedSetIndex];

		for (int32 LODIndex = 0; LODIndex < NumLODs; ++LODIndex)
		{
			// Named sets are ordered topologically, then by LOD
			FTypedSetSchema& NamedSetTypedSets = TypedSets[(NamedSetIndex * NumAttributeTypes * NumLODs) + LODIndex];
			FNamedSetSchema& NamedSet = *new (&NamedSets[(NamedSetIndex * NumLODs) + LODIndex]) FNamedSetSchema(this, Set.SetName, LODIndex, NumLODs, NamedSetIndex, NamedSetTypedSets);

			for (int32 AttributeTypeIndex = 0; AttributeTypeIndex < NumAttributeTypes; ++AttributeTypeIndex)
			{
				const UScriptStruct* AttributeType = AttributeTypes[AttributeTypeIndex];

				// Typed sets are sorted by named set, by type, then by LOD
				const int32 TypedSetIndex = (NamedSetIndex * NumAttributeTypes * NumLODs) + (AttributeTypeIndex * NumLODs) + LODIndex;

				const TArrayView<FName>& AttributeNames = AttributeNamesByType[AttributeTypeIndex];
				uint8* TypedSetStreams = TypedSetStreamsData + StreamOffsetPerTypedSet[TypedSetIndex];

				const TArray<FAttributeDescription>& Attributes = LODPartitions[LODIndex].NamedSets[Set.Guid].AttributesPerType[AttributeType];

				check(Attributes.Num() == AttributeCountPerTypedSet[TypedSetIndex]);

				new (&TypedSets[TypedSetIndex]) FTypedSetSchema(NamedSet, AttributeType, TypedSetStreams, Attributes, AttributeNames);
			}
		}
	}

	// Fill regions 7 and 8: one retarget mode run per named set. The modes themselves are written by the
	// default value pass below, which is the first point the per-bone order of a named set is known.
	{
		FMemory::Memzero(RetargetModesData, TotalRetargetModes * sizeof(EUAFTranslationRetargetMode));
		static_assert(static_cast<int32>(EUAFTranslationRetargetMode::Animation) == 0);

		int32 RetargetModeRunOffset = 0;
		for (int32 NamedSetIndex = 0; NamedSetIndex < NumNamedSets; ++NamedSetIndex)
		{
			const int32 NumRetargetModes = GetNumRetargetModes(NamedSetIndex);

			DefaultRetargetModesPerNamedSet[NamedSetIndex] = TArrayView<EUAFTranslationRetargetMode>(RetargetModesData + RetargetModeRunOffset, NumRetargetModes);
			RetargetModeRunOffset += NumRetargetModes;
		}
	}

	// Fill region 9: the mesh bone index for each skeleton bone. Empty when there is no skeletal mesh.
	if (SkeletalMeshRefSkeleton)
	{
		for (int32 SkeletonBoneIndex = 0; SkeletonBoneIndex < NumSkeletonToMeshIndices; ++SkeletonBoneIndex)
		{
			const FName BoneName = SkeletonRefSkeleton.GetBoneName(SkeletonBoneIndex);
			new (&SkeletonToMeshIndices[SkeletonBoneIndex]) FMeshPoseBoneIndex(SkeletalMeshRefSkeleton->FindBoneIndex(BoneName));
		}
	}

	// Build the default value bundle for each named set, and with it the retarget modes in region 8
	{
		// TODO: Should we cache all the user authored attributes within the same collection per named set? e.g. translation retarget
		// This would avoid having 1 collection per authored type and reduce waste

		const TArray<FTransform>& RefPose = SkeletalMeshRefSkeleton
			? SkeletalMeshRefSkeleton->GetRefBonePose()
			: SkeletonRefSkeleton.GetRefBonePose();

		// The compatible skeleton workflow authors retarget modes once on the source skeleton
		bUseSourceRetargetModes = Skeleton->GetUseRetargetModesFromCompatibleSkeleton();

		// The bundles are the one thing the schema owns outside the blob
		DefaultAttributeValuesPerNamedSet.SetNum(NumNamedSets);

		for (int32 NamedSetIndex = 0; NamedSetIndex < NumNamedSets; ++NamedSetIndex)
		{
			const FNamedSetSchema& NamedSet = NamedSets[NamedSetIndex * NumLODs];

			TUniquePtr<FPoseValueBundleHeap> DefaultAttributeValues = MakeUnique<FPoseValueBundleHeap>(NamedSet);
			DefaultAttributeValues->SetValueSpace(FValueSpace(EValueSpaceType::Local));

			for (auto TypedSetIt = NamedSet.CreateTypedSetIterator(); TypedSetIt; ++TypedSetIt)
			{
				// TODO: This should be replaced with the default values defined per-attribute in the set binding
				// instead of hard-coding them here

				if (TypedSetIt->GetType() == FTransformAnimationAttribute::StaticStruct())
				{
					FAttributeMappingKey MappingKey = FAttributeMappingKey::MakeFrom(TypedSetIt->GetType()).To<FTransformAnimationAttribute>();
					TBoundValueMap<FTransformAnimationAttribute>* DefaultValues = DefaultAttributeValues->GetBoundValueMaps().Add<FTransformAnimationAttribute>(MappingKey);

					const int32 NumValues = DefaultValues->Num();

					for (FAttributeSetIndex ValueIndex(0); ValueIndex < NumValues; ++ValueIndex)
					{
						DefaultValues->SetValue(ValueIndex, FTransformAnimationAttribute{ FTransform::Identity });
					}
				}
				else if (TypedSetIt->GetType() == FFloatAnimationAttribute::StaticStruct())
				{
					FAttributeMappingKey MappingKey = FAttributeMappingKey::MakeFrom(TypedSetIt->GetType()).To<FFloatAnimationAttribute>();
					TBoundValueMap<FFloatAnimationAttribute>* DefaultValues = DefaultAttributeValues->GetBoundValueMaps().Add<FFloatAnimationAttribute>(MappingKey);

					const int32 NumValues = DefaultValues->Num();

					for (FAttributeSetIndex ValueIndex(0); ValueIndex < NumValues; ++ValueIndex)
					{
						DefaultValues->SetValue(ValueIndex, FFloatAnimationAttribute{ 0.0f });
					}
				}
				else if (TypedSetIt->GetType() == FIntegerAnimationAttribute::StaticStruct())
				{
					FAttributeMappingKey MappingKey = FAttributeMappingKey::MakeFrom(TypedSetIt->GetType()).To<FIntegerAnimationAttribute>();
					TBoundValueMap<FIntegerAnimationAttribute>* DefaultValues = DefaultAttributeValues->GetBoundValueMaps().Add<FIntegerAnimationAttribute>(MappingKey);

					const int32 NumValues = DefaultValues->Num();

					for (FAttributeSetIndex ValueIndex(0); ValueIndex < NumValues; ++ValueIndex)
					{
						DefaultValues->SetValue(ValueIndex, FIntegerAnimationAttribute{ 0 });
					}
				}
				else if (TypedSetIt->GetType() == FVectorAnimationAttribute::StaticStruct())
				{
					FAttributeMappingKey MappingKey = FAttributeMappingKey::MakeFrom(TypedSetIt->GetType()).To<FVectorAnimationAttribute>();
					TBoundValueMap<FVectorAnimationAttribute>* DefaultValues = DefaultAttributeValues->GetBoundValueMaps().Add<FVectorAnimationAttribute>(MappingKey);

					const int32 NumValues = DefaultValues->Num();

					for (FAttributeSetIndex ValueIndex(0); ValueIndex < NumValues; ++ValueIndex)
					{
						DefaultValues->SetValue(ValueIndex, FVectorAnimationAttribute{ FVector::ZeroVector });
					}
				}
				else if (TypedSetIt->GetType() == FQuaternionAnimationAttribute::StaticStruct())
				{
					FAttributeMappingKey MappingKey = FAttributeMappingKey::MakeFrom(TypedSetIt->GetType()).To<FQuaternionAnimationAttribute>();
					TBoundValueMap<FQuaternionAnimationAttribute>* DefaultValues = DefaultAttributeValues->GetBoundValueMaps().Add<FQuaternionAnimationAttribute>(MappingKey);

					const int32 NumValues = DefaultValues->Num();

					for (FAttributeSetIndex ValueIndex(0); ValueIndex < NumValues; ++ValueIndex)
					{
						DefaultValues->SetValue(ValueIndex, FQuaternionAnimationAttribute{ FQuat::Identity });
					}
				}
				else if (TypedSetIt->GetType() == FBoneTransformAnimationAttribute::StaticStruct())
				{
					// The reference pose uses the most degrees of freedom and the highest precision
					const EBoneTransformType DefaultBoneTransformType = EBoneTransformType::VQVd;

					FAttributeMappingKey MappingKey = FAttributeMappingKey::MakeFrom(TypedSetIt->GetType()).To<FBoneTransformAnimationAttribute>();
					TBoundValueMap<FBoneTransformAnimationAttribute>* DefaultValues = DefaultAttributeValues->GetBoundValueMaps().Add<FBoneTransformAnimationAttribute>(MappingKey, DefaultBoneTransformType);

					const int32 NumValues = DefaultValues->Num();

					// Bake the per-bone translation retarget modes as a default alongside the bind pose (indexed by the same set index)
					const TArrayView<EUAFTranslationRetargetMode> RetargetModes = DefaultRetargetModesPerNamedSet[NamedSetIndex];
					check(RetargetModes.Num() == NumValues);

					// Set every value within our map
					if (SkeletalMeshRefSkeleton)
					{
						for (FAttributeSetIndex ValueIndex(0); ValueIndex < NumValues; ++ValueIndex)
						{
							FAttributeBindingIndex BindingIndex = TypedSetIt->GetBindingIndex(ValueIndex);
							FSkeletonPoseBoneIndex SkeletonBoneIndex = BindingIndex.GetSkeletonBoneIndex();

							RetargetModes[ValueIndex.GetInt()] = ToUAFTranslationRetargetMode(Skeleton->GetBoneTranslationRetargetingMode(SkeletonBoneIndex.GetInt(), /*bDisableRetargeting*/ false));

							const int32 MeshBoneIndex = SkeletonToMeshIndices[SkeletonBoneIndex.GetInt()].GetInt();

							if (MeshBoneIndex != INDEX_NONE)
							{
								DefaultValues->SetValue(ValueIndex, FBoneTransformAnimationAttribute{ RefPose[MeshBoneIndex] });
							}
							else
							{
								// Bone exists on the skeleton but not on the mesh, fall back to the skeleton bind pose
								// so the default is never left uninitialized
								DefaultValues->SetValue(ValueIndex, FBoneTransformAnimationAttribute{ SkeletonRefSkeleton.GetRefBonePose()[SkeletonBoneIndex.GetInt()] });
							}
						}
					}
					else
					{
						for (FAttributeSetIndex ValueIndex(0); ValueIndex < NumValues; ++ValueIndex)
						{
							FAttributeBindingIndex BindingIndex = TypedSetIt->GetBindingIndex(ValueIndex);
							FSkeletonPoseBoneIndex SkeletonBoneIndex = BindingIndex.GetSkeletonBoneIndex();

							RetargetModes[ValueIndex.GetInt()] = ToUAFTranslationRetargetMode(Skeleton->GetBoneTranslationRetargetingMode(SkeletonBoneIndex.GetInt(), /*bDisableRetargeting*/ false));

							DefaultValues->SetValue(ValueIndex, FBoneTransformAnimationAttribute{ RefPose[SkeletonBoneIndex.GetInt()] });
						}
					}

				}
				else
				{
					FAttributeMappingKey MappingKey = FAttributeMappingKey::MakeFrom(TypedSetIt->GetType()).To(TypedSetIt->GetType());
					FBoundValueMap* DefaultValues = DefaultAttributeValues->GetBoundValueMaps().Add(MappingKey);
					DefaultValues->FillWithIdentity(false);
				}
			}

			DefaultAttributeValuesPerNamedSet[NamedSetIndex] = MoveTemp(DefaultAttributeValues);
		}
	}

	BindingAsset = Binding;
	CachedNumLODs = NumLODs;
}

int32 UUAFAttributeSchema::NumNamedSets() const
{
	return NamedSetNameToIndexMap.Num();
}

int32 UUAFAttributeSchema::NumLODs() const
{
	return CachedNumLODs;
}

bool UUAFAttributeSchema::IsEmpty() const
{
	return NamedSetNameToIndexMap.IsEmpty();
}

int32 UUAFAttributeSchema::NumAttributes(const UScriptStruct* AttributeType) const
{
	const int32 AttributeIndex = AttributeTypeTable.IndexOfByKey(AttributeType);
	if (AttributeIndex == INDEX_NONE) [[unlikely]]
	{
		return 0;
	}

	const TArrayView<FName>& AttributeNames = AttributeNamesByType[AttributeIndex];
	return AttributeNames.Num();
}

int32 UUAFAttributeSchema::FindNamedSetIndex(FName SetName) const
{
	// The lookup is sorted with FNameFastLess so the search has to use that same predicate.
	const int32 Index = Algo::BinarySearchBy(NamedSetNameToIndexMap, SetName,
		[](const TTuple<FName, int32>& Entry) { return Entry.Get<0>(); }, FNameFastLess());

	if (Index == INDEX_NONE) [[unlikely]]
	{
		// Set not found
		return INDEX_NONE;
	}

	return NamedSetNameToIndexMap[Index].Get<1>();
}

const UE::UAF::FNamedSetSchema* UUAFAttributeSchema::FindNamedSet(FName SetName) const
{
	using namespace UE::UAF;

	const int32 NamedSetIndex = FindNamedSetIndex(SetName);
	if (NamedSetIndex == INDEX_NONE) [[unlikely]]
	{
		return nullptr;
	}

	return &NamedSets[NamedSetIndex * NumLODs()];
}

UE::UAF::FAttributeBindingIndex UUAFAttributeSchema::FindBindingIndex(FName AttributeName, const UScriptStruct* AttributeType) const
{
	using namespace UE::UAF;

	const int32 AttributeIndex = AttributeTypeTable.IndexOfByKey(AttributeType);
	if (AttributeIndex == INDEX_NONE)
	{
		return FAttributeBindingIndex();
	}

	const TArrayView<FName>& AttributeNames = AttributeNamesByType[AttributeIndex];
	if (AttributeType == FBoneTransformAnimationAttribute::StaticStruct())
	{
		// Bone names are held in skeleton order rather than sorted, so they can only be scanned.
		return FAttributeBindingIndex(AttributeNames.IndexOfByKey(AttributeName));
	}
	else
	{
		// Every other type is sorted with FNameFastLess, so the search has to use that same predicate.
		return FAttributeBindingIndex(Algo::BinarySearch(AttributeNames, AttributeName, FNameFastLess()));
	}
}

const UE::UAF::FPoseValueBundle* UUAFAttributeSchema::GetDefaultAttributeValues(FName SetName) const
{
	using namespace UE::UAF;

	const int32 NamedSetIndex = FindNamedSetIndex(SetName);
	if (NamedSetIndex == INDEX_NONE) [[unlikely]]
	{
		// Set not found
		return nullptr;
	}

	return DefaultAttributeValuesPerNamedSet[NamedSetIndex].Get();
}

TConstArrayView<UE::UAF::EUAFTranslationRetargetMode> UUAFAttributeSchema::GetDefaultRetargetModes(FName SetName) const
{
	using namespace UE::UAF;

	const int32 NamedSetIndex = FindNamedSetIndex(SetName);
	if (NamedSetIndex == INDEX_NONE) [[unlikely]]
	{
		// Set not found
		return {};
	}

	return DefaultRetargetModesPerNamedSet[NamedSetIndex];
}

bool UUAFAttributeSchema::GetUseSourceRetargetModes() const
{
	return bUseSourceRetargetModes;
}

namespace UE::UAF
{
	namespace Private
	{
		// Rejects bindings the bake cannot represent so everything downstream can assert instead of recover.
		// Every problem is reported rather than just the first.
		static bool ValidateBinding(TNonNullPtr<const UAbstractSkeletonSetBinding> Binding)
		{
			const UScriptStruct* const BoneTransformType = FBoneTransformAnimationAttribute::StaticStruct();

			bool bIsValid = true;

			for (const FAbstractSkeleton_AttributeBinding& AttributeBinding : Binding->GetAttributeBindings())
			{
				const FName AttributeName = AttributeBinding.AttributeName;
				const UScriptStruct* const AttributeType = AttributeBinding.GetAttributeType();

				check(AttributeType != BoneTransformType);

				if (AttributeName.IsNone())
				{
					UE_LOGF(LogAnimation, Warning, "'%ls' has an unnamed attribute binding.", *Binding->GetFullName());
					bIsValid = false;
				}

				if (AttributeType == nullptr)
				{
					UE_LOGF(LogAnimation, Warning, "'%ls' has an attribute binding '%ls' with no type.", *Binding->GetFullName(), *AttributeName.ToString());
					bIsValid = false;
				}
			}

			return bIsValid;
		}
	}

	UUAFAttributeSchema* MakeAttributeSchema(TNonNullPtr<const UAbstractSkeletonSetBinding> Binding, const USkeletalMesh* SkeletalMesh)
	{
		using namespace UE::UAF::Private;

		const USkeleton* Skeleton = Binding->GetSkeleton();

		if (Skeleton == nullptr)
		{
			return nullptr;
		}

		if (!ValidateBinding(Binding))
		{
			return nullptr;
		}

		const bool bNeedsKeepAliveFlag = !IsInGameThread();

		UUAFAttributeSchema* Schema = nullptr;

		{
			FGCScopeGuard GCGuard;

			Schema = NewObject<UUAFAttributeSchema>(GetTransientPackage());

			if (bNeedsKeepAliveFlag)
			{
				Schema->SetInternalFlags(EInternalObjectFlags::Async);
			}
		}

		Schema->Init(Binding, SkeletalMesh);

		return Schema;
	}
}
