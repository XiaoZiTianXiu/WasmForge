// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Animation/AttributesRuntime.h"
#include "Animation/AnimData/AnimDataModel.h"
#include "Animation/AnimationSettings.h"
#include "Animation/AnimationAsset.h"
#include "Animation/AttributeCurve.h"
#include "Animation/MirrorDataTable.h"
#include "Stats/Stats.h"
#include "Misc/Optional.h"
#include "StructUtils/InstancedStruct.h"

#include "Animation/AnimRootMotionProvider.h"
#include "Animation/IAttributeBlendOperator.h" 
#include "Animation/AttributeBlendData.h"
#include "Animation/AttributeTypes.h"
#include "AnimationRuntime.h"

namespace UE { namespace Anim {

#if WITH_EDITOR
void Attributes::GetAttributeValue(FStackAttributeContainer& OutAttributes, const FCompactPoseBoneIndex& PoseBoneIndex, const FAnimatedBoneAttribute& Attribute, double CurrentTime)
{
	// Evaluating a single attribute into a stack-based container
	if (Attribute.Identifier.IsValid())
	{
		uint8* AttributeDataPtr = OutAttributes.FindOrAdd(Attribute.Identifier.GetType(), FAttributeId(Attribute.Identifier.GetName(), PoseBoneIndex));
		check(AttributeDataPtr)
		Attribute.Curve.EvaluateToPtr(Attribute.Identifier.GetType(), CurrentTime, AttributeDataPtr);
	}
}
#endif // WITH_EDITOR

/** Overwrites the entries of InOutAttributes with the ones a blend staged in a separate container, leaving the entries of any other attribute type it holds intact */
static void ApplyBlendedAttributes(const FStackAttributeContainer& BlendedAttributes, FStackAttributeContainer& InOutAttributes)
{
	QUICK_SCOPE_CYCLE_COUNTER(STAT_Attributes_ApplyBlendedAttributes);

	const TConstArrayView<TWeakObjectPtr<UScriptStruct>> BlendedTypes = BlendedAttributes.GetUniqueTypesView();
	for (int32 TypeIndex = 0; TypeIndex < BlendedTypes.Num(); ++TypeIndex)
	{
		const UScriptStruct* ScriptStruct = BlendedTypes[TypeIndex].Get();
		const TConstArrayView<FAttributeId> AttributeIdentifiers = BlendedAttributes.GetIdentifiers(TypeIndex);
		const TConstArrayView<FAttributeReference> Values = BlendedAttributes.GetValuesView(TypeIndex);

		for (int32 AttributeIndex = 0; AttributeIndex < AttributeIdentifiers.Num(); ++AttributeIndex)
		{
			uint8* OutAttributeData = InOutAttributes.FindOrAdd(ScriptStruct, AttributeIdentifiers[AttributeIndex]);
			ScriptStruct->CopyScriptStruct(OutAttributeData, Values[AttributeIndex].GetPtr<uint8>());
		}
	}
}

void IAttributeBlendOperator::BlendInPlace(const FAttributeBlendData& BlendData, FStackAttributeContainer* InOutAttributes) const
{
	FStackAttributeContainer BlendedAttributes;
	Blend(BlendData, &BlendedAttributes);
	ApplyBlendedAttributes(BlendedAttributes, *InOutAttributes);
}

void IAttributeBlendOperator::BlendPerBoneInPlace(const FAttributeBlendData& BlendData, FStackAttributeContainer* InOutAttributes) const
{
	FStackAttributeContainer BlendedAttributes;
	BlendPerBone(BlendData, &BlendedAttributes);
	ApplyBlendedAttributes(BlendedAttributes, *InOutAttributes);
}

/** Most blend calls carry no attributes; entry points test this before constructing any blend data so those calls stay no-ops */
static bool AnyContainsTypes(TConstArrayView<const FStackAttributeContainer*> Containers)
{
	for (const FStackAttributeContainer* Container : Containers)
	{
		if (Container->ContainsTypes())
		{
			return true;
		}
	}
	return false;
}

void Attributes::BlendAttributes(TConstArrayView<const FStackAttributeContainer*> SourceAttributes,  TConstArrayView<float> SourceWeights, FStackAttributeContainer& OutAttributes)
{
	QUICK_SCOPE_CYCLE_COUNTER(STAT_BlendAttributes_Indirect);

	if (AnyContainsTypes(SourceAttributes))
	{
		FAttributeBlendData AttributeBlendData = FAttributeBlendData::PerContainerWeighted(SourceAttributes, SourceWeights);
		AttributeBlendData.ForEachAttributeType([&OutAttributes](const IAttributeBlendOperator& Operator, const FAttributeBlendData& BlendData)
		{
			Operator.Blend(BlendData, &OutAttributes);
		});
	}
}

void Attributes::BlendAttributes(TConstArrayView<const FStackAttributeContainer*> SourceAttributes, TConstArrayView<float> SourceWeights, TConstArrayView<int32> SourceWeightsIndices, FStackAttributeContainer& OutAttributes)
{
	QUICK_SCOPE_CYCLE_COUNTER(STAT_BlendAttributes_WeightsIndices);

	if (AnyContainsTypes(SourceAttributes))
	{
		FAttributeBlendData AttributeBlendData = FAttributeBlendData::PerContainerRemappedWeighted(SourceAttributes, SourceWeights, SourceWeightsIndices);
		AttributeBlendData.ForEachAttributeType([&OutAttributes](const IAttributeBlendOperator& Operator, const FAttributeBlendData& BlendData)
		{
			Operator.Blend(BlendData, &OutAttributes);
		});
	}
}

void Attributes::BlendAttributesInPlace(FStackAttributeContainer& InOutSourceAttributes1, const FStackAttributeContainer& SourceAttributes2, const float WeightOfSource1, const float WeightOfSource2)
{
	QUICK_SCOPE_CYCLE_COUNTER(STAT_BlendAttributesInPlace);

	const FStackAttributeContainer* SourceAttributes[] = { &InOutSourceAttributes1, &SourceAttributes2 };
	if (!AnyContainsTypes(SourceAttributes))
	{
		return;
	}

	const float SourceWeights[] = { WeightOfSource1, WeightOfSource2 };

	FAttributeBlendData AttributeBlendData = FAttributeBlendData::PerContainerWeighted(SourceAttributes, SourceWeights);
	AttributeBlendData.ForEachAttributeType([&InOutSourceAttributes1](const IAttributeBlendOperator& Operator, const FAttributeBlendData& BlendData)
	{
		Operator.BlendInPlace(BlendData, &InOutSourceAttributes1);
	});
}

void Attributes::OverrideAttributes(const FStackAttributeContainer& SourceAttributes, FStackAttributeContainer& OutAttributes, float Weight)
{
	QUICK_SCOPE_CYCLE_COUNTER(STAT_OverrideAttributes_Weighted);

	// An empty source overrides nothing, so there is no work to do regardless of the output container
	if (SourceAttributes.ContainsTypes())
	{
		const FStackAttributeContainer* Array[] = { &SourceAttributes };

		// Initialise blend data with uniform float weight; only source types need processing - output-only types have no inputs to override with
		FAttributeBlendData AttributeBlendData = FAttributeBlendData::SingleContainerUniformWeighted(Array, Weight);
		AttributeBlendData.ForEachAttributeType([&OutAttributes](const IAttributeBlendOperator& Operator, const FAttributeBlendData& BlendData)
		{
			Operator.Override(BlendData, &OutAttributes);
		});
	}
}

void Attributes::AccumulateAttributes(const FStackAttributeContainer& SourceAttributes, FStackAttributeContainer& OutAttributes, float Weight, EAdditiveAnimationType AdditiveType)
{
	QUICK_SCOPE_CYCLE_COUNTER(STAT_AccumulateAttributes);

	// An empty source accumulates nothing into the output, so there is no work to do
	if (SourceAttributes.ContainsTypes())
	{
		const FStackAttributeContainer* Array[] = { &SourceAttributes };

		FAttributeBlendData AttributeBlendData = FAttributeBlendData::SingleAdditiveContainerUniformWeighted(Array, Weight, AdditiveType);
		AttributeBlendData.ForEachAttributeType([&OutAttributes](const IAttributeBlendOperator& Operator, const FAttributeBlendData& BlendData)
		{
			Operator.Accumulate(BlendData, &OutAttributes);
		});
	}
}
	
void Attributes::AccumulateAttributesWithOverrideWeights(const FStackAttributeContainer& SourceAttributes, FStackAttributeContainer& OutAttributes, const TMap<FAttributeId, float>& AttributeWeightOverrides, float Weight, EAdditiveAnimationType AdditiveType)
{
	QUICK_SCOPE_CYCLE_COUNTER(STAT_AccumulateAttributesWithOverrideWeights);

	// An empty source accumulates nothing into the output, so there is no work to do
	if (SourceAttributes.ContainsTypes())
	{
		const FStackAttributeContainer* Array[] = { &SourceAttributes };

		FAttributeBlendData AttributeBlendData = FAttributeBlendData::SingleAdditiveContainerWithOverrideWeights(Array, AttributeWeightOverrides, Weight, AdditiveType);
		AttributeBlendData.ForEachAttributeType([&OutAttributes](const IAttributeBlendOperator& Operator, const FAttributeBlendData& BlendData)
		{
			Operator.AccumulateWithOverrideWeights(BlendData, &OutAttributes);
		});
	}
}


void Attributes::ConvertToAdditive(const FStackAttributeContainer& BaseAttributes, FStackAttributeContainer& OutAdditiveAttributes)
{
	QUICK_SCOPE_CYCLE_COUNTER(STAT_SubtractAttributes);

	// Nothing to convert when the base has no attributes
	if (BaseAttributes.ContainsTypes())
	{
		const FStackAttributeContainer* Array[] = { &BaseAttributes };

		// Subtract is simply an accumulate with -1.f blend weight
		FAttributeBlendData AttributeBlendData = FAttributeBlendData::SingleContainerUniformWeighted(Array, 1.f);
		AttributeBlendData.ForEachAttributeType([&OutAdditiveAttributes](const IAttributeBlendOperator& Operator, const FAttributeBlendData& BlendData)
		{
			Operator.ConvertToAdditive(BlendData, &OutAdditiveAttributes);
		});
	}
}

void Attributes::CopyAndRemapAttributes(const FMeshAttributeContainer& SourceAttributes, FStackAttributeContainer& TargetAttributes, const TMap<int32, int32>& BoneMapToSource, const FBoneContainer& RequiredBones)
{
	QUICK_SCOPE_CYCLE_COUNTER(STAT_CopyAndRemapAttributes);

	for (const TWeakObjectPtr<UScriptStruct> WeakScriptStruct : SourceAttributes.GetUniqueTypesView())
	{
		const UScriptStruct* ScriptStruct = WeakScriptStruct.Get();
		const int32 TypeIndex = SourceAttributes.FindTypeIndex(ScriptStruct);
		if (TypeIndex != INDEX_NONE)
		{
			TConstArrayView<FAttributeReference> SourceValues = SourceAttributes.GetValuesView(TypeIndex);
			TConstArrayView<FAttributeId> AttributeIds = SourceAttributes.GetIdentifiers(TypeIndex);

			// Try and remap all the source attributes to their respective new bone indices
			for (int32 EntryIndex = 0; EntryIndex < AttributeIds.Num(); ++EntryIndex)
			{
				const FAttributeId& AttributeId = AttributeIds[EntryIndex];

				const int32* Value = BoneMapToSource.Find(AttributeId.GetIndex());
				// If there is no remapping the attribute will be dropped
				if (Value)
				{
					const FMeshPoseBoneIndex MeshPoseIndex(*Value);
					const FSkeletonPoseBoneIndex RemappedPoseBoneIndex = RequiredBones.GetSkeletonPoseIndexFromMeshPoseIndex(MeshPoseIndex);
					const FCompactPoseBoneIndex CompactPoseIndex = RequiredBones.GetCompactPoseIndexFromSkeletonPoseIndex(RemappedPoseBoneIndex);
					if (CompactPoseIndex.IsValid())
					{
						const FAttributeId NewInfo(AttributeId.GetName(), CompactPoseIndex.GetInt(), AttributeId.GetNamespace());
						uint8* NewAttribute = TargetAttributes.FindOrAdd(ScriptStruct, NewInfo);
						ScriptStruct->CopyScriptStruct(NewAttribute, SourceValues[EntryIndex].GetPtr<void>());
					}
				}
			}
		}
	}
}

void Attributes::InterpolateAttributes(FMeshAttributeContainer& FromAttributes, const FMeshAttributeContainer& ToAttributes, float Alpha)
{
	QUICK_SCOPE_CYCLE_COUNTER(STAT_InterpolateAttributes);

	TSet<TWeakObjectPtr<UScriptStruct>, DefaultKeyFuncs<TWeakObjectPtr<UScriptStruct>>, TInlineSetAllocator<4>> FromUniqueStructs;
	TSet<TWeakObjectPtr<UScriptStruct>, DefaultKeyFuncs<TWeakObjectPtr<UScriptStruct>>, TInlineSetAllocator<4>> ToUniqueStructs;
	TSet<TWeakObjectPtr<UScriptStruct>, DefaultKeyFuncs<TWeakObjectPtr<UScriptStruct>>, TInlineSetAllocator<4>> OverlappingStructs;
	{
		TConstArrayView<TWeakObjectPtr<UScriptStruct>> SourceUniqueTypes = FromAttributes.GetUniqueTypesView();
		TConstArrayView<TWeakObjectPtr<UScriptStruct>> OutUniqueTypes = ToAttributes.GetUniqueTypesView();

		for (const auto& Type : SourceUniqueTypes)
		{
			if (OutUniqueTypes.Contains(Type))
			{
				OverlappingStructs.Add(Type);
			}
			else
			{
				FromUniqueStructs.Add(Type);
			}
		}

		for (const auto& Type : OutUniqueTypes)
		{
			if (!SourceUniqueTypes.Contains(Type))
			{
				ToUniqueStructs.Add(Type);
			}
		}
	}

	// Values are read by index: identifiers and values are index-parallel per type, which spares a type and identifier lookup per entry
	// Handle unique types first
	{
		// From
		for (const TWeakObjectPtr<UScriptStruct>& WeakScriptStruct : FromUniqueStructs)
		{
			const int32 TypeIndex = FromAttributes.FindTypeIndex(WeakScriptStruct.Get());
			TArrayView<FAttributeReference> Values = FromAttributes.GetValuesView(TypeIndex);

			const FInstancedStruct DefaultValue(WeakScriptStruct.Get());
			const IAttributeBlendOperator* Operator = AttributeTypes::GetTypeOperator(WeakScriptStruct);
			for (FAttributeReference& Value : Values)
			{
				// Interpolate, from default value to stored value
				uint8* AttributeData = Value.GetPtr<uint8>();
				Operator->Interpolate(AttributeData, DefaultValue.GetMemory(), 1.f - Alpha, AttributeData);
			}
		}

		// To
		for (const TWeakObjectPtr<UScriptStruct>& WeakScriptStruct : ToUniqueStructs)
		{
			const int32 TypeIndex = ToAttributes.FindTypeIndex(WeakScriptStruct.Get());
			TConstArrayView<FAttributeId> Identifiers = ToAttributes.GetIdentifiers(TypeIndex);
			TConstArrayView<FAttributeReference> Values = ToAttributes.GetValuesView(TypeIndex);

			const IAttributeBlendOperator* Operator = AttributeTypes::GetTypeOperator(WeakScriptStruct);
			for (int32 EntryIndex = 0; EntryIndex < Identifiers.Num(); ++EntryIndex)
			{
				uint8* OutAttributeData = FromAttributes.Add(WeakScriptStruct.Get(), Identifiers[EntryIndex]);
				ensure(OutAttributeData);

				Operator->Interpolate(OutAttributeData, Values[EntryIndex].GetPtr<uint8>(), Alpha, OutAttributeData);
			}
		}
	}

	// Overlapping types
	for (const TWeakObjectPtr<UScriptStruct>& WeakScriptStruct : OverlappingStructs)
	{
		const int32 FromTypeIndex = FromAttributes.FindTypeIndex(WeakScriptStruct.Get());
		TConstArrayView<FAttributeId> FromIdentifiers = FromAttributes.GetIdentifiers(FromTypeIndex);
		TArrayView<FAttributeReference> FromValues = FromAttributes.GetValuesView(FromTypeIndex);
		const int32 ToTypeIndex = ToAttributes.FindTypeIndex(WeakScriptStruct.Get());
		TConstArrayView<FAttributeId> ToIdentifiers = ToAttributes.GetIdentifiers(ToTypeIndex);
		TConstArrayView<FAttributeReference> ToValues = ToAttributes.GetValuesView(ToTypeIndex);

		const IAttributeBlendOperator* Operator = AttributeTypes::GetTypeOperator(WeakScriptStruct);

		// Only one-sided entries interpolate against the default value, so it is built on first use
		TOptional<FInstancedStruct> DefaultValue;
		auto GetDefaultValuePtr = [&DefaultValue, &WeakScriptStruct]() -> const uint8*
		{
			if (!DefaultValue.IsSet())
			{
				DefaultValue.Emplace(WeakScriptStruct.Get());
			}
			return DefaultValue->GetMemory();
		};

		for (int32 EntryIndex = 0; EntryIndex < FromIdentifiers.Num(); ++EntryIndex)
		{
			const int32 ToValueIndex = ToIdentifiers.IndexOfByKey(FromIdentifiers[EntryIndex]);

			// Exists in both, or in From only
			uint8* FromAttributeData = FromValues[EntryIndex].GetPtr<uint8>();
			const uint8* ToAttributeData = ToValueIndex != INDEX_NONE ? ToValues[ToValueIndex].GetPtr<uint8>() : GetDefaultValuePtr();

			Operator->Interpolate(FromAttributeData, ToAttributeData, Alpha, FromAttributeData);
		}

		// Adding entries can reallocate the storage the From views point at, so the To-only entries are collected first and added once those are no longer read
		TArray<int32, TInlineAllocator<8>> ToOnlyIndices;
		for (int32 EntryIndex = 0; EntryIndex < ToIdentifiers.Num(); ++EntryIndex)
		{
			if (FromIdentifiers.IndexOfByKey(ToIdentifiers[EntryIndex]) == INDEX_NONE)
			{
				ToOnlyIndices.Add(EntryIndex);
			}
		}

		for (const int32 ToValueIndex : ToOnlyIndices)
		{
			// Exists only in to
			uint8* FromAttributeData = FromAttributes.Add(WeakScriptStruct.Get(), ToIdentifiers[ToValueIndex]);
			ensure(FromAttributeData);

			Operator->Interpolate(GetDefaultValuePtr(), ToValues[ToValueIndex].GetPtr<uint8>(), Alpha, FromAttributeData);
		}
	}
}

void Attributes::BlendAttributesPerBone(const FStackAttributeContainer& SourceAttributes1, const FStackAttributeContainer& SourceAttributes2, TConstArrayView<float> WeightsOfSource2, FStackAttributeContainer& OutAttributes)
{
	QUICK_SCOPE_CYCLE_COUNTER(STAT_BlendAttributesPerBone);

	if (!SourceAttributes1.ContainsTypes() && !SourceAttributes2.ContainsTypes())
	{
		return;
	}

	FAttributeBlendData AttributeBlendData = FAttributeBlendData::PerBoneSingleContainerWeighted(SourceAttributes1, SourceAttributes2, WeightsOfSource2);
	AttributeBlendData.ForEachAttributeType([&OutAttributes](const IAttributeBlendOperator& Operator, const FAttributeBlendData& BlendData)
	{
		Operator.BlendPerBone(BlendData, &OutAttributes);
	});
}

void Attributes::BlendAttributesPerBone(TConstArrayView<const FStackAttributeContainer*> SourceAttributes, TConstArrayView<int32> PerBoneInterpolationIndices, TConstArrayView<FBlendSampleData> BlendSampleDataCache, FStackAttributeContainer& OutAttributes)
{
	QUICK_SCOPE_CYCLE_COUNTER(STAT_BlendAttributesPerBoneBlendSample);

	if (!AnyContainsTypes(SourceAttributes))
	{
		return;
	}

	// In case there are no per-bone weights the attributes can be blended with container-level weights
	const bool bContainsPerBoneWeights = BlendSampleDataCache[0].PerBoneBlendData.Num() > 0;
	if (bContainsPerBoneWeights)
	{
		FAttributeBlendData AttributeBlendData = FAttributeBlendData::PerBoneBlendSamples(SourceAttributes, PerBoneInterpolationIndices, BlendSampleDataCache);
		AttributeBlendData.ForEachAttributeType([&OutAttributes](const IAttributeBlendOperator& Operator, const FAttributeBlendData& BlendData)
		{
			Operator.BlendPerBone(BlendData, &OutAttributes);
		});
	}
	else
	{
		TArrayView<float> Weights((float*)FMemory_Alloca(BlendSampleDataCache.Num() * sizeof(float)), BlendSampleDataCache.Num());
		for (int32 WeightIndex = 0; WeightIndex < BlendSampleDataCache.Num(); ++WeightIndex)
		{
			Weights[WeightIndex] = BlendSampleDataCache[WeightIndex].GetClampedWeight();
		}

		FAttributeBlendData AttributeBlendData = FAttributeBlendData::PerContainerWeighted(SourceAttributes, Weights);
		AttributeBlendData.ForEachAttributeType([&OutAttributes](const IAttributeBlendOperator& Operator, const FAttributeBlendData& BlendData)
		{
			Operator.Blend(BlendData, &OutAttributes);
		});
	}
}

void Attributes::BlendAttributesPerBone(TConstArrayView<const FStackAttributeContainer*> SourceAttributes, TConstArrayView<int32> PerBoneInterpolationIndices, TConstArrayView<FBlendSampleData> BlendSampleDataCache, TConstArrayView<int32> BlendSampleDataCacheIndices, FStackAttributeContainer& OutAttributes)
{
	QUICK_SCOPE_CYCLE_COUNTER(STAT_BlendAttributesPerBoneBlendSample);

	if (!AnyContainsTypes(SourceAttributes))
	{
		return;
	}

	// In case there are no per-bone weights the attributes can be blended with container-level weights
	const bool bContainsPerBoneWeights = BlendSampleDataCache[0].PerBoneBlendData.Num() > 0;
	if (bContainsPerBoneWeights)
	{
		FAttributeBlendData AttributeBlendData = FAttributeBlendData::PerBoneRemappedBlendSamples(SourceAttributes, PerBoneInterpolationIndices, BlendSampleDataCache, BlendSampleDataCacheIndices);
		AttributeBlendData.ForEachAttributeType([&OutAttributes](const IAttributeBlendOperator& Operator, const FAttributeBlendData& BlendData)
		{
			Operator.BlendPerBone(BlendData, &OutAttributes);
		});
	}
	else
	{
		TArrayView<float> Weights((float*)FMemory_Alloca(BlendSampleDataCacheIndices.Num() * sizeof(float)), BlendSampleDataCacheIndices.Num());
		for (int32 WeightIndex = 0; WeightIndex < BlendSampleDataCacheIndices.Num(); ++WeightIndex)
		{
			Weights[WeightIndex] = BlendSampleDataCache[BlendSampleDataCacheIndices[WeightIndex]].GetClampedWeight();
		}

		FAttributeBlendData AttributeBlendData = FAttributeBlendData::PerContainerWeighted(SourceAttributes, Weights);
		AttributeBlendData.ForEachAttributeType([&OutAttributes](const IAttributeBlendOperator& Operator, const FAttributeBlendData& BlendData)
		{
			Operator.Blend(BlendData, &OutAttributes);
		});
	}
}

void Attributes::BlendAttributesPerBoneInPlace(FStackAttributeContainer& InOutSourceAttributes1, const FStackAttributeContainer& SourceAttributes2, const TArrayView<const float> WeightsOfSource2)
{
	QUICK_SCOPE_CYCLE_COUNTER(STAT_BlendAttributesPerBoneInPlace);

	if (!InOutSourceAttributes1.ContainsTypes() && !SourceAttributes2.ContainsTypes())
	{
		return;
	}

	FAttributeBlendData AttributeBlendData = FAttributeBlendData::PerBoneSingleContainerWeighted(InOutSourceAttributes1, SourceAttributes2, WeightsOfSource2);
	AttributeBlendData.ForEachAttributeType([&InOutSourceAttributes1](const IAttributeBlendOperator& Operator, const FAttributeBlendData& BlendData)
	{
		Operator.BlendPerBoneInPlace(BlendData, &InOutSourceAttributes1);
	});
}

void Attributes::BlendAttributesPerBoneFilter(const FStackAttributeContainer& BaseAttributes, TConstArrayView<const FStackAttributeContainer*> BlendAttributes,  TConstArrayView<FPerBoneBlendWeight> BoneBlendWeights, FStackAttributeContainer& OutAttributes)
{
	QUICK_SCOPE_CYCLE_COUNTER(STAT_BlendAttributesPerBoneFilter);

	if (!BaseAttributes.ContainsTypes() && !AnyContainsTypes(BlendAttributes))
	{
		return;
	}

	FAttributeBlendData AttributeBlendData = FAttributeBlendData::PerBoneFilteredWeighted(BaseAttributes, BlendAttributes, BoneBlendWeights);
	AttributeBlendData.ForEachAttributeType([&OutAttributes](const IAttributeBlendOperator& Operator, const FAttributeBlendData& BlendData)
	{
		Operator.BlendPerBone(BlendData, &OutAttributes);
	});
}

void Attributes::MirrorAttributes(FStackAttributeContainer& CustomAttributes, const UMirrorDataTable& MirrorTable, const TArray<FCompactPoseBoneIndex>& CompactPoseMirrorBones)
{
	struct FMirrorSet
	{
		/** Pointers to attribute values */
		TArray<uint8*, FAnimStackAllocator> DataPtrsA;
		TArray<uint8*, FAnimStackAllocator> DataPtrsB;
		/** Identifier of the attribute */
		TArray <const FAttributeId*, FAnimStackAllocator> IdentifiersA;
		TArray <const FAttributeId*, FAnimStackAllocator> IdentifiersB;
		int32 MirrorIndexA;
		int32 MirrorIndexB;
		void Reset() { DataPtrsA.Reset(); DataPtrsB.Reset(), IdentifiersA.Reset(); IdentifiersB.Reset(); }
	};

	TArray<FMirrorSet, FAnimStackAllocator> MirrorSets;

	auto AddUnique = [&MirrorSets](int32 IndexA, int32 IndexB) -> bool
	{
		for (FMirrorSet& CurSet : MirrorSets)
		{
			if ( (CurSet.MirrorIndexA == IndexA && CurSet.MirrorIndexB == IndexB) ||
				 (CurSet.MirrorIndexB == IndexA && CurSet.MirrorIndexA == IndexB) )
			{
				return false;
			}
		}
		FMirrorSet& NewSet = MirrorSets.Emplace_GetRef();
		NewSet.MirrorIndexA = IndexA;
		NewSet.MirrorIndexB = IndexB;
		return true;
	};

	// Attributes typically sit on only a handful of bones (root motion, custom attrs); keep them inline
	TArray<int32, TInlineAllocator<32>> SortedBoneIndices;
	for (const TWeakObjectPtr<UScriptStruct>& WeakScriptStruct : CustomAttributes.GetUniqueTypesView())
	{
		const int32 TypeIndex = CustomAttributes.FindTypeIndex(WeakScriptStruct.Get());
		if (TypeIndex != INDEX_NONE)
		{
			MirrorSets.Reset();
			TArray<int32> UniqueBoneIndices;
			CustomAttributes.BuildUniqueBoneIndices(TypeIndex, UniqueBoneIndices);
			SortedBoneIndices = UniqueBoneIndices;
			SortedBoneIndices.Sort();

			if(CompactPoseMirrorBones.Num())
			{
			    for (int32 CurBoneIndex : UniqueBoneIndices)
			    {
				    // only handle simple swaps - both entries exist and are different
				    if (CompactPoseMirrorBones.IsValidIndex(CurBoneIndex))
				    {
					    int32 MirrorBoneIndex = CompactPoseMirrorBones[CurBoneIndex].GetInt();
					    if (CurBoneIndex != MirrorBoneIndex && CompactPoseMirrorBones.IsValidIndex(MirrorBoneIndex))
					    {
						    int32 SwapCheckBoneIndex = CompactPoseMirrorBones[MirrorBoneIndex].GetInt();
						    if (SwapCheckBoneIndex == CurBoneIndex && Algo::BinarySearch(SortedBoneIndices, MirrorBoneIndex))
						    {
							    AddUnique(CurBoneIndex, MirrorBoneIndex);
						    }
					    }
				    }				
			    }
			}
            else
            {
				// Deprecated behaviour support, remove when deleting other signature
			    for (int32 CurBoneIndex : UniqueBoneIndices)
			    {
				    // Mirror tables are stored using skeleton indices, but are assumed to be used interchangeably with compact pose indices here.
				    int32 MirrorBoneIndex = MirrorTable.BoneToMirrorBoneIndex[CurBoneIndex].GetInt();
				    int32 SwapCheckBoneIndex = MirrorTable.BoneToMirrorBoneIndex[MirrorBoneIndex].GetInt();
    
				    // only handle simple swaps - both entries exist and are different
				    if (MirrorBoneIndex != INDEX_NONE && CurBoneIndex != INDEX_NONE && CurBoneIndex != MirrorBoneIndex &&
					    SwapCheckBoneIndex == CurBoneIndex && Algo::BinarySearch(SortedBoneIndices, MirrorBoneIndex))
				    {
					    AddUnique(CurBoneIndex, MirrorBoneIndex);
				    }
			    }
			}

			TArrayView<Anim::FAttributeReference> ValuesArray = CustomAttributes.GetValuesView(TypeIndex);
			TConstArrayView<FAttributeId> AttributeIdentifiers = CustomAttributes.GetIdentifiers(TypeIndex);

			// gather attributes that are on mirrored bones 
			for (int32 AttributeIndex = 0; AttributeIndex < AttributeIdentifiers.Num(); ++AttributeIndex)
			{
				const FAttributeId& AttributeIdentifier = AttributeIdentifiers[AttributeIndex];
				uint8* DataPtr = ValuesArray[AttributeIndex].GetPtr<uint8>();
				for (FMirrorSet& CurSet : MirrorSets)
				{
					if (CurSet.MirrorIndexA == AttributeIdentifier.GetIndex())
					{
						CurSet.IdentifiersA.Emplace(&AttributeIdentifier);
						CurSet.DataPtrsA.Emplace(DataPtr);
					}
					else if (CurSet.MirrorIndexB == AttributeIdentifier.GetIndex())
					{
						CurSet.IdentifiersB.Emplace(&AttributeIdentifier);
						CurSet.DataPtrsB.Emplace(DataPtr);
					}
				}
			}

			for (FMirrorSet& CurSet : MirrorSets)
			{
				for (int32 IndexA = 0; IndexA < CurSet.IdentifiersA.Num(); ++IndexA)
				{
					const FAttributeId* IndexAId = CurSet.IdentifiersA[IndexA];
					uint8* IndexADataPtr = CurSet.DataPtrsA[IndexA];
					for (int32 IndexB = 0; IndexB < CurSet.IdentifiersB.Num(); ++IndexB)
					{
						const FAttributeId* IndexBId = CurSet.IdentifiersB[IndexB];
						if (IndexAId->GetName() == IndexBId->GetName() && IndexAId->GetNamespace() == IndexBId->GetNamespace())
						{
							uint8* IndexBDataPtr = CurSet.DataPtrsB[IndexB];
							TWrappedAttribute<FAnimStackAllocator> SwapStruct(WeakScriptStruct.Get());
							WeakScriptStruct->CopyScriptStruct(SwapStruct.GetPtr<void>(), IndexADataPtr);
							WeakScriptStruct->CopyScriptStruct(IndexADataPtr, IndexBDataPtr);
							WeakScriptStruct->CopyScriptStruct(IndexBDataPtr, SwapStruct.GetPtr<void>());
							break;
						}
					}
				}
			}
		} 
	}

	const IAnimRootMotionProvider* RootMotionProvider = IAnimRootMotionProvider::Get();
	
	if (RootMotionProvider != nullptr && MirrorTable.bMirrorRootMotion)
	{
		FTransform RootMotionTransformDelta = FTransform::Identity; 
		if (RootMotionProvider->ExtractRootMotion(CustomAttributes, RootMotionTransformDelta)) 
		{
			auto MirrorTransform = [](const FTransform& SourceTransform, EAxis::Type MirrorAxis) 
			{
				FVector T = SourceTransform.GetTranslation(); 
				T = FAnimationRuntime::MirrorVector(T, MirrorAxis); 
				FQuat Q = SourceTransform.GetRotation();
				Q = FAnimationRuntime::MirrorQuat(Q, MirrorAxis); 

				FVector S = SourceTransform.GetScale3D(); 

				return FTransform(Q, T, S); 
			};

			RootMotionTransformDelta = MirrorTransform(RootMotionTransformDelta, MirrorTable.MirrorAxis); 
			RootMotionProvider->OverrideRootMotion(RootMotionTransformDelta, CustomAttributes);
		}
	}
}

ECustomAttributeBlendType Attributes::GetAttributeBlendType(const FName& InName)
{
	const UAnimationSettings* Settings = UAnimationSettings::Get();
	const ECustomAttributeBlendType* ModePtr = Settings->AttributeBlendModes.Find(InName);
	return ModePtr ? *ModePtr : Settings->DefaultAttributeBlendMode;
}

ECustomAttributeBlendType Attributes::GetAttributeBlendType(const FAttributeId& Info)
{
	return GetAttributeBlendType(Info.GetName());
}

#if WITH_EDITOR
void Attributes::ResampleAttributeCurve(FAttributeCurve& InOutCurve, int32 InTargetKeyCount)
{
	// Do nothing if the target key count is below 2, the curve has no type, or the curve
	// already has InTargetKeyCount keys or fewer.
	if (InTargetKeyCount < 2 || InOutCurve.GetScriptStruct() == nullptr || InOutCurve.GetNumKeys() <= InTargetKeyCount)
	{
		return;
	}

	checkf(InOutCurve.CanEvaluate(), TEXT("ResampleAttributeCurve requires a curve with a valid type and at least one key"));

	const UScriptStruct* ScriptStruct = InOutCurve.GetScriptStruct();

	// Read the time span now. SetKeys resets the curve below and destroys these keys.
	const TArray<FAttributeKey>& Keys = InOutCurve.GetConstRefOfKeys();
	const float FirstTime = Keys[0].Time;
	const float LastTime = Keys.Last().Time;

	TArray<FInstancedStruct> NewValues;
	NewValues.Reserve(InTargetKeyCount);
	for (int32 KeyIndex = 0; KeyIndex < InTargetKeyCount; ++KeyIndex)
	{
		NewValues.Emplace(ScriptStruct);
	}

	// Interpolate the span in double precision, then narrow once. The span can be long enough
	// that accumulating in float visibly shifts the interior key times.
	const double SpanStart = static_cast<double>(FirstTime);
	const double Span = static_cast<double>(LastTime) - SpanStart;

	TArray<float> NewTimes;
	NewTimes.SetNum(InTargetKeyCount);
	for (int32 KeyIndex = 0; KeyIndex < InTargetKeyCount; ++KeyIndex)
	{
		float Time = FirstTime;

		// Keep the first and last key times exact. Do not compute them from the
		// interpolation below. Floating point error could shift the span end points.
		if (KeyIndex == InTargetKeyCount - 1)
		{
			Time = LastTime;
		}
		else if (KeyIndex != 0)
		{
			const double Alpha = static_cast<double>(KeyIndex) / static_cast<double>(InTargetKeyCount - 1);
			Time = static_cast<float>(SpanStart + (Alpha * Span));
		}

		NewTimes[KeyIndex] = Time;
		InOutCurve.EvaluateToPtr(ScriptStruct, Time, NewValues[KeyIndex].GetMutableMemory());
	}

	// Gather every value before the call to SetKeys. SetKeys calls Reset(), and Reset destroys
	// the source keys read above.
	TArray<const void*> NewValuePtrs;
	NewValuePtrs.SetNum(InTargetKeyCount);
	for (int32 KeyIndex = 0; KeyIndex < InTargetKeyCount; ++KeyIndex)
	{
		NewValuePtrs[KeyIndex] = NewValues[KeyIndex].GetMemory();
	}

	InOutCurve.SetKeys(NewTimes, NewValuePtrs);
	InOutCurve.RemoveRedundantKeys();
}
#endif // WITH_EDITOR

void Attributes::BlendAttributes(TConstArrayView<FStackAttributeContainer> SourceAttributes, TConstArrayView<float> SourceWeights,
	FStackAttributeContainer& OutAttributes)
{
	TArray<const FStackAttributeContainer*, TInlineAllocator<8>> AttributePtrs;
	for (const FStackAttributeContainer& Container : SourceAttributes)
	{
		AttributePtrs.Add(&Container);
	}
	BlendAttributes(AttributePtrs, SourceWeights, OutAttributes);
}

void Attributes::BlendAttributes(TConstArrayView<FStackAttributeContainer> SourceAttributes, TConstArrayView<float> SourceWeights,
	TConstArrayView<int32> SourceWeightsIndices, FStackAttributeContainer& OutAttributes)
{
	TArray<const FStackAttributeContainer*, TInlineAllocator<8>> AttributePtrs;
	for (const FStackAttributeContainer& Container : SourceAttributes)
	{
		AttributePtrs.Add(&Container);
	}
	BlendAttributes(AttributePtrs, SourceWeights, SourceWeightsIndices, OutAttributes);
}

void Attributes::BlendAttributesPerBone(TConstArrayView<FStackAttributeContainer> SourceAttributes,
	TConstArrayView<int32> PerBoneInterpolationIndices, TConstArrayView<FBlendSampleData> BlendSampleDataCache,
	FStackAttributeContainer& OutAttributes)
{
	TArray<const FStackAttributeContainer*, TInlineAllocator<8>> AttributePtrs;
	for (const FStackAttributeContainer& Container : SourceAttributes)
	{
		AttributePtrs.Add(&Container);
	}
	BlendAttributesPerBone(AttributePtrs, PerBoneInterpolationIndices, BlendSampleDataCache, OutAttributes);
}

void Attributes::BlendAttributesPerBone(TConstArrayView<FStackAttributeContainer> SourceAttributes,
	TConstArrayView<int32> PerBoneInterpolationIndices, TConstArrayView<FBlendSampleData> BlendSampleDataCache,
	TConstArrayView<int32> BlendSampleDataCacheIndices, FStackAttributeContainer& OutAttributes)
{
	TArray<const FStackAttributeContainer*, TInlineAllocator<8>> AttributePtrs;
	for (const FStackAttributeContainer& Container : SourceAttributes)
	{
		AttributePtrs.Add(&Container);
	}
	BlendAttributesPerBone(AttributePtrs, PerBoneInterpolationIndices, BlendSampleDataCache, BlendSampleDataCacheIndices, OutAttributes);
}

void Attributes::BlendAttributesPerBoneFilter(const FStackAttributeContainer& BaseAttributes,
	TConstArrayView<FStackAttributeContainer> BlendAttributes, TConstArrayView<FPerBoneBlendWeight> BoneBlendWeights,
	FStackAttributeContainer& OutAttributes)
{
	TArray<const FStackAttributeContainer*, TInlineAllocator<8>> AttributePtrs;
	for (const FStackAttributeContainer& Container : BlendAttributes)
	{
		AttributePtrs.Add(&Container);
	}
	BlendAttributesPerBoneFilter(BaseAttributes, AttributePtrs, BoneBlendWeights, OutAttributes);
}
	
}}
