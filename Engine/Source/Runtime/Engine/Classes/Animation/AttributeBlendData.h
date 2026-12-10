// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Animation/AttributesRuntime.h"


namespace UE
{
	namespace Anim
	{	
		class IAttributeBlendOperator;

		struct FAttributeBlendData
		{
			friend struct Attributes;

		protected:
			static FAttributeBlendData PerContainerWeighted(const TConstArrayView<const FStackAttributeContainer*> SourceAttributes, const TConstArrayView<float> SourceWeights)
			{
				return FAttributeBlendData(SourceAttributes, SourceWeights);
			}

			static FAttributeBlendData PerContainerRemappedWeighted(const TConstArrayView<const FStackAttributeContainer*> SourceAttributes, const TConstArrayView<float> SourceWeights, const TConstArrayView<int32> SourceWeightsIndices)
			{
				return FAttributeBlendData(SourceAttributes, SourceWeights, SourceWeightsIndices);
			}

			static FAttributeBlendData SingleContainerUniformWeighted(const TArrayView<const FStackAttributeContainer* const> SourceAttributes, const float InUniformWeight)
			{
				ensure(SourceAttributes.Num() == 1);
				return FAttributeBlendData(SourceAttributes, InUniformWeight);
			}

			static FAttributeBlendData SingleAdditiveContainerUniformWeighted(const TArrayView<const FStackAttributeContainer* const> SourceAttributes, const float InUniformWeight, EAdditiveAnimationType AdditiveType)
			{
				ensure(SourceAttributes.Num() == 1);
				return FAttributeBlendData(SourceAttributes, InUniformWeight, AdditiveType);
			}

			static FAttributeBlendData SingleAdditiveContainerWithOverrideWeights(const TArrayView<const FStackAttributeContainer* const> SourceAttributes, const TMap<UE::Anim::FAttributeId, float>& InAttributeWeightOverrides, const float InUniformWeight, EAdditiveAnimationType AdditiveType)
			{
				ensure(SourceAttributes.Num() == 1);
				return FAttributeBlendData(SourceAttributes, InAttributeWeightOverrides, InUniformWeight, AdditiveType);
			}

			static FAttributeBlendData PerBoneBlendSamples(const TConstArrayView<const FStackAttributeContainer*> SourceAttributes, TConstArrayView<int32> InPerBoneInterpolationIndices, const TConstArrayView<FBlendSampleData> InBlendSampleDataCache)
			{
				return FAttributeBlendData(SourceAttributes, InPerBoneInterpolationIndices, InBlendSampleDataCache);
			}

			static FAttributeBlendData PerBoneRemappedBlendSamples(const TConstArrayView<const FStackAttributeContainer*> SourceAttributes, TConstArrayView<int32> InPerBoneInterpolationIndices, const TConstArrayView<FBlendSampleData> InBlendSampleDataCache, TConstArrayView<int32> InBlendSampleDataCacheIndices)
			{
				return FAttributeBlendData(SourceAttributes, InPerBoneInterpolationIndices, InBlendSampleDataCache, InBlendSampleDataCacheIndices);
			}

			static FAttributeBlendData PerBoneFilteredWeighted(const FStackAttributeContainer& BaseAttributes, const TConstArrayView<const FStackAttributeContainer*> SourceAttributes, const TConstArrayView<FPerBoneBlendWeight> InPerBoneBlendWeights)
			{
				return FAttributeBlendData(BaseAttributes, SourceAttributes, InPerBoneBlendWeights);
			}

			static FAttributeBlendData PerBoneSingleContainerWeighted(const FStackAttributeContainer& SourceAttributes1, const FStackAttributeContainer& SourceAttributes2, const TConstArrayView<float> WeightsOfSource2)
			{
				return FAttributeBlendData(SourceAttributes1, SourceAttributes2, WeightsOfSource2);
			}
		private:
			// Per-container constructor
			ENGINE_API FAttributeBlendData(const TConstArrayView<const FStackAttributeContainer*> SourceAttributes, const TConstArrayView<float> SourceWeights);

