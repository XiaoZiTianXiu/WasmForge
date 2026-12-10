// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Animation/AttributeBlendData.h"
#include "Animation/AttributeTraits.h"
#include "Animation/IAttributeBlendOperator.h"
#include "Animation/CustomAttributes.h"
#include "Templates/EnableIf.h"

#include "HAL/Platform.h"
 
namespace UE
{
	namespace Anim
	{
		/** Default blend operator used for any registered attribute type, when no user-defined operator has been specified
			Using TEnableIf to select appropriate behaviour according to TAttributeTypeTraits<Type>::IsBlendable value for AttributeType template */
		template<typename AttributeType>
		class TAttributeBlendOperator : public IAttributeBlendOperator
		{
		public:
			/** Begin IAttributeBlendOperator overrides */
			virtual void Accumulate(const FAttributeBlendData& BlendData, FStackAttributeContainer* OutAttributes) const final { Accumulate_Internal<AttributeType>(BlendData, OutAttributes); }
			virtual void AccumulateWithOverrideWeights(const FAttributeBlendData& BlendData, FStackAttributeContainer* OutAttributes) const final { AccumulateWithOverrideWeights_Internal<AttributeType>(BlendData, OutAttributes); }
			virtual void Interpolate(const void* FromData, const void* ToData, float Alpha, void* InOutData) const final { Interpolate_Internal<AttributeType>(FromData, ToData, Alpha, InOutData); }
			virtual void Override(const FAttributeBlendData& BlendData, FStackAttributeContainer* OutAttributes) const final { Override_Internal<AttributeType>(BlendData, OutAttributes); }
			virtual void Blend(const FAttributeBlendData& BlendData, FStackAttributeContainer* OutAttributes) const final
			{
				// The unchecked adds below require a fresh output for this type; a populated one is cleared so the result is still the blend of the sources
				if (!ensure(OutAttributes->IsTypeEmpty(AttributeType::StaticStruct())))
				{
					OutAttributes->RemoveAll<AttributeType>();
				}
				Blend_Internal<AttributeType>(BlendData, OutAttributes);
			}
			virtual void BlendInPlace(const FAttributeBlendData& BlendData, FStackAttributeContainer* InOutAttributes) const final { BlendInPlace_Internal<AttributeType>(BlendData, InOutAttributes); }
			virtual void BlendPerBone(const FAttributeBlendData& BlendData, FStackAttributeContainer* OutAttributes) const final
			{
				// The unchecked adds below require a fresh output for this type; a populated one is cleared so the result is still the blend of the sources
				if (!ensure(OutAttributes->IsTypeEmpty(AttributeType::StaticStruct())))
				{
					OutAttributes->RemoveAll<AttributeType>();
				}
				BlendPerBone_Internal<AttributeType>(BlendData, OutAttributes);
			}
			virtual void BlendPerBoneInPlace(const FAttributeBlendData& BlendData, FStackAttributeContainer* InOutAttributes) const final { BlendPerBoneInPlace_Internal<AttributeType>(BlendData, InOutAttributes); }
			virtual void ConvertToAdditive(const FAttributeBlendData& BlendData, FStackAttributeContainer* OutAdditiveAttributes) const final { ConvertToAdditive_Internal<AttributeType>(BlendData, OutAdditiveAttributes); }
			/** End IAttributeBlendOperator overrides */

		protected:
			/** Blend operation for blendable attribute types */
			template <typename Type>
			inline typename TEnableIf<TAttributeTypeTraits<Type>::IsBlendable, void>::Type Blend_Internal(const FAttributeBlendData& BlendData, FStackAttributeContainer* OutAttributes) const
			{
				BlendData.ForEachAttributeSet<AttributeType>([OutAttributes](typename FAttributeBlendData::template TAttributeSetIterator<AttributeType>& It) -> void
				{
					const FAttributeId& Identifier = It.GetIdentifier();
					const ECustomAttributeBlendType BlendType = Attributes::GetAttributeBlendType(Identifier);

					AttributeType* OutAttributePtr = OutAttributes->AddUnchecked<AttributeType>(Identifier);
					AttributeType& OutAttribute = (*OutAttributePtr);

					if (BlendType == ECustomAttributeBlendType::Override)
					{
						// Not iterating over each attribute, but just picking highest weighted value
						OutAttribute = It.GetHighestWeightedValue();
					}
					else
					{
						// Iterate over each attribute while accumulating final value according to provided weightings
						while (It.Next())
						{
							const AttributeType& Attribute = It.GetValue();
							const float AttributeWeight = It.GetWeight();

							if (It.GetIndex() == 0)
							{
								OutAttribute = Attribute;
								OutAttribute = Attribute.Multiply(AttributeWeight);
							}
							else
							{
								OutAttribute.Accumulate(Attribute, AttributeWeight, It.GetAdditiveType());
							}
						}

						if constexpr (UE::Anim::TAttributeTypeTraits<AttributeType>::RequiresNormalization)
						{
							OutAttribute.Normalize();
						}
					}
				});

				BlendData.ForEachUniqueAttribute<AttributeType>([OutAttributes](typename FAttributeBlendData::template TSingleIterator<AttributeType>& It) -> void
				{
					while (It.Next())
					{
						const AttributeType& Attribute = It.GetValue();
						const float AttributeWeight = It.GetWeight();
						const FAttributeId& Identifier = It.GetIdentifier();
						const ECustomAttributeBlendType BlendType = Attributes::GetAttributeBlendType(Identifier);

						AttributeType* OutAttributePtr = OutAttributes->AddUnchecked<AttributeType>(Identifier);
						AttributeType& OutAttribute = (*OutAttributePtr);

						// Choose between weighted (blended) assignment vs override
						if (BlendType == ECustomAttributeBlendType::Override)
						{
							OutAttribute = Attribute;
						}
						else
						{
							OutAttribute.Interpolate(Attribute, AttributeWeight);
						}

						if constexpr (UE::Anim::TAttributeTypeTraits<AttributeType>::RequiresNormalization)
						{
							OutAttribute.Normalize();
						}
					}
				});				
			}

