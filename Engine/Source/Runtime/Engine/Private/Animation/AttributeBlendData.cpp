// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "Animation/AttributeBlendData.h"
#include "Animation/AnimationAsset.h"
#include "Animation/AttributesRuntime.h"
#include "Animation/AttributeTypes.h"

namespace UE { namespace Anim {

	FAttributeBlendData::FAttributeBlendData() : UniformWeight(0.f), AdditiveType(AAT_None) {}

	FAttributeBlendData::FAttributeBlendData(const TConstArrayView<const FStackAttributeContainer*> SourceAttributes, TConstArrayView<float> SourceWeights) : UniformWeight(0.f), AdditiveType(AAT_None)
	{
		Weights = SourceWeights;
		PreAllocateTypeData(SourceAttributes);
		for (int32 SourceAttributesIndex = 0; SourceAttributesIndex < SourceAttributes.Num(); ++SourceAttributesIndex)
		{
			const FStackAttributeContainer& CustomAttributes = *SourceAttributes[SourceAttributesIndex];
			ProcessAttributes(CustomAttributes, SourceAttributesIndex);
		}
	}

	FAttributeBlendData::FAttributeBlendData(const TArrayView<const FStackAttributeContainer* const> SourceAttributes, const float InUniformWeight) : UniformWeight(InUniformWeight), AdditiveType(AAT_None)
	{
		PreAllocateTypeData(SourceAttributes);
		for (int32 SourceAttributesIndex = 0; SourceAttributesIndex < SourceAttributes.Num(); ++SourceAttributesIndex)
		{
			const FStackAttributeContainer& CustomAttributes = *SourceAttributes[SourceAttributesIndex];
			ProcessAttributes(CustomAttributes, SourceAttributesIndex);
		}
	}

	FAttributeBlendData::FAttributeBlendData(const TArrayView<const FStackAttributeContainer* const> SourceAttributes, const float InUniformWeight, EAdditiveAnimationType InAdditiveType) : UniformWeight(InUniformWeight), AdditiveType(InAdditiveType)
	{
		PreAllocateTypeData(SourceAttributes);
		for (int32 SourceAttributesIndex = 0; SourceAttributesIndex < SourceAttributes.Num(); ++SourceAttributesIndex)
		{
			const FStackAttributeContainer& CustomAttributes = *SourceAttributes[SourceAttributesIndex];
			ProcessAttributes(CustomAttributes, SourceAttributesIndex);
		}
	}
	
	FAttributeBlendData::FAttributeBlendData(const TArrayView<const FStackAttributeContainer* const> SourceAttributes, const TMap<UE::Anim::FAttributeId, float>& InAttributeWeightOverrides, const float InUniformWeight, EAdditiveAnimationType InAdditiveType) : UniformWeight(InUniformWeight), AdditiveType(InAdditiveType)
	{
		AttributeWeightOverrides = &InAttributeWeightOverrides;

		PreAllocateTypeData(SourceAttributes);
		for (int32 SourceAttributesIndex = 0; SourceAttributesIndex < SourceAttributes.Num(); ++SourceAttributesIndex)
		{
			const FStackAttributeContainer& CustomAttributes = *SourceAttributes[SourceAttributesIndex];
			ProcessAttributes(CustomAttributes, SourceAttributesIndex);
		}
	}

	FAttributeBlendData::FAttributeBlendData(const TConstArrayView<const FStackAttributeContainer*> SourceAttributes, TConstArrayView<int32> InPerBoneInterpolationIndices, const TConstArrayView<FBlendSampleData> InBlendSampleDataCache) : UniformWeight(0.f), AdditiveType(AAT_None)
	{
		PerBoneInterpolationIndices = InPerBoneInterpolationIndices;
		BlendSampleDataCache = InBlendSampleDataCache;
		bBoneWeighted = true;
		NumSourceContainers = SourceAttributes.Num();

		PreAllocateTypeData(SourceAttributes);
		for (int32 SourceAttributesIndex = 0; SourceAttributesIndex < SourceAttributes.Num(); ++SourceAttributesIndex)
		{
			const FStackAttributeContainer& CustomAttributes = *SourceAttributes[SourceAttributesIndex];
			ProcessAttributes(CustomAttributes, SourceAttributesIndex);
		}
	}

