// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/BlendMask/PerValueWeightUtils.h"

#include "Animation/AnimRootMotionProvider.h"
#include "UAF/Attributes/AttributeBindingIndex.h"
#include "UAF/Attributes/EngineAttributes.h"
#include "UAF/ValueRuntime/AttributeMappingKey.h"
#include "UAF/ValueRuntime/BoundValueMap.h"
#include "UAF/ValueRuntime/ValueBundle.h"

namespace UE::UAF
{
	void SetRootMotionWeightFromRootBone(FValueBundle& PerValueWeights)
	{
		const FNamedSetSchema& NamedSet = PerValueWeights.GetNamedSet();
		const FTypedSetSchema* Bones = NamedSet.FindTypedSet<FBoneTransformAnimationAttribute>();
		const FTypedSetSchema* Transforms = NamedSet.FindTypedSet<FTransformAnimationAttribute>();
		if (Bones && Transforms)
		{
			const FAttributeSetIndex RootBoneIndex = Bones->GetIndex(FAttributeBindingIndex(FSkeletonPoseBoneIndex(0)));
			const FAttributeSetIndex RootMotionIndex = Transforms->FindIndex(UE::Anim::IAnimRootMotionProvider::AttributeName);
			if (RootBoneIndex.IsValid() && RootMotionIndex.IsValid())
			{
				FBoundMapCollection& WeightsMaps = PerValueWeights.GetBoundValueMaps();
				const TBoundValueMap<FFloatAnimationAttribute>* BoneWeightsMap = WeightsMaps.Find<FFloatAnimationAttribute>(FAttributeMappingKey::MakeFromTo<FBoneTransformAnimationAttribute, FFloatAnimationAttribute>());
				TBoundValueMap<FFloatAnimationAttribute>* TransformWeightsMap = WeightsMaps.Find<FFloatAnimationAttribute>(FAttributeMappingKey::MakeFromTo<FTransformAnimationAttribute, FFloatAnimationAttribute>());
				TransformWeightsMap->SetValue(RootMotionIndex, BoneWeightsMap->GetValue(RootBoneIndex));
			}
		}
	}

	void PopulateCurveAndAttributeWeights(
		FValueBundle& PerValueWeights,
		const UE::Anim::TNamedValueArray<FDefaultAllocator, UE::Anim::FCurveElement>& CurveWeights,
		TConstArrayView<FBlendProfileStandaloneCachedData::FMaskedAttributeWeight> AttributeWeights,
		float DefaultWeight,
		TFunctionRef<float(float)> MapEntryWeight)
	{
		const UScriptStruct* FloatAttributeType = FFloatAnimationAttribute::StaticStruct();
		for (FNamedSetSchema::FTypedSetIterator TypedSetIt = PerValueWeights.GetNamedSet().CreateTypedSetIterator(); TypedSetIt; ++TypedSetIt)
		{
			const FTypedSetSchema& TypedSet = *TypedSetIt;
			const UScriptStruct* AttributeType = TypedSet.GetType();
			if (AttributeType == FBoneTransformAnimationAttribute::StaticStruct() || TypedSet.IsEmpty())
			{
				continue;
			}

			FAttributeMappingKey AttributeMappingKey = FAttributeMappingKey::MakeFromTo(AttributeType, FloatAttributeType);
			TBoundValueMap<FFloatAnimationAttribute>* AttributeWeightsMap = PerValueWeights.GetBoundValueMaps().FindOrAdd<FFloatAnimationAttribute>(AttributeMappingKey);
			AttributeWeightsMap->FillWithValue(FFloatAnimationAttribute{ DefaultWeight });

			if (AttributeType == FTransformAnimationAttribute::StaticStruct())
			{
				SetRootMotionWeightFromRootBone(PerValueWeights);
			}
			else if (AttributeType == FloatAttributeType)
			{
				CurveWeights.ForEachElement([&TypedSet, AttributeWeightsMap, &MapEntryWeight](const UE::Anim::FCurveElement& Curve)
					{
						const FAttributeSetIndex Index = TypedSet.FindIndex(Curve.Name);
						if (Index.IsValid())
						{
							AttributeWeightsMap->SetValue(Index, FFloatAnimationAttribute{ MapEntryWeight(Curve.Value) });
						}
					});
			}

			for (const FBlendProfileStandaloneCachedData::FMaskedAttributeWeight& AttributeWeight : AttributeWeights)
			{
				const FAttributeSetIndex Index = TypedSet.FindIndex(AttributeWeight.Attribute.GetName());
				if (Index.IsValid())
				{
					AttributeWeightsMap->SetValue(Index, FFloatAnimationAttribute{ MapEntryWeight(AttributeWeight.Weight) });
				}
			}
		}
	}
}