			/** Blend operation for non-blendable attribute types */
			template <typename Type>
			inline typename TEnableIf<!TAttributeTypeTraits<Type>::IsBlendable, void>::Type Blend_Internal(const FAttributeBlendData& BlendData, FStackAttributeContainer* OutAttributes) const
			{			
				BlendData.ForEachAttributeSet<AttributeType>([OutAttributes](typename FAttributeBlendData::template TAttributeSetIterator<AttributeType>& It) -> void
				{
					// Not iterating over each attribute, but just picking highest weighted value
					OutAttributes->AddUnchecked<AttributeType>(It.GetIdentifier(), It.GetHighestWeightedValue());
				});

				BlendData.ForEachUniqueAttribute<AttributeType>([OutAttributes](typename FAttributeBlendData::template TSingleIterator<AttributeType>& It) -> void
				{
					while (It.Next())
					{
						const FAttributeId& Identifier = It.GetIdentifier();
						OutAttributes->AddUnchecked<AttributeType>(Identifier, It.GetValue());
					}
				});
			}

			/* Blend operation for blendable attribute types, using the first of the two inputs as the output container */
			template <typename Type>
			inline typename TEnableIf<TAttributeTypeTraits<Type>::IsBlendable, void>::Type BlendInPlace_Internal(const FAttributeBlendData& BlendData, FStackAttributeContainer* InOutAttributes) const
			{
				BlendData.ForEachAttributeSet<AttributeType>([InOutAttributes](typename FAttributeBlendData::template TAttributeSetIterator<AttributeType>& It) -> void
				{
					const FAttributeId& Identifier = It.GetIdentifier();

					// Part of both inputs, so the entry holding the first input its value is expected to be contained already
					AttributeType* OutAttributePtr = InOutAttributes->Find<AttributeType>(Identifier);
					if (!ensure(OutAttributePtr))
					{
						return;
					}

					AttributeType& OutAttribute = *OutAttributePtr;

					const ECustomAttributeBlendType BlendType = Attributes::GetAttributeBlendType(Identifier);
					if (BlendType == ECustomAttributeBlendType::Override)
					{
						// Not iterating over each attribute, but just picking highest weighted value
						OutAttribute = It.GetHighestWeightedValue();
					}
					else
					{
						// Iterate over each attribute while accumulating final value according to provided weightings
						while (It.Next())
						{
							const AttributeType& Attribute = It.GetValue();
							const float AttributeWeight = It.GetWeight();

							if (It.GetIndex() == 0)
							{
								// Attribute aliases OutAttribute, the multiplication is applied to a temporary value
								OutAttribute = Attribute.Multiply(AttributeWeight);
							}
							else
							{
								OutAttribute.Accumulate(Attribute, AttributeWeight, It.GetAdditiveType());
							}
						}

						if constexpr (UE::Anim::TAttributeTypeTraits<AttributeType>::RequiresNormalization)
						{
							OutAttribute.Normalize();
						}
					}
				});

				/** Attribute that is unique to the second input, and therefore missing from the output container */
				struct FMissingAttribute
				{
					const FAttributeId* Identifier;
					const AttributeType* Value;
					float Weight;
				};

				// Adding entries invalidates the attribute identifiers BlendData refers to, so the missing ones are only added once
				// it is no longer iterated over. Their data lives in the second input, which is left untouched by any of the additions.
				TArray<FMissingAttribute, FAnimStackAllocator> MissingAttributes;

				BlendData.ForEachUniqueAttribute<AttributeType>([InOutAttributes, &MissingAttributes](typename FAttributeBlendData::template TSingleIterator<AttributeType>& It) -> void
				{
					while (It.Next())
					{
						const FAttributeId& Identifier = It.GetIdentifier();

						AttributeType* OutAttributePtr = InOutAttributes->Find<AttributeType>(Identifier);
						if (!OutAttributePtr)
						{
							MissingAttributes.Add(FMissingAttribute{ &Identifier, &It.GetValue(), It.GetWeight() });
							continue;
						}

						// Unique to the first input, so the contained value is interpolated towards the type its default value
						AttributeType& OutAttribute = *OutAttributePtr;

						const ECustomAttributeBlendType BlendType = Attributes::GetAttributeBlendType(Identifier);
						if (BlendType != ECustomAttributeBlendType::Override)
						{
							AttributeType BlendedAttribute;
							BlendedAttribute.Interpolate(OutAttribute, It.GetWeight());
							OutAttribute = BlendedAttribute;
						}

						if constexpr (UE::Anim::TAttributeTypeTraits<AttributeType>::RequiresNormalization)
						{
							OutAttribute.Normalize();
						}
					}
				});

				for (const FMissingAttribute& MissingAttribute : MissingAttributes)
				{
					const ECustomAttributeBlendType BlendType = Attributes::GetAttributeBlendType(*MissingAttribute.Identifier);

					AttributeType& OutAttribute = *InOutAttributes->AddUnchecked<AttributeType>(*MissingAttribute.Identifier);
					if (BlendType == ECustomAttributeBlendType::Override)
					{
						OutAttribute = *MissingAttribute.Value;
					}
					else
					{
						OutAttribute.Interpolate(*MissingAttribute.Value, MissingAttribute.Weight);
					}

					if constexpr (UE::Anim::TAttributeTypeTraits<AttributeType>::RequiresNormalization)
					{
						OutAttribute.Normalize();
					}
				}
			}