			// Per-container remapped weights constructor
			ENGINE_API FAttributeBlendData(const TConstArrayView<const FStackAttributeContainer*> SourceAttributes, const TConstArrayView<float> SourceWeights, const TConstArrayView<int32> SourceWeightsIndices);

			// Accumulate using a single weight
			ENGINE_API FAttributeBlendData(const TArrayView<const FStackAttributeContainer* const> SourceAttributes, const float InUniformWeight);

			// Additive accumulate using a single weight
			ENGINE_API FAttributeBlendData(const TArrayView<const FStackAttributeContainer* const> SourceAttributes, const float InUniformWeight, EAdditiveAnimationType InAdditiveType);

			// Additive accumulate using a single weight plus optional per attribute override weights
			ENGINE_API FAttributeBlendData(TArrayView<const FStackAttributeContainer* const> SourceAttributes, const TMap<UE::Anim::FAttributeId, float>& InAttributeWeightOverrides, const float InUniformWeight, EAdditiveAnimationType InAdditiveType);

			// Accumulate using BlendSample (per-bone) weight data
			ENGINE_API FAttributeBlendData(const TConstArrayView<const FStackAttributeContainer*> SourceAttributes, TConstArrayView<int32> InPerBoneInterpolationIndices, const TConstArrayView<FBlendSampleData> InBlendSampleDataCache);

			// Accumulate using BlendSample (per-bone) remapped weight data
			ENGINE_API FAttributeBlendData(const TConstArrayView<const FStackAttributeContainer*> SourceAttributes, TConstArrayView<int32> InPerBoneInterpolationIndices, const TConstArrayView<FBlendSampleData> InBlendSampleDataCache, TConstArrayView<int32> InBlendSampleDataCacheIndices);

			// Accumulate (per-bone filtered) using (per-bone) weight data
			ENGINE_API FAttributeBlendData(const FStackAttributeContainer& BaseAttributes, const TConstArrayView<const FStackAttributeContainer*> SourceAttributes, const TConstArrayView<FPerBoneBlendWeight> InPerBoneBlendWeights);

			// Accumulate using (per-bone) weight data for one of the two inputs
			ENGINE_API FAttributeBlendData(const FStackAttributeContainer& SourceAttributes1, const FStackAttributeContainer& SourceAttributes2, const TConstArrayView<float> WeightsOfSource2);

			ENGINE_API FAttributeBlendData();
		private:
			/** Pre-sizes the per-type data from the sources' per-type attribute counts, so the interleaved memstack arrays do not reallocate while filling (a memstack cannot reuse an abandoned block until the mark pops) */
			ENGINE_API void PreAllocateTypeData(TArrayView<const FStackAttributeContainer* const> SourceAttributes);
			ENGINE_API void ProcessAttributes(const FStackAttributeContainer& AttributeContainer, int32 SourceAttributesIndex);

			/** Retrieves the weight on a top-level container basis */
			ENGINE_API float GetContainerWeight(int32 ContainerIndex) const;

			/* Retrieves the weight on a per-bone level basis according to the attribute and bone indices */
			ENGINE_API float GetBoneWeight(int32 AttributeIndex, int32 BoneIndex) const;

			/** Tests for different weight basis */
			ENGINE_API bool HasBoneWeights() const;
			ENGINE_API bool HasContainerWeights() const;
		private:
			/** Typical blends involve two containers and a handful of attributes; inline-first storage keeps those off the memstack (and its per-allocation TLS lookup), larger blends spill to it */
			template<typename ElementType>
			using TBlendDataArray = TArray<ElementType, TInlineAllocator<2, FAnimStackAllocator>>;

			/** Structure containing overlapping attributes */
			struct FAttributeSet
			{
				/** Per-entry blend data pairing attribute value pointer with its weight index */
				struct FEntry
				{
					const uint8* DataPtr;
					int32 WeightIndex;
				};
				TBlendDataArray<FEntry> Entries;

				/** Identifier of the attribute */
				const FAttributeId* Identifier;
				const uint32* IdentifierHash;

				/** Highest weight value, and its weight index, that was processed */
				float HighestWeight;
				int32 HighestWeightedIndex;
			};

			/** Structure representing a unique (non-overlapping) attribute */
			struct FUniqueAttribute
			{
				/** Identifier of the attribute */
				const FAttributeId* Identifier;
				const uint32* IdentifierHash;