	FAttributeBlendData::FAttributeBlendData(const TConstArrayView<const FStackAttributeContainer*> SourceAttributes, TConstArrayView<int32> InPerBoneInterpolationIndices, const TConstArrayView<FBlendSampleData> InBlendSampleDataCache, TConstArrayView<int32> InBlendSampleDataCacheIndices) : UniformWeight(0.f), AdditiveType(AAT_None)
	{
		PerBoneInterpolationIndices = InPerBoneInterpolationIndices;
		BlendSampleDataCache = InBlendSampleDataCache;
		WeightIndices = InBlendSampleDataCacheIndices;
		bBoneWeighted = true;
		NumSourceContainers = SourceAttributes.Num();

		PreAllocateTypeData(SourceAttributes);
		for (int32 SourceAttributesIndex = 0; SourceAttributesIndex < SourceAttributes.Num(); ++SourceAttributesIndex)
		{
			const FStackAttributeContainer& CustomAttributes = *SourceAttributes[SourceAttributesIndex];
			ProcessAttributes(CustomAttributes, SourceAttributesIndex);
		}
	}

	FAttributeBlendData::FAttributeBlendData(const FStackAttributeContainer& BaseAttributes, const TConstArrayView<const FStackAttributeContainer*> SourceAttributes, const TConstArrayView<FPerBoneBlendWeight> InPerBoneBlendWeights) : UniformWeight(0.f), AdditiveType(AAT_None), bPerBoneFilter(true)
	{
		PerBoneWeights = InPerBoneBlendWeights;
		bBoneWeighted = true;
		NumSourceContainers = SourceAttributes.Num() + 1;

		TArray<const FStackAttributeContainer*, TInlineAllocator<9>> AllContainers;
		AllContainers.Add(&BaseAttributes);
		AllContainers.Append(SourceAttributes.GetData(), SourceAttributes.Num());
		PreAllocateTypeData(AllContainers);

		ProcessAttributes(BaseAttributes, 0);

		for (int32 SourceAttributesIndex = 0; SourceAttributesIndex < SourceAttributes.Num(); ++SourceAttributesIndex)
		{
			const FStackAttributeContainer& CustomAttributes = *SourceAttributes[SourceAttributesIndex];
			ProcessAttributes(CustomAttributes, SourceAttributesIndex + 1);
		}
	}

	FAttributeBlendData::FAttributeBlendData(const FStackAttributeContainer& SourceAttributes1, const FStackAttributeContainer& SourceAttributes2, const TConstArrayView<float> WeightsOfSource2) : UniformWeight(0.f), AdditiveType(AAT_None)
	{
		Weights = WeightsOfSource2;
		bBoneWeighted = true;
		NumSourceContainers = 2;

		const FStackAttributeContainer* BothContainers[] = { &SourceAttributes1, &SourceAttributes2 };
		PreAllocateTypeData(BothContainers);

		ProcessAttributes(SourceAttributes1, 0);
		ProcessAttributes(SourceAttributes2, 1);
	}

	FAttributeBlendData::FAttributeBlendData(const TConstArrayView<const FStackAttributeContainer*> SourceAttributes, const TConstArrayView<float> SourceWeights, const TConstArrayView<int32> SourceWeightsIndices) : UniformWeight(0.f), AdditiveType(AAT_None)
	{
		Weights = SourceWeights;
		WeightIndices = SourceWeightsIndices;

		PreAllocateTypeData(SourceAttributes);
		for (int32 SourceAttributesIndex = 0; SourceAttributesIndex < SourceAttributes.Num(); ++SourceAttributesIndex)
		{
			const FStackAttributeContainer& CustomAttributes = *SourceAttributes[SourceAttributesIndex];
			ProcessAttributes(CustomAttributes, SourceAttributesIndex);
		}
	}

	void FAttributeBlendData::PreAllocateTypeData(TArrayView<const FStackAttributeContainer* const> SourceAttributes)
	{
		// Pre-allocate arrays according to maximum potential entries needed
		TArray<int32, TInlineAllocator<8>> TotalCounts;
		for (const FStackAttributeContainer* Container : SourceAttributes)
		{
			const TConstArrayView<TWeakObjectPtr<UScriptStruct>> ContainerTypes = Container->GetUniqueTypesView();
			for (int32 TypeIndex = 0; TypeIndex < ContainerTypes.Num(); ++TypeIndex)
			{
				// TotalCounts grows in lockstep with PerTypeData, indexed alike
				const int32 TypeDataIndex = FindOrAddTypeDataIndex(ContainerTypes[TypeIndex].Get());
				if (TypeDataIndex == TotalCounts.Num())
				{
					TotalCounts.Add(0);
				}
				TotalCounts[TypeDataIndex] += Container->GetIdentifiers(TypeIndex).Num();
			}
		}

		for (int32 TypeDataIndex = 0; TypeDataIndex < PerTypeData.Num(); ++TypeDataIndex)
		{
			// Upper bound: every attribute lands as a unique; overlapping entries migrate into sets, which are left to grow on demand
			PerTypeData[TypeDataIndex].UniqueAttributes.Reserve(TotalCounts[TypeDataIndex]);
		}
	}