			/* Blend operation for non-blendable attribute types, using the first of the two inputs as the output container */
			template <typename Type>
			inline typename TEnableIf<!TAttributeTypeTraits<Type>::IsBlendable, void>::Type BlendInPlace_Internal(const FAttributeBlendData& BlendData, FStackAttributeContainer* InOutAttributes) const
			{
				BlendData.ForEachAttributeSet<AttributeType>([InOutAttributes](typename FAttributeBlendData::template TAttributeSetIterator<AttributeType>& It) -> void
				{
					AttributeType* OutAttribute = InOutAttributes->Find<AttributeType>(It.GetIdentifier());
					if (!ensure(OutAttribute))
					{
						return;
					}

					// Not iterating over each attribute, but just picking highest weighted value
					const AttributeType& HighestWeightedValue = It.GetHighestWeightedValue();
					if (OutAttribute != &HighestWeightedValue)
					{
						AttributeType::StaticStruct()->CopyScriptStruct(OutAttribute, &HighestWeightedValue);
					}
				});

				/** Attribute that is unique to the second input, and therefore missing from the output container */
				struct FMissingAttribute
				{
					const FAttributeId* Identifier;
					const AttributeType* Value;
				};

				// Adding entries invalidates the attribute identifiers BlendData refers to, so the missing ones are only added once
				// it is no longer iterated over. Their data lives in the second input, which is left untouched by any of the additions.
				TArray<FMissingAttribute, FAnimStackAllocator> MissingAttributes;

				BlendData.ForEachUniqueAttribute<AttributeType>([InOutAttributes, &MissingAttributes](typename FAttributeBlendData::template TSingleIterator<AttributeType>& It) -> void
				{
					while (It.Next())
					{
						// Values that are unique to the first input are kept as-is, non-blendable attributes are never weighted down
						const FAttributeId& Identifier = It.GetIdentifier();
						if (!InOutAttributes->Find<AttributeType>(Identifier))
						{
							MissingAttributes.Add(FMissingAttribute{ &Identifier, &It.GetValue() });
						}
					}
				});

				for (const FMissingAttribute& MissingAttribute : MissingAttributes)
				{
					InOutAttributes->AddUnchecked<AttributeType>(*MissingAttribute.Identifier, *MissingAttribute.Value);
				}
			}

			/* Per-bone weighted blend operation for blendable attribute types */
			template <typename Type>
			inline typename TEnableIf<TAttributeTypeTraits<Type>::IsBlendable, void>::Type BlendPerBone_Internal(const FAttributeBlendData& BlendData, FStackAttributeContainer* OutAttributes) const
			{
				BlendData.ForEachAttributeSet<AttributeType>([this, OutAttributes](typename FAttributeBlendData::template TAttributeSetIterator<AttributeType>& It) -> void
				{
					const FAttributeId& Identifier = It.GetIdentifier();
					const ECustomAttributeBlendType BlendType = Attributes::GetAttributeBlendType(Identifier);

					AttributeType* OutAttributePtr = OutAttributes->AddUnchecked<AttributeType>(Identifier);
					AttributeType& OutAttribute = *OutAttributePtr;

					if (BlendType == ECustomAttributeBlendType::Override)
					{
						// Not iterating over each attribute, but just picking highest weighted value
						OutAttribute = It.GetHighestBoneWeightedValue();
					}
					else
					{
						while (It.Next())
						{
							const float AttributeWeight = It.GetBoneWeight();
							const AttributeType& Attribute = It.GetValue();
							if (FAnimWeight::IsFullWeight(AttributeWeight))
							{
								OutAttribute = Attribute;
								break;
							}
							else
							{
								if (It.GetIndex() == 0)
								{
									OutAttribute = Attribute.Multiply(AttributeWeight);
								}
								else
								{
									OutAttribute.Accumulate(Attribute, AttributeWeight, It.GetAdditiveType());
								}
							}
						}
						
						if constexpr (UE::Anim::TAttributeTypeTraits<AttributeType>::RequiresNormalization)
						{
							OutAttribute.Normalize();
						}
					}
				});

				BlendData.ForEachUniqueAttribute<AttributeType>([OutAttributes](typename FAttributeBlendData::template TSingleIterator<AttributeType>& It) -> void
				{
					while (It.Next())
					{
						const FAttributeId& Identifier = It.GetIdentifier();

						const float AttributeWeight = It.GetBoneWeight();
						AttributeType* OutAttributePtr = OutAttributes->AddUnchecked<AttributeType>(Identifier);
						AttributeType& OutAttribute = *OutAttributePtr;

						const ECustomAttributeBlendType BlendType = Attributes::GetAttributeBlendType(Identifier);
						if (BlendType == ECustomAttributeBlendType::Override)
						{
							OutAttribute = It.GetValue();
						}
						else
						{
							// Freshly added, so interpolate from the type's default value towards the source
							OutAttribute.Interpolate(It.GetValue(), AttributeWeight);
						}

						if constexpr (UE::Anim::TAttributeTypeTraits<AttributeType>::RequiresNormalization)
						{
							OutAttribute.Normalize();
						}
					}
				});
			}

			/* Per-bone weighted blend operation for non-blendable attribute types */
			template <typename Type>
			inline typename TEnableIf<!TAttributeTypeTraits<Type>::IsBlendable, void>::Type BlendPerBone_Internal(const FAttributeBlendData& BlendData, FStackAttributeContainer* OutAttributes) const
			{
				BlendData.ForEachAttributeSet<AttributeType>([OutAttributes](typename FAttributeBlendData::template TAttributeSetIterator<AttributeType>& It) -> void
				{
					OutAttributes->AddUnchecked<AttributeType>(It.GetIdentifier(), It.GetHighestBoneWeightedValue());
				});

				BlendData.ForEachUniqueAttribute<AttributeType>([OutAttributes](typename FAttributeBlendData::template TSingleIterator<AttributeType>& It) -> void
				{
					while (It.Next())
					{
						// Freshly added, so the unique attribute always keeps its single source value regardless of weighting
						OutAttributes->AddUnchecked<AttributeType>(It.GetIdentifier(), It.GetValue());
					}
				});				
			}
			