				/** Weight index used to map to weight data */
				int32 WeightIndex;

				/** Pointer to attribute value */
				const uint8* DataPtr;
			};

			/** Per attribute-type blend inputs; flat arrays scanned linearly on the precomputed identifier hash */
			struct FPerTypeData
			{
				const UScriptStruct* Type = nullptr;
				/** Processed overlapping attributes */
				TBlendDataArray<FAttributeSet> AttributeSets;
				/** Processed unique (non-overlapping) attributes */
				TBlendDataArray<FUniqueAttribute> UniqueAttributes;
			};
			TBlendDataArray<FPerTypeData> PerTypeData;

			const FPerTypeData& GetActiveTypeData() const
			{
				checkSlow(ActiveTypeData);
				return *ActiveTypeData;
			}

			/** Resolves the registered blend operator for the active type; out-of-line as AttributeTypes.h includes this header transitively */
			const IAttributeBlendOperator& GetActiveTypeOperator() const;

			int32 FindOrAddTypeDataIndex(const UScriptStruct* InType)
			{
				const int32 ExistingTypeDataIndex = PerTypeData.IndexOfByPredicate([InType](const FPerTypeData& TypeData) { return TypeData.Type == InType; });
				if (ExistingTypeDataIndex != INDEX_NONE)
				{
					return ExistingTypeDataIndex;
				}

				PerTypeData.AddDefaulted_GetRef().Type = InType;
				return PerTypeData.Num() - 1;
			}

			FPerTypeData& FindOrAddTypeData(const UScriptStruct* InType)
			{
				return PerTypeData[FindOrAddTypeDataIndex(InType)];
			}

			/* Contains container of per-bone weights */
			TConstArrayView<float> Weights;
			/* Contains container or BlendSampleDataCache remapping indices */
			TConstArrayView<int32> WeightIndices;
			/** Bone level weight data */
			TConstArrayView<FPerBoneBlendWeight> PerBoneWeights;
			/** Blend sample weight data */
			TConstArrayView<int32> PerBoneInterpolationIndices;
			TConstArrayView<FBlendSampleData> BlendSampleDataCache;
			/* Points at the caller-owned per-attribute weight overrides, if any. Aliased (not copied) - the map outlives this transient blend data. */
			const TMap<UE::Anim::FAttributeId, float>* AttributeWeightOverrides = nullptr;

			/** Scopes the per-type iteration API to one type during ForEachAttributeType; mutable as blend data is a single-threaded transient built and consumed within one blend call */
			mutable const FPerTypeData* ActiveTypeData = nullptr;
			/** Container level weight data */
			float UniformWeight;
			/** Valid whenever performing an additive accumulate */
			EAdditiveAnimationType AdditiveType;
			/** Number of containers contributing to a per-bone weighted blend, iterated when ranking their weights at a single bone */
			int32 NumSourceContainers = 0;
			uint8 bPerBoneFilter : 1 = false;
			/** Set by the per-bone weighted ctors; Has{Bone|Container}Weights() key off it */
			uint8 bBoneWeighted : 1 = false;

			inline const TConstArrayView<float>& GetBoneWeights() const { return Weights; }
			inline const TConstArrayView<int32>& GetBlendSampleDataCacheIndices() const { return WeightIndices; }

		public:
			/** Returns the exact number of output entries this blend data will produce for the active attribute type */
			int32 GetNumOutputEntries() const { const FPerTypeData& TypeData = GetActiveTypeData(); return TypeData.AttributeSets.Num() + TypeData.UniqueAttributes.Num(); }

			/** Invokes Function once per attribute type the sources contain, passing that type's registered blend operator and this blend data with its per-type iteration API scoped to the type for the duration of the call */
			template<typename FuncType>
			void ForEachAttributeType(FuncType&& Function) const
			{
				for (const FPerTypeData& TypeData : PerTypeData)
				{
					ActiveTypeData = &TypeData;
					Function(GetActiveTypeOperator(), *this);
				}
				ActiveTypeData = nullptr;
			}

			/** Returns the attribute type the iteration API is currently scoped to */
			const UScriptStruct* GetActiveType() const { return GetActiveTypeData().Type; }