	const IAttributeBlendOperator& FAttributeBlendData::GetActiveTypeOperator() const
	{
		const IAttributeBlendOperator* TypeOperator = AttributeTypes::GetTypeOperator(GetActiveTypeData().Type);
		checkf(TypeOperator, TEXT("Missing blend operator for attribute type %s"), *GetActiveTypeData().Type->GetName());
		return *TypeOperator;
	}

	void FAttributeBlendData::ProcessAttributes(const FStackAttributeContainer& AttributeContainer, int32 SourceAttributesIndex)
	{
		// Typeless containers are the common case
		if (!AttributeContainer.ContainsTypes())
		{
			return;
		}

		auto AddAttributeToSet = [this](FAttributeSet& AttributeSet, const uint8* DataPtr, int32 WeightIndex)
		{
			AttributeSet.Entries.Add({ DataPtr, WeightIndex });

			// Only track highest-weighted container when using container-level weights (not per-bone)
			if (HasContainerWeights())
			{
				const float Weight = GetContainerWeight(WeightIndex);
				if (Weight > AttributeSet.HighestWeight)
				{
					AttributeSet.HighestWeight = Weight;
					AttributeSet.HighestWeightedIndex = AttributeSet.Entries.Num() - 1;
				}
			}
		};

		const int32 WeightIndex = SourceAttributesIndex;
		const TConstArrayView<TWeakObjectPtr<UScriptStruct>> ContainerTypes = AttributeContainer.GetUniqueTypesView();
		for (int32 TypeIndex = 0; TypeIndex < ContainerTypes.Num(); ++TypeIndex)
		{
			FPerTypeData& TypeData = FindOrAddTypeData(ContainerTypes[TypeIndex].Get());

			TConstArrayView<FAttributeReference> ValuesArray = AttributeContainer.GetValuesView(TypeIndex);
			TConstArrayView<FAttributeId> AttributeIdentifiers = AttributeContainer.GetIdentifiers(TypeIndex);
			TConstArrayView<uint32> AttributeIdentifierHashes = AttributeContainer.GetIdentifierHashes(TypeIndex);

			// First container to contribute this type: nothing to overlap with, and one container cannot repeat identifiers - append all as uniques scan-free
			if (TypeData.AttributeSets.IsEmpty() && TypeData.UniqueAttributes.IsEmpty())
			{
				TypeData.UniqueAttributes.Reserve(AttributeIdentifiers.Num());
				for (int32 AttributeIndex = 0; AttributeIndex < AttributeIdentifiers.Num(); ++AttributeIndex)
				{
					FUniqueAttribute& NewUniqueAttribute = TypeData.UniqueAttributes.AddDefaulted_GetRef();
					NewUniqueAttribute.Identifier = &AttributeIdentifiers[AttributeIndex];
					NewUniqueAttribute.IdentifierHash = &AttributeIdentifierHashes[AttributeIndex];
					NewUniqueAttribute.WeightIndex = WeightIndex;
					NewUniqueAttribute.DataPtr = ValuesArray[AttributeIndex].GetPtr<uint8>();
				}

				continue;
			}

			for (int32 AttributeIndex = 0; AttributeIndex < AttributeIdentifiers.Num(); ++AttributeIndex)
			{
				const FAttributeId& AttributeIdentifier = AttributeIdentifiers[AttributeIndex];
				const uint32& AttributeIdentifierHash = AttributeIdentifierHashes[AttributeIndex];

				// Hash first, identifier on the hit: two identifiers that collide must not be grouped into one set
				const auto MatchesIdentifier = [&AttributeIdentifier, AttributeIdentifierHash](const auto& Element) { return *Element.IdentifierHash == AttributeIdentifierHash && *Element.Identifier == AttributeIdentifier; };
				if (FAttributeSet* ExistingSet = TypeData.AttributeSets.FindByPredicate(MatchesIdentifier))
				{
					// Add entry to the existing set
					AddAttributeToSet(*ExistingSet, ValuesArray[AttributeIndex].GetPtr<uint8>(), WeightIndex);
				}
				else if (FUniqueAttribute* ExistingUnique = TypeData.UniqueAttributes.FindByPredicate(MatchesIdentifier))
				{
					// Promote unique to a set: copy by value, the remove below reorders the array
					const FUniqueAttribute ExistingUniqueAttribute = *ExistingUnique;
					TypeData.UniqueAttributes.RemoveAtSwap(UE_PTRDIFF_TO_INT32(ExistingUnique - TypeData.UniqueAttributes.GetData()), EAllowShrinking::No);

					FAttributeSet& AttributeSet = TypeData.AttributeSets.AddDefaulted_GetRef();
					AttributeSet.Identifier = &AttributeIdentifier;
					AttributeSet.IdentifierHash = &AttributeIdentifierHash;
					AttributeSet.HighestWeight = -1.f;
					AttributeSet.HighestWeightedIndex = -1;

					// Add existing data then new data
					AddAttributeToSet(AttributeSet, ExistingUniqueAttribute.DataPtr, ExistingUniqueAttribute.WeightIndex);
					AddAttributeToSet(AttributeSet, ValuesArray[AttributeIndex].GetPtr<uint8>(), WeightIndex);
				}
				else
				{
					// Create a unique attribute
					FUniqueAttribute& NewUniqueAttribute = TypeData.UniqueAttributes.AddDefaulted_GetRef();
					NewUniqueAttribute.Identifier = &AttributeIdentifier;
					NewUniqueAttribute.IdentifierHash = &AttributeIdentifierHash;
					NewUniqueAttribute.WeightIndex = WeightIndex;
					NewUniqueAttribute.DataPtr = ValuesArray[AttributeIndex].GetPtr<uint8>();
				}
			}
		}
	}