			/* Per-bone weighted blend operation for blendable attribute types, using the first of the two inputs as the output container */
			template <typename Type>
			inline typename TEnableIf<TAttributeTypeTraits<Type>::IsBlendable, void>::Type BlendPerBoneInPlace_Internal(const FAttributeBlendData& BlendData, FStackAttributeContainer* InOutAttributes) const
			{
				BlendData.ForEachAttributeSet<AttributeType>([InOutAttributes](typename FAttributeBlendData::template TAttributeSetIterator<AttributeType>& It) -> void
				{
					const FAttributeId& Identifier = It.GetIdentifier();

					// Part of both inputs, so the entry holding the first input its value is expected to be contained already
					AttributeType* OutAttributePtr = InOutAttributes->Find<AttributeType>(Identifier);
					if (!ensure(OutAttributePtr))
					{
						return;
					}

					AttributeType& OutAttribute = *OutAttributePtr;

					const ECustomAttributeBlendType BlendType = Attributes::GetAttributeBlendType(Identifier);
					if (BlendType == ECustomAttributeBlendType::Override)
					{
						// Not iterating over each attribute, but just picking highest weighted value
						OutAttribute = It.GetHighestBoneWeightedValue();
					}
					else
					{
						while (It.Next())
						{
							const float AttributeWeight = It.GetBoneWeight();
							const AttributeType& Attribute = It.GetValue();
							if (FAnimWeight::IsFullWeight(AttributeWeight))
							{
								OutAttribute = Attribute;
								break;
							}
							else if (It.GetIndex() == 0)
							{
								// Attribute aliases OutAttribute, the multiplication is applied to a temporary value
								OutAttribute = Attribute.Multiply(AttributeWeight);
							}
							else
							{
								OutAttribute.Accumulate(Attribute, AttributeWeight, It.GetAdditiveType());
							}
						}

						if constexpr (UE::Anim::TAttributeTypeTraits<AttributeType>::RequiresNormalization)
						{
							OutAttribute.Normalize();
						}
					}
				});

				/** Attribute that is unique to the second input, and therefore missing from the output container */
				struct FMissingAttribute
				{
					const FAttributeId* Identifier;
					const AttributeType* Value;
					float Weight;
				};

				// Adding entries invalidates the attribute identifiers BlendData refers to, so the missing ones are only added once
				// it is no longer iterated over. Their data lives in the second input, which is left untouched by any of the additions.
				TArray<FMissingAttribute, FAnimStackAllocator> MissingAttributes;

				BlendData.ForEachUniqueAttribute<AttributeType>([InOutAttributes, &MissingAttributes](typename FAttributeBlendData::template TSingleIterator<AttributeType>& It) -> void
				{
					while (It.Next())
					{
						const FAttributeId& Identifier = It.GetIdentifier();

						AttributeType* OutAttributePtr = InOutAttributes->Find<AttributeType>(Identifier);
						if (!OutAttributePtr)
						{
							MissingAttributes.Add(FMissingAttribute{ &Identifier, &It.GetValue(), It.GetBoneWeight() });
							continue;
						}

						// Unique to the first input, so the contained value is interpolated towards the type its default value
						AttributeType& OutAttribute = *OutAttributePtr;

						const ECustomAttributeBlendType BlendType = Attributes::GetAttributeBlendType(Identifier);
						if (BlendType != ECustomAttributeBlendType::Override)
						{
							AttributeType BlendedAttribute;
							BlendedAttribute.Interpolate(OutAttribute, It.GetBoneWeight());
							OutAttribute = BlendedAttribute;
						}

						if constexpr (UE::Anim::TAttributeTypeTraits<AttributeType>::RequiresNormalization)
						{
							OutAttribute.Normalize();
						}
					}
				});

				for (const FMissingAttribute& MissingAttribute : MissingAttributes)
				{
					const ECustomAttributeBlendType BlendType = Attributes::GetAttributeBlendType(*MissingAttribute.Identifier);

					AttributeType& OutAttribute = *InOutAttributes->AddUnchecked<AttributeType>(*MissingAttribute.Identifier);
					if (BlendType == ECustomAttributeBlendType::Override)
					{
						OutAttribute = *MissingAttribute.Value;
					}
					else
					{
						OutAttribute.Interpolate(*MissingAttribute.Value, MissingAttribute.Weight);
					}

					if constexpr (UE::Anim::TAttributeTypeTraits<AttributeType>::RequiresNormalization)
					{
						OutAttribute.Normalize();
					}
				}
			}

			/* Per-bone weighted blend operation for non-blendable attribute types, using the first of the two inputs as the output container */
			template <typename Type>
			inline typename TEnableIf<!TAttributeTypeTraits<Type>::IsBlendable, void>::Type BlendPerBoneInPlace_Internal(const FAttributeBlendData& BlendData, FStackAttributeContainer* InOutAttributes) const
			{
				BlendData.ForEachAttributeSet<AttributeType>([InOutAttributes](typename FAttributeBlendData::template TAttributeSetIterator<AttributeType>& It) -> void
				{
					AttributeType* OutAttribute = InOutAttributes->Find<AttributeType>(It.GetIdentifier());
					if (!ensure(OutAttribute))
					{
						return;
					}

					const AttributeType& HighestBoneWeightedValue = It.GetHighestBoneWeightedValue();
					if (OutAttribute != &HighestBoneWeightedValue)
					{
						AttributeType::StaticStruct()->CopyScriptStruct(OutAttribute, &HighestBoneWeightedValue);
					}
				});

				/** Attribute that is unique to the second input, and therefore missing from the output container */
				struct FMissingAttribute
				{
					const FAttributeId* Identifier;
					const AttributeType* Value;
				};

				// Adding entries invalidates the attribute identifiers BlendData refers to, so the missing ones are only added once
				// it is no longer iterated over. Their data lives in the second input, which is left untouched by any of the additions.
				TArray<FMissingAttribute, FAnimStackAllocator> MissingAttributes;

				BlendData.ForEachUniqueAttribute<AttributeType>([InOutAttributes, &MissingAttributes](typename FAttributeBlendData::template TSingleIterator<AttributeType>& It) -> void
				{
					while (It.Next())
					{
						// Values that are unique to the first input are kept as-is, non-blendable attributes are never weighted down
						const FAttributeId& Identifier = It.GetIdentifier();
						if (!InOutAttributes->Find<AttributeType>(Identifier))
						{
							MissingAttributes.Add(FMissingAttribute{ &Identifier, &It.GetValue() });
						}
					}
				});

				for (const FMissingAttribute& MissingAttribute : MissingAttributes)
				{
					InOutAttributes->AddUnchecked<AttributeType>(*MissingAttribute.Identifier, *MissingAttribute.Value);
				}
			}