			template<typename AttributeType>
			struct TAttributeSetIterator
			{
				friend struct FAttributeBlendData;
			protected:
				TAttributeSetIterator(const FAttributeBlendData& InData, const FAttributeSet& InCollection) : Data(InData), Collection(InCollection), CurrentIndex(-1) {}
			public:
				/** Return the value for the currently indexed entry in the attribute set */
				const AttributeType& GetValue() const
				{
					check(Collection.Entries.IsValidIndex(CurrentIndex));
					return *(const AttributeType*)Collection.Entries[CurrentIndex].DataPtr;
				}

				/** Returns (container level) weight value for the current attribute's container in the attribute set */
				const float GetWeight() const
				{
					check(Data.HasContainerWeights());
					return Data.GetContainerWeight(Collection.Entries[CurrentIndex].WeightIndex);
				}

				/** Returns (bone level) weight value for the current attribute its bone and container */
				const float GetBoneWeight() const
				{
					check(Data.HasBoneWeights());
					return Data.GetBoneWeight(Collection.Entries[CurrentIndex].WeightIndex, Collection.Identifier->GetIndex());
				}

				/** Returns highest (container level) weighted value for the attribute set */
				const AttributeType& GetHighestWeightedValue() const
				{
					check(Collection.Entries.IsValidIndex(Collection.HighestWeightedIndex));
					return *(const AttributeType*)Collection.Entries[Collection.HighestWeightedIndex].DataPtr;
				}

				/** Returns highest (bone level) weighted value for the attribute set */
				const AttributeType& GetHighestBoneWeightedValue() const
				{
					check(Data.HasBoneWeights());
					int32 HighestIndex = INDEX_NONE;
					float Weight = -1.f;
					for (const FAttributeSet::FEntry& Entry : Collection.Entries)
					{
						const float BoneWeight = Data.GetBoneWeight(Entry.WeightIndex, Collection.Identifier->GetIndex());
						if (BoneWeight > Weight)
						{
							Weight = BoneWeight;
							HighestIndex = static_cast<int32>(&Entry - Collection.Entries.GetData());
						}
					}
					ensure(HighestIndex != INDEX_NONE);
					return *(const AttributeType*)Collection.Entries[HighestIndex].DataPtr;
				}

				/** Returns highest (bone level) weighted value, and its weight for the attribute set */
				void GetHighestBoneWeighted(const AttributeType*& OutAttributePtr, float& OutWeight) const
				{
					check(Data.HasBoneWeights());
					int32 HighestIndex = INDEX_NONE;
					float Weight = -1.f;
					for (const FAttributeSet::FEntry& Entry : Collection.Entries)
					{
						const float BoneWeight = Data.GetBoneWeight(Entry.WeightIndex, Collection.Identifier->GetIndex());
						if (BoneWeight > Weight)
						{
							Weight = BoneWeight;
							HighestIndex = static_cast<int32>(&Entry - Collection.Entries.GetData());
						}
					}
					ensure(HighestIndex != INDEX_NONE);
					OutAttributePtr = (const AttributeType*)Collection.Entries[HighestIndex].DataPtr;
					OutWeight = Weight;
				}

				/** Returns the identifier for the current attribute set */
				const FAttributeId& GetIdentifier() const
				{
					return *Collection.Identifier;
				}

				EAdditiveAnimationType GetAdditiveType() const
				{
					return Data.AdditiveType;
				}

				bool IsFilteredBlend() const
				{
					return Data.bPerBoneFilter;
				}

				/** Cycle through to next entry in the attribute set, returns false if the end was reached */
				bool Next()
				{
					++CurrentIndex;
					return CurrentIndex < Collection.Entries.Num();
				}

				int32 GetIndex() const
				{
					return CurrentIndex;
				}
			protected:
				/** Outer object that creates this */
				const FAttributeBlendData& Data;
				/** Attribute collection for current index */
				const FAttributeSet& Collection;
				int32 CurrentIndex;
			};