	float FAttributeBlendData::GetContainerWeight(int32 ContainerIndex) const
	{
		// Check for float weights
		if (Weights.Num())
		{
			int32 WeightIndex = ContainerIndex;

			// Remap weight index if necessary
			if (WeightIndices.Num())
			{
				check(WeightIndices.IsValidIndex(ContainerIndex));
				WeightIndex = WeightIndices[ContainerIndex];
			}

			return Weights[WeightIndex];
		}

		return UniformWeight;
	}

	float FAttributeBlendData::GetBoneWeight(int32 ContainerIndex, int32 BoneIndex) const
	{
		// Check for FPerBoneBlendWeight data
		if (PerBoneWeights.Num())
		{
			ensure(PerBoneWeights.IsValidIndex(BoneIndex));

			// The ContainerIndex is offset by one when doing a filtered bone blend, as the Base Attributes take the 0 index
			if ((PerBoneWeights[BoneIndex].SourceIndex + 1) == ContainerIndex)
			{
				return PerBoneWeights[BoneIndex].BlendWeight;
			}
			// The base attributes weighting is the inverse of the filtered bone weight
			else if (ContainerIndex == 0)
			{
				return 1.0f - PerBoneWeights[BoneIndex].BlendWeight;
			}
		}

		// Check for float bone weights
		if (GetBoneWeights().Num())
		{
			ensure(Weights.IsValidIndex(BoneIndex));

			float BoneWeight = GetBoneWeights()[BoneIndex];
			// First attribute containers weighting is the inverse of the second container its weights
			BoneWeight = ContainerIndex == 0 ? 1.f - BoneWeight : BoneWeight;
			return BoneWeight;
		}

		// Check for FBlendSampleData data 
		if (BlendSampleDataCache.Num())
		{
			// Remap index if necessary
			const int32 SampleDataIndex = GetBlendSampleDataCacheIndices().Num() ? GetBlendSampleDataCacheIndices()[ContainerIndex] : ContainerIndex;
						
			const FBlendSampleData& BlendSampleData = BlendSampleDataCache[SampleDataIndex];
			const int32 PerBoneIndex = PerBoneInterpolationIndices[BoneIndex];

			// Blend-sample blending is only performed when they contain per-bone weights, if INDEX_NONE or out of range use the total weight instead
			if (PerBoneIndex != INDEX_NONE && BlendSampleData.PerBoneBlendData.IsValidIndex(PerBoneIndex))
			{
				return BlendSampleData.PerBoneBlendData[PerBoneIndex];
			}
			else
			{
				return BlendSampleData.GetClampedWeight();
			}
		}

		return 0.f;
	}

	bool FAttributeBlendData::HasBoneWeights() const
	{
		return bBoneWeighted;
	}
	bool FAttributeBlendData::HasContainerWeights() const
	{
		return !bBoneWeighted;
	}
}}