			/* Override operation for blendable attribute types */
			template <typename Type>
			inline typename TEnableIf<TAttributeTypeTraits<Type>::IsBlendable, void>::Type Override_Internal(const FAttributeBlendData& BlendData, FStackAttributeContainer* OutAttributes) const
			{
				BlendData.ForEachUniqueAttribute<AttributeType>([OutAttributes](typename FAttributeBlendData::template TSingleIterator<AttributeType>& It) -> void
				{
					while (It.Next())
					{
						const AttributeType& Attribute = It.GetValue();
						const FAttributeId& Identifier = It.GetIdentifier();

						// Find or add as the attribute might already exist, so Add would fail
						AttributeType& OutAttribute = *OutAttributes->FindOrAdd<AttributeType>(Identifier);

						const float AttributeWeight = It.GetWeight();
						OutAttribute = Attribute.Multiply(AttributeWeight);

						if constexpr (UE::Anim::TAttributeTypeTraits<AttributeType>::RequiresNormalization)
						{
							OutAttribute.Normalize();
						}
					}
				});
			}

			/* Override operation for non-blendable attribute types */
			template <typename Type>
			inline typename TEnableIf<!TAttributeTypeTraits<Type>::IsBlendable, void>::Type Override_Internal(const FAttributeBlendData& BlendData, FStackAttributeContainer* OutAttributes) const
			{
				BlendData.ForEachUniqueAttribute<AttributeType>([OutAttributes](typename FAttributeBlendData::template TSingleIterator<AttributeType>& It) -> void
				{
					while (It.Next())
					{
						const AttributeType& Attribute = It.GetValue();
						const FAttributeId& Identifier = It.GetIdentifier();

						// Find or add as the attribute might already exist, so Add would fail
						AttributeType& OutAttribute = *OutAttributes->FindOrAdd<AttributeType>(Identifier);
						AttributeType::StaticStruct()->CopyScriptStruct(&OutAttribute, &Attribute);
					}
				});
			}			

			/* Accumulate operation for blendable attribute types */
			template <typename Type>
			inline typename TEnableIf<TAttributeTypeTraits<Type>::IsBlendable, void>::Type Accumulate_Internal(const FAttributeBlendData& BlendData, FStackAttributeContainer* OutAttributes) const
			{
				BlendData.ForEachUniqueAttribute<AttributeType>([OutAttributes](typename FAttributeBlendData::template TSingleIterator<AttributeType>& It) -> void
				{
					while (It.Next())
					{
						const AttributeType& Attribute = It.GetValue();
						const FAttributeId& Identifier = It.GetIdentifier();
						bool bAdded = false;
						AttributeType* OutAttributePtr = OutAttributes->FindOrAdd<AttributeType>(Identifier, bAdded);
						AttributeType& OutAttribute = *OutAttributePtr;
						
						// Accumulate with weighted add
						const float AttributeWeight = It.GetWeight();
						if (!bAdded)
						{						
							OutAttribute.Accumulate(Attribute, AttributeWeight, It.GetAdditiveType());
						}
						else
						{
							OutAttribute = Attribute.Multiply(AttributeWeight);							
						}

						if constexpr (UE::Anim::TAttributeTypeTraits<AttributeType>::RequiresNormalization)
						{
							OutAttribute.Normalize();
						}
					}
				});
			}

			/* Accumulate operation for non-blendable attribute types */
			template <typename Type>
			inline typename TEnableIf<!TAttributeTypeTraits<Type>::IsBlendable, void>::Type Accumulate_Internal(const FAttributeBlendData& BlendData, FStackAttributeContainer* OutAttributes) const
			{
				BlendData.ForEachUniqueAttribute<AttributeType>([OutAttributes](typename FAttributeBlendData::template TSingleIterator<AttributeType>& It) -> void
				{
					while (It.Next())
					{						
						const AttributeType& Attribute = It.GetValue();
						const FAttributeId& Identifier = It.GetIdentifier();
						bool bAdded = false;
						AttributeType* OutAttributePtr = OutAttributes->FindOrAdd<AttributeType>(Identifier, bAdded);
						AttributeType& OutAttribute = *OutAttributePtr;

						// 'Accumulate' value if the attribute did not yet exist, or based upon being the highest weighted attribute
						const float AttributeWeight = It.GetWeight();
						if (bAdded || AttributeWeight > 0.5f)
						{
							AttributeType::StaticStruct()->CopyScriptStruct(OutAttributePtr, &Attribute);
						}
					}
				});
			}
			