			struct TAttributeSetRawIterator
			{
				friend struct FAttributeBlendData;
			protected:
				TAttributeSetRawIterator(const FAttributeBlendData& InData, const FAttributeSet& InCollection) : Data(InData), Collection(InCollection), CurrentIndex(-1) {}
			public:
				/** Return the value for the currently indexed entry in the attribute set */
				const uint8* GetValuePtr() const
				{
					check(Collection.Entries.IsValidIndex(CurrentIndex));
					return Collection.Entries[CurrentIndex].DataPtr;
				}

				/** Returns (container level) weight value for the current attribute's container in the attribute set */
				const float GetWeight() const
				{
					check(Data.HasContainerWeights());
					return Data.GetContainerWeight(Collection.Entries[CurrentIndex].WeightIndex);
				}

				/** Returns (bone level) weight value for the current attribute its bone and container */
				const float GetBoneWeight() const
				{
					check(Data.HasBoneWeights());
					return Data.GetBoneWeight(Collection.Entries[CurrentIndex].WeightIndex, Collection.Identifier->GetIndex());
				}

				/** Returns highest (container level) weighted value for the attribute set */
				const uint8* GetHighestWeightedValue() const
				{
					check(Collection.Entries.IsValidIndex(Collection.HighestWeightedIndex));
					return Collection.Entries[Collection.HighestWeightedIndex].DataPtr;
				}

				/** Returns highest (bone level) weighted value for the attribute set */
				const uint8* GetHighestBoneWeightedValue() const
				{
					check(Data.HasBoneWeights());
					int32 HighestIndex = INDEX_NONE;
					float Weight = -1.f;
					for (const FAttributeSet::FEntry& Entry : Collection.Entries)
					{
						const float BoneWeight = Data.GetBoneWeight(Entry.WeightIndex, Collection.Identifier->GetIndex());
						if (BoneWeight > Weight)
						{
							Weight = BoneWeight;
							HighestIndex = static_cast<int32>(&Entry - Collection.Entries.GetData());
						}
					}
					ensure(HighestIndex != INDEX_NONE);
					return Collection.Entries[HighestIndex].DataPtr;
				}

				/** Returns highest (bone level) weighted value, and its weight for the attribute set */
				void GetHighestBoneWeighted(const uint8* OutAttributePtr, float& OutWeight) const
				{
					check(Data.HasBoneWeights());
					int32 HighestIndex = INDEX_NONE;
					float Weight = -1.f;
					for (const FAttributeSet::FEntry& Entry : Collection.Entries)
					{
						const float BoneWeight = Data.GetBoneWeight(Entry.WeightIndex, Collection.Identifier->GetIndex());
						if (BoneWeight > Weight)
						{
							Weight = BoneWeight;
							HighestIndex = static_cast<int32>(&Entry - Collection.Entries.GetData());
						}
					}
					ensure(HighestIndex != INDEX_NONE);
					OutAttributePtr = Collection.Entries[HighestIndex].DataPtr;
					OutWeight = Weight;
				}

				/** Returns the identifier for the current attribute set */
				const FAttributeId& GetIdentifier() const
				{
					return *Collection.Identifier;
				}

				EAdditiveAnimationType GetAdditiveType() const
				{
					return Data.AdditiveType;
				}

				bool IsFilteredBlend() const
				{
					return Data.bPerBoneFilter;
				}

				/** Cycle through to next entry in the attribute set, returns false if the end was reached */
				bool Next()
				{
					++CurrentIndex;
					return CurrentIndex < Collection.Entries.Num();
				}

				int32 GetIndex() const
				{
					return CurrentIndex;
				}
			protected:
				/** Outer object that creates this */
				const FAttributeBlendData& Data;
				/** Attribute collection for current index */
				const FAttributeSet& Collection;
				int32 CurrentIndex;
			};

			template<typename AttributeType>
			struct TSingleIterator
			{
				friend struct FAttributeBlendData;
			protected:
				TSingleIterator(const FAttributeBlendData& InData, TConstArrayView<FUniqueAttribute> InAttributes)
					: Data(InData), Attributes(InAttributes), CurrentIndex(-1) {}