			/* Accumulate operation for blendable attribute types with optional per attribute weight overrides */
			template <typename Type>
			inline typename TEnableIf<TAttributeTypeTraits<Type>::IsBlendable, void>::Type AccumulateWithOverrideWeights_Internal(const FAttributeBlendData& BlendData, FStackAttributeContainer* OutAttributes) const
			{
				BlendData.ForEachUniqueAttribute<AttributeType>([OutAttributes](typename FAttributeBlendData::template TSingleIterator<AttributeType>& It) -> void
				{
					while (It.Next())
					{
						const AttributeType& Attribute = It.GetValue();
						const FAttributeId& Identifier = It.GetIdentifier();
						bool bAdded = false;
						AttributeType* OutAttributePtr = OutAttributes->FindOrAdd<AttributeType>(Identifier, bAdded);
						AttributeType& OutAttribute = *OutAttributePtr;
						
						float AttributeWeight = It.GetWeightOverride(Identifier);
						if (AttributeWeight <= -1.0)
						{
							AttributeWeight = It.GetWeight();
						}
						
						// Accumulate with weighted add
						if (!bAdded)
						{						
							OutAttribute.Accumulate(Attribute, AttributeWeight, It.GetAdditiveType());
						}
						else
						{
							OutAttribute = Attribute.Multiply(AttributeWeight);							
						}

						if constexpr (UE::Anim::TAttributeTypeTraits<AttributeType>::RequiresNormalization)
						{
							OutAttribute.Normalize();
						}
					}
				});
			}

			/* Accumulate operation for non-blendable attribute types with optional per attribute weight overrides */
			template <typename Type>
			inline typename TEnableIf<!TAttributeTypeTraits<Type>::IsBlendable, void>::Type AccumulateWithOverrideWeights_Internal(const FAttributeBlendData& BlendData, FStackAttributeContainer* OutAttributes) const
			{
				BlendData.ForEachUniqueAttribute<AttributeType>([OutAttributes](typename FAttributeBlendData::template TSingleIterator<AttributeType>& It) -> void
				{
					while (It.Next())
					{						
						const AttributeType& Attribute = It.GetValue();
						const FAttributeId& Identifier = It.GetIdentifier();
						bool bAdded = false;
						AttributeType* OutAttributePtr = OutAttributes->FindOrAdd<AttributeType>(Identifier, bAdded);
						AttributeType& OutAttribute = *OutAttributePtr;
						
						float AttributeWeight = It.GetWeightOverride(Identifier);
						if (AttributeWeight <= -1.0)
						{
							AttributeWeight = It.GetWeight();
						}
						
						// 'Accumulate' value if the attribute did not yet exist, or based upon being the highest weighted attribute
						if (bAdded || AttributeWeight > 0.5f)
						{
							AttributeType::StaticStruct()->CopyScriptStruct(OutAttributePtr, &Attribute);
						}
					}
				});
			}

			/* Make additive operation for blendable attribute types */
			template <typename Type>
			inline typename TEnableIf<TAttributeTypeTraits<Type>::IsBlendable, void>::Type ConvertToAdditive_Internal(const FAttributeBlendData& BlendData, FStackAttributeContainer* OutAdditiveAttributes) const
			{
				BlendData.ForEachUniqueAttribute<AttributeType>([OutAdditiveAttributes](typename FAttributeBlendData::template TSingleIterator<AttributeType>& It) -> void
				{
					while (It.Next())
					{
						const AttributeType& Attribute = It.GetValue();
						const FAttributeId& Identifier = It.GetIdentifier();
						AttributeType* OutAttributePtr = OutAdditiveAttributes->FindOrAdd<AttributeType>(Identifier);
						AttributeType& OutAttribute = *OutAttributePtr;

						OutAttribute.MakeAdditive(Attribute);

						if constexpr (UE::Anim::TAttributeTypeTraits<AttributeType>::RequiresNormalization)
						{
							OutAttribute.Normalize();
						}
					}
				});
			}

			/* Make additive operation for non-blendable attribute types */
			template <typename Type>
			inline typename TEnableIf<!TAttributeTypeTraits<Type>::IsBlendable, void>::Type ConvertToAdditive_Internal(const FAttributeBlendData& BlendData, FStackAttributeContainer* OutAdditiveAttributes) const
			{
				BlendData.ForEachUniqueAttribute<AttributeType>([OutAdditiveAttributes](typename FAttributeBlendData::template TSingleIterator<AttributeType>& It) -> void
				{
					while (It.Next())
					{
						const AttributeType& Attribute = It.GetValue();
						const FAttributeId& Identifier = It.GetIdentifier();
						bool bAdded = false;
						AttributeType* OutAttributePtr = OutAdditiveAttributes->FindOrAdd<AttributeType>(Identifier, bAdded);
						AttributeType& OutAttribute = *OutAttributePtr;

						// 'Accumulate' value if the attribute did not yet exist, or based upon being the highest weighted attribute
						const float AttributeWeight = It.GetWeight();
						if (bAdded)
						{
							AttributeType::StaticStruct()->CopyScriptStruct(OutAttributePtr, &Attribute);
						}
					}
				});
			}
			
			/* Interpolate operation for blendable; non-step interpolated attribute types */
			template <typename Type>
			inline typename TEnableIf<TAttributeTypeTraits<Type>::IsBlendable && !TAttributeTypeTraits<AttributeType>::StepInterpolate, void>::Type Interpolate_Internal(const void* FromData, const void* ToData, float Alpha, void* InOutData) const
			{
				const AttributeType& TypedFrom = *(const AttributeType*)FromData;
				const AttributeType& TypedTo = *(const AttributeType*)ToData;
				AttributeType& Output = *(AttributeType*)InOutData;				

				Output = TypedFrom;
				Output.Interpolate(TypedTo, Alpha);

				if constexpr (UE::Anim::TAttributeTypeTraits<AttributeType>::RequiresNormalization)
				{
					Output.Normalize();
				}
			}

			/* Interpolate operation for non-blendable; step interpolated attribute types */
			template <typename Type>
			inline typename TEnableIf<!TAttributeTypeTraits<Type>::IsBlendable || TAttributeTypeTraits<AttributeType>::StepInterpolate, void>::Type Interpolate_Internal(const void* FromData, const void* ToData, float Alpha, void* InOutData) const
			{
				// Determine stepped value to copy
				const void* CopySource = Alpha > 0.5f ? ToData : FromData;
				// Using CopyScriptStruct as assignment operator might not be implemented for attribute type
				AttributeType::StaticStruct()->CopyScriptStruct(InOutData, CopySource);
			}
		};

		class FNonBlendableAttributeBlendOperator : public IAttributeBlendOperator
		{
		public:
			FNonBlendableAttributeBlendOperator(const UScriptStruct* InScriptStruct) : ScriptStructPtr(InScriptStruct) {}; 
			
			/** Begin IAttributeBlendOperator overrides */
			virtual void Accumulate(const FAttributeBlendData& BlendData, FStackAttributeContainer* OutAttributes) const final
			{
				checkSlow(BlendData.GetActiveType() == ScriptStructPtr.Get());
				BlendData.ForEachUniqueAttribute([&, OutAttributes](FAttributeBlendData::TSingleRawIterator& It) -> void
				{
					while (It.Next())
					{						
						const uint8* Attribute= It.GetValuePtr();
						const FAttributeId& Identifier = It.GetIdentifier();
						bool bAdded = false;
						uint8* OutAttributePtr = OutAttributes->FindOrAdd(ScriptStructPtr.Get(), Identifier, bAdded);

						// 'Accumulate' value if the attribute did not yet exist, or based upon being the highest weighted attribute
						const float AttributeWeight = It.GetWeight();
						if (bAdded || AttributeWeight > 0.5f)
						{
							ScriptStructPtr.Get()->CopyScriptStruct(OutAttributePtr, Attribute);
						}
					}
				});
			};
			
			virtual void AccumulateWithOverrideWeights(const FAttributeBlendData& BlendData, FStackAttributeContainer* OutAttributes) const final
			{
				checkSlow(BlendData.GetActiveType() == ScriptStructPtr.Get());
				BlendData.ForEachUniqueAttribute([&, OutAttributes](FAttributeBlendData::TSingleRawIterator& It) -> void
				{
					while (It.Next())
					{						
						const uint8* Attribute= It.GetValuePtr();
						const FAttributeId& Identifier = It.GetIdentifier();
						bool bAdded = false;
						uint8* OutAttributePtr = OutAttributes->FindOrAdd(ScriptStructPtr.Get(), Identifier, bAdded);

						float AttributeWeight = It.GetWeightOverride(Identifier);
						if (AttributeWeight <= -1.0)
						{
							AttributeWeight = It.GetWeight();
						}
						
						// 'Accumulate' value if the attribute did not yet exist, or based upon being the highest weighted attribute
						if (bAdded || AttributeWeight > 0.5f)
						{
							ScriptStructPtr.Get()->CopyScriptStruct(OutAttributePtr, Attribute);
						}
					}
				});
			};
			