				const FUniqueAttribute& GetCurrent() const
				{
					check(Attributes.IsValidIndex(CurrentIndex));
					return Attributes[CurrentIndex];
				}
			public:
				/** Cycle through to next unique attribute, returns false if the end was reached */
				bool Next()
				{
					++CurrentIndex;
					return CurrentIndex < Attributes.Num();
				}

				/** Return the value for the currently indexed unique attribute */
				const AttributeType& GetValue() const
				{
					return *(const AttributeType*)GetCurrent().DataPtr;
				}

				/** Return the raw pointer for the currently indexed unique attribute */
				const uint8* GetValuePtr() const
				{
					return GetCurrent().DataPtr;
				}

				/** Returns (container level) weight value for the unique attribute its container */
				const float GetWeight() const
				{
					return Data.GetContainerWeight(GetCurrent().WeightIndex);
				}

				/** Returns (bone level) weight value for the unique attribute its bone and container */
				const float GetBoneWeight() const
				{
					check(Data.HasBoneWeights());
					return Data.GetBoneWeight(GetCurrent().WeightIndex, GetCurrent().Identifier->GetIndex());
				}

				/** Returns whether or not the unique attribute its (bone level) weight is the highest across the containers */
				UE_DEPRECATED(6.0, "IsHighestBoneWeighted has been deprecated")
				bool IsHighestBoneWeighted() const
				{
					check(Data.HasBoneWeights());
					const int32 BoneIndex = GetCurrent().Identifier->GetIndex();
					float HighestWeight = -1.f;
					int32 HighestWeightIndex = INDEX_NONE;
					for (int32 ContainerIndex = 0; ContainerIndex < Data.NumSourceContainers; ++ContainerIndex)
					{
						const float BoneWeight = Data.GetBoneWeight(ContainerIndex, BoneIndex);
						if (BoneWeight > HighestWeight)
						{
							HighestWeight = BoneWeight;
							HighestWeightIndex = ContainerIndex;
						}
					}
					return HighestWeightIndex == GetCurrent().WeightIndex;
				}

				/** Returns the identifier for the current unique attribute */
				const FAttributeId& GetIdentifier() const
				{
					return *GetCurrent().Identifier;
				}

				EAdditiveAnimationType GetAdditiveType() const
				{
					return Data.AdditiveType;
				}

				bool IsFilteredBlend() const
				{
					return Data.bPerBoneFilter;
				}

				const float GetWeightOverride(const FAttributeId& InAttribute) const
				{
					const float* FoundWeight = Data.AttributeWeightOverrides ? Data.AttributeWeightOverrides->Find(InAttribute) : nullptr;
					if (FoundWeight)
					{
						return *FoundWeight;
					}
					return -1.0f;
				}

			protected:
				const FAttributeBlendData& Data;
				TConstArrayView<FUniqueAttribute> Attributes;
				int32 CurrentIndex;
			};

			typedef TSingleIterator<uint8> TSingleRawIterator;
		public:
			template<typename AttributeType>
			void ForEachAttributeSet(TFunctionRef<void(TAttributeSetIterator<AttributeType>&)> ForEachFunction) const
			{
				for (const FAttributeSet& Collection : GetActiveTypeData().AttributeSets)
				{
					TAttributeSetIterator<AttributeType> It(*this, Collection);
					ForEachFunction(It);
				}
			}

			void ForEachAttributeSet(TFunctionRef<void(TAttributeSetRawIterator&)> ForEachFunction) const
			{
				for (const FAttributeSet& Collection : GetActiveTypeData().AttributeSets)
				{
					TAttributeSetRawIterator It(*this, Collection);
					ForEachFunction(It);
				}
			}

			/** Invokes the function once, with an iterator walking all unique attributes through while (It.Next()) */
			template<typename AttributeType>
			void ForEachUniqueAttribute(TFunctionRef<void(TSingleIterator<AttributeType>&)> ForEachFunction) const
			{
				TSingleIterator<AttributeType> It(*this, GetActiveTypeData().UniqueAttributes);
				ForEachFunction(It);
			}

			void ForEachUniqueAttribute(TFunctionRef<void(TSingleRawIterator&)> ForEachFunction) const
			{
				TSingleRawIterator It(*this, GetActiveTypeData().UniqueAttributes);
				ForEachFunction(It);
			}
		};
	}
}