			virtual void Interpolate(const void* FromData, const void* ToData, float Alpha, void* InOutData) const final
			{
				// Determine stepped value to copy
				const void* CopySource = Alpha > 0.5f ? ToData : FromData;
				// Using CopyScriptStruct as assignment operator might not be implemented for attribute type
				ScriptStructPtr.Get()->CopyScriptStruct(InOutData, CopySource);	
			};
			virtual void Override(const FAttributeBlendData& BlendData, FStackAttributeContainer* OutAttributes) const final
			{
				checkSlow(BlendData.GetActiveType() == ScriptStructPtr.Get());
				BlendData.ForEachUniqueAttribute([&, OutAttributes](FAttributeBlendData::TSingleRawIterator& It) -> void
				{
					while (It.Next())
					{
						const uint8* Attribute = It.GetValuePtr();
						const FAttributeId& Identifier = It.GetIdentifier();

						// Find or add as the attribute might already exist, so Add would fail
						uint8* OutAttribute = OutAttributes->FindOrAdd(ScriptStructPtr.Get(),Identifier);
						ScriptStructPtr.Get()->CopyScriptStruct(OutAttribute, Attribute);
					}
				});
			};
			virtual void Blend(const FAttributeBlendData& BlendData, FStackAttributeContainer* OutAttributes) const final
			{
				checkSlow(BlendData.GetActiveType() == ScriptStructPtr.Get());
				// The unchecked adds below require a fresh output for this type; a populated one is cleared so the result is still the blend of the sources
				if (!ensure(OutAttributes->IsTypeEmpty(ScriptStructPtr.Get())))
				{
					OutAttributes->RemoveAll(ScriptStructPtr.Get());
				}
				BlendData.ForEachAttributeSet([&, OutAttributes](FAttributeBlendData::TAttributeSetRawIterator& It) -> void
				{
					// Not iterating over each attribute, but just picking highest weighted value
					OutAttributes->AddUnchecked(ScriptStructPtr.Get(), It.GetIdentifier(), It.GetHighestWeightedValue());
				});

				BlendData.ForEachUniqueAttribute([&, OutAttributes](FAttributeBlendData::TSingleRawIterator& It) -> void
				{
					while (It.Next())
					{
						// Freshly added, so the unique attribute always keeps its single source value regardless of weighting
						OutAttributes->AddUnchecked(ScriptStructPtr.Get(), It.GetIdentifier(), It.GetValuePtr());
					}
				});
			};
			virtual void BlendInPlace(const FAttributeBlendData& BlendData, FStackAttributeContainer* InOutAttributes) const final
			{
				checkSlow(BlendData.GetActiveType() == ScriptStructPtr.Get());
				BlendData.ForEachAttributeSet([this, InOutAttributes](FAttributeBlendData::TAttributeSetRawIterator& It) -> void
				{
					uint8* OutAttribute = InOutAttributes->Find(ScriptStructPtr.Get(), It.GetIdentifier());
					if (!ensure(OutAttribute))
					{
						return;
					}

					// Not iterating over each attribute, but just picking highest weighted value
					const uint8* HighestWeightedValue = It.GetHighestWeightedValue();
					if (OutAttribute != HighestWeightedValue)
					{
						ScriptStructPtr.Get()->CopyScriptStruct(OutAttribute, HighestWeightedValue);
					}
				});

				/** Attribute that is unique to the second input, and therefore missing from the output container */
				struct FMissingAttribute
				{
					const FAttributeId* Identifier;
					const uint8* Value;
				};

				// Adding entries invalidates the attribute identifiers BlendData refers to, so the missing ones are only added once
				// it is no longer iterated over. Their data lives in the second input, which is left untouched by any of the additions.
				TArray<FMissingAttribute, FAnimStackAllocator> MissingAttributes;

				BlendData.ForEachUniqueAttribute([this, InOutAttributes, &MissingAttributes](FAttributeBlendData::TSingleRawIterator& It) -> void
				{
					while (It.Next())
					{
						// Values that are unique to the first input are kept as-is, non-blendable attributes are never weighted down
						const FAttributeId& Identifier = It.GetIdentifier();
						if (!InOutAttributes->Find(ScriptStructPtr.Get(), Identifier))
						{
							MissingAttributes.Add(FMissingAttribute{ &Identifier, It.GetValuePtr() });
						}
					}
				});

				for (const FMissingAttribute& MissingAttribute : MissingAttributes)
				{
					InOutAttributes->AddUnchecked(ScriptStructPtr.Get(), *MissingAttribute.Identifier, MissingAttribute.Value);
				}
			};
			virtual void BlendPerBone(const FAttributeBlendData& BlendData, FStackAttributeContainer* OutAttributes) const final
			{
				checkSlow(BlendData.GetActiveType() == ScriptStructPtr.Get());
				// The unchecked adds below require a fresh output for this type; a populated one is cleared so the result is still the blend of the sources
				if (!ensure(OutAttributes->IsTypeEmpty(ScriptStructPtr.Get())))
				{
					OutAttributes->RemoveAll(ScriptStructPtr.Get());
				}
				BlendData.ForEachAttributeSet([&, OutAttributes](FAttributeBlendData::TAttributeSetRawIterator& It) -> void
				{
					OutAttributes->AddUnchecked(ScriptStructPtr.Get(), It.GetIdentifier(), It.GetHighestBoneWeightedValue());
				});

				BlendData.ForEachUniqueAttribute([&, OutAttributes](FAttributeBlendData::TSingleRawIterator& It) -> void
				{
					while (It.Next())
					{
						// Freshly added, so the unique attribute always keeps its single source value regardless of weighting
						OutAttributes->AddUnchecked(ScriptStructPtr.Get(), It.GetIdentifier(), It.GetValuePtr());
					}
				});
			};
			virtual void BlendPerBoneInPlace(const FAttributeBlendData& BlendData, FStackAttributeContainer* InOutAttributes) const final
			{
				checkSlow(BlendData.GetActiveType() == ScriptStructPtr.Get());
				BlendData.ForEachAttributeSet([this, InOutAttributes](FAttributeBlendData::TAttributeSetRawIterator& It) -> void
				{
					uint8* OutAttribute = InOutAttributes->Find(ScriptStructPtr.Get(), It.GetIdentifier());
					if (!ensure(OutAttribute))
					{
						return;
					}

					const uint8* HighestBoneWeightedValue = It.GetHighestBoneWeightedValue();
					if (OutAttribute != HighestBoneWeightedValue)
					{
						ScriptStructPtr.Get()->CopyScriptStruct(OutAttribute, HighestBoneWeightedValue);
					}
				});

				/** Attribute that is unique to the second input, and therefore missing from the output container */
				struct FMissingAttribute
				{
					const FAttributeId* Identifier;
					const uint8* Value;
				};

				// Adding entries invalidates the attribute identifiers BlendData refers to, so the missing ones are only added once
				// it is no longer iterated over. Their data lives in the second input, which is left untouched by any of the additions.
				TArray<FMissingAttribute, FAnimStackAllocator> MissingAttributes;

				BlendData.ForEachUniqueAttribute([this, InOutAttributes, &MissingAttributes](FAttributeBlendData::TSingleRawIterator& It) -> void
				{
					while (It.Next())
					{
						// Values that are unique to the first input are kept as-is, non-blendable attributes are never weighted down
						const FAttributeId& Identifier = It.GetIdentifier();
						if (!InOutAttributes->Find(ScriptStructPtr.Get(), Identifier))
						{
							MissingAttributes.Add(FMissingAttribute{ &Identifier, It.GetValuePtr() });
						}
					}
				});

				for (const FMissingAttribute& MissingAttribute : MissingAttributes)
				{
					InOutAttributes->AddUnchecked(ScriptStructPtr.Get(), *MissingAttribute.Identifier, MissingAttribute.Value);
				}
			};
			virtual void ConvertToAdditive(const FAttributeBlendData& BlendData, FStackAttributeContainer* OutAdditiveAttributes) const final
			{
				checkSlow(BlendData.GetActiveType() == ScriptStructPtr.Get());
				BlendData.ForEachUniqueAttribute([&, OutAdditiveAttributes](FAttributeBlendData::TSingleRawIterator& It) -> void
				{
					while (It.Next())
					{
						const uint8* Attribute = It.GetValuePtr();
						const FAttributeId& Identifier = It.GetIdentifier();
						bool bAdded = false;
						uint8* OutAttributePtr = OutAdditiveAttributes->FindOrAdd(ScriptStructPtr.Get(), Identifier, bAdded);

						// 'Accumulate' value if the attribute did not yet exist, or based upon being the highest weighted attribute
						const float AttributeWeight = It.GetWeight();
						if (bAdded)
						{
							ScriptStructPtr.Get()->CopyScriptStruct(OutAttributePtr, Attribute);
						}
					}
				});
			};

		protected:
			TWeakObjectPtr<const UScriptStruct> ScriptStructPtr;
		};
	}
}