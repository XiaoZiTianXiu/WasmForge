// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Animation/AttributeReference.h"
#include "Containers/ArrayView.h"
#include "Animation/AnimTypes.h"
#include "UObject/NameTypes.h"
#include "Containers/ContainersFwd.h"

#include "Containers/Map.h"
#include "CoreTypes.h"
#include "Misc/AssertionMacros.h"
#include "UObject/StructOnScope.h"

#include "Animation/IAttributeBlendOperator.h"

#include "UObject/Class.h"
#include "UObject/WeakObjectPtrTemplates.h"

#include "Animation/AttributesContainer.h"
#include "Animation/WrappedAttribute.h"

struct FCompactPoseBoneIndex;
struct FBlendSampleData;
struct FBoneContainer;

enum class ECustomAttributeBlendType : uint8;
enum EAdditiveAnimationType : int;

struct FAnimatedBoneAttribute;
struct FAnimExtractContext;
struct FAttributeCurve;

class UMirrorDataTable;

namespace UE
{
	namespace Anim
	{
		struct FStackAttributeContainer : public TAttributeContainer<FCompactPoseBoneIndex, FAnimStackAllocator> {};
		struct FHeapAttributeContainer : public TAttributeContainer<FCompactPoseBoneIndex, FDefaultAllocator> {};
		struct FMeshAttributeContainer : public TAttributeContainer<FMeshPoseBoneIndex, FDefaultAllocator> {};

		/** Accessor for internal data of the TAttributeContainer.  The TAttributeContainer methods are preferred - this accessor should only be used in limited situations */
		template<class BoneIndexType, typename InAllocator>
		struct TAttributeContainerAccessor
		{
			UE_DEPRECATED(6.0, "TAttributeContainerAccessor has been deprecated")
			static TArrayView<FAttributeReference> GetValues(Anim::TAttributeContainer<BoneIndexType, InAllocator>& Attributes, int32 TypeIndex) { return Attributes.GetValuesInternal(TypeIndex); }

			UE_DEPRECATED(6.0, "TAttributeContainerAccessor has been deprecated")
			static TConstArrayView<FAttributeId> GetKeys(Anim::TAttributeContainer<BoneIndexType, InAllocator>& Attributes, int32 TypeIndex) { return Attributes.GetKeysInternal(TypeIndex); }
		};

		struct UE_DEPRECATED(6.0, "FStackAttributeContainerAccessor has been deprecated") FStackAttributeContainerAccessor : public TAttributeContainerAccessor<FCompactPoseBoneIndex, FAnimStackAllocator> {};
		struct UE_DEPRECATED(6.0, "FHeapAttributeContainerAccessor has been deprecated") FHeapAttributeContainerAccessor : public TAttributeContainerAccessor<FCompactPoseBoneIndex, FDefaultAllocator> {};
		
		/** Helper functionality for attributes animation runtime */
		struct Attributes
		{
#if WITH_EDITOR
			static ENGINE_API void GetAttributeValue(FStackAttributeContainer& OutAttributes, const FCompactPoseBoneIndex& PoseBoneIndex, const FAnimatedBoneAttribute& Attribute, double CurrentTime);
#endif // WITH_EDITOR

			/** Blend custom attribute values from N set of inputs */
			static ENGINE_API void BlendAttributes(TConstArrayView<const FStackAttributeContainer*> SourceAttributes, TConstArrayView<float> SourceWeights, FStackAttributeContainer& OutAttributes);

			/** Blend custom attribute values from N set of inputs, using input weight remapping */
			static ENGINE_API void BlendAttributes(TConstArrayView<const FStackAttributeContainer*> SourceAttributes, TConstArrayView<float> SourceWeights, TConstArrayView<int32> SourceWeightsIndices, FStackAttributeContainer& OutAttributes);

			/* Blend custom attribute values from 2 inputs, using per-bone weights */
			static ENGINE_API void BlendAttributesPerBone(const FStackAttributeContainer& SourceAttributes1, const FStackAttributeContainer& SourceAttributes2, TConstArrayView<float> WeightsOfSource2, FStackAttributeContainer& OutAttributes);

			/** Blend custom attribute values from 2 inputs, where the first input doubles as the output to avoid having to copy the result over from a separate container */
			static ENGINE_API void BlendAttributesInPlace(FStackAttributeContainer& InOutSourceAttributes1, const FStackAttributeContainer& SourceAttributes2, const float WeightOfSource1, const float WeightOfSource2);


			/* Blend custom attribute values from N set of inputs, using N number of blend samples */
			static ENGINE_API void BlendAttributesPerBone(TConstArrayView<const FStackAttributeContainer*> SourceAttributes, TConstArrayView<int32> PerBoneInterpolationIndices, TConstArrayView<FBlendSampleData> BlendSampleDataCache, FStackAttributeContainer& OutAttributes);

			/* Blend custom attribute values from 2 inputs, using per-bone weights, where the first input doubles as the output to avoid having to copy the result over from a separate container */
			static ENGINE_API void BlendAttributesPerBoneInPlace(FStackAttributeContainer& InOutSourceAttributes1, const FStackAttributeContainer& SourceAttributes2, const TArrayView<const float> WeightsOfSource2);


			/* Blend custom attribute values from N set of inputs, using N number of blend samples */
			static ENGINE_API void BlendAttributesPerBone(TConstArrayView<const FStackAttributeContainer*> SourceAttributes, TConstArrayView<int32> PerBoneInterpolationIndices, TConstArrayView<FBlendSampleData> BlendSampleDataCache, TConstArrayView<int32> BlendSampleDataCacheIndices, FStackAttributeContainer& OutAttributes);

			/* Blend custom attribute values from N set of inputs, using bone filter pose weights */
			static ENGINE_API void BlendAttributesPerBoneFilter(const FStackAttributeContainer& BaseAttributes, TConstArrayView<const FStackAttributeContainer*> BlendAttributes, TConstArrayView<FPerBoneBlendWeight> BoneBlendWeights, FStackAttributeContainer& OutAttributes);

			/** Add any new or override existing custom attributes */
			static ENGINE_API void OverrideAttributes(const FStackAttributeContainer& SourceAttributes, FStackAttributeContainer& OutAttributes, float Weight);

			/** Add any new or accumulate with existing custom attributes */
			static ENGINE_API void AccumulateAttributes(const FStackAttributeContainer& SourceAttributes, FStackAttributeContainer& OutAttributes, float Weight, EAdditiveAnimationType AdditiveType);
			
			/** Add any new or accumulate with existing custom attributes with optional per attribute weight overrides */
			static ENGINE_API void AccumulateAttributesWithOverrideWeights(const FStackAttributeContainer& SourceAttributes, FStackAttributeContainer& OutAttributes, const TMap<FAttributeId, float>& AttributeWeightOverrides, float Weight, EAdditiveAnimationType AdditiveType);

			/** Add (negated) any new or subtract from existing custom attributes */
			static ENGINE_API void ConvertToAdditive(const FStackAttributeContainer& BaseAttributes, FStackAttributeContainer& OutAdditiveAttributes);

			/** Copy attributes from source, and remap the bone indices according to BoneMapToSource */
			static ENGINE_API void CopyAndRemapAttributes(const FMeshAttributeContainer& SourceAttributes, FStackAttributeContainer& OutAttributes, const TMap<int32, int32>& BoneMapToSource, const FBoneContainer& RequiredBones);

			/** Interpolates between two sets of attributes */
			static ENGINE_API void InterpolateAttributes(FMeshAttributeContainer& FromAttributes, const FMeshAttributeContainer& ToAttributes, float Alpha);

			/** Mirror (swap) attributes with the specified MirrorDataTable. Attributes are swapped using the bone mapping such that bones which are mirrored swap attributes */
			static ENGINE_API void MirrorAttributes(FStackAttributeContainer& Attributes, const UMirrorDataTable& MirrorDataTable, const TArray<FCompactPoseBoneIndex>& CompactPoseMirrorBones);
			
			/** Helper functionality to retrieve the correct blend type (from UAnimationSettings) for the provided attribute name */
			static ENGINE_API ECustomAttributeBlendType GetAttributeBlendType(const FName& InName);

			/** Helper functionality to retrieve the correct blend type (from UAnimationSettings) for the provided attribute info */
			static ENGINE_API ECustomAttributeBlendType GetAttributeBlendType(const FAttributeId& Info);

#if WITH_EDITOR
			/**
			 * Resamples InOutCurve to InTargetKeyCount evenly spaced keys across its existing time span.
			 * The first and last key keep their exact times. Used to reduce attribute key counts at cook
			 * time; see UVariableFrameStrippingSettings.
			 * Does nothing when the curve already has InTargetKeyCount keys or fewer.
			 */
			static ENGINE_API void ResampleAttributeCurve(FAttributeCurve& InOutCurve, int32 InTargetKeyCount);
#endif // WITH_EDITOR

			UE_DEPRECATED(6.0, "BlendAttributes has been deprecated, use different signature")
			static ENGINE_API void BlendAttributes(TConstArrayView<FStackAttributeContainer> SourceAttributes, TConstArrayView<float> SourceWeights, FStackAttributeContainer& OutAttributes);
			UE_DEPRECATED(6.0, "BlendAttributes has been deprecated, use different signature")
			static ENGINE_API void BlendAttributes(TConstArrayView<FStackAttributeContainer> SourceAttributes, TConstArrayView<float> SourceWeights, TConstArrayView<int32> SourceWeightsIndices, FStackAttributeContainer& OutAttributes);
			UE_DEPRECATED(6.0, "BlendAttributesPerBone has been deprecated, use different signature")
			static ENGINE_API void BlendAttributesPerBone(TConstArrayView<FStackAttributeContainer> SourceAttributes, TConstArrayView<int32> PerBoneInterpolationIndices, TConstArrayView<FBlendSampleData> BlendSampleDataCache, FStackAttributeContainer& OutAttributes);
			UE_DEPRECATED(6.0, "BlendAttributesPerBone has been deprecated, use different signature")
			static ENGINE_API void BlendAttributesPerBone(TConstArrayView<FStackAttributeContainer> SourceAttributes, TConstArrayView<int32> PerBoneInterpolationIndices, TConstArrayView<FBlendSampleData> BlendSampleDataCache, TConstArrayView<int32> BlendSampleDataCacheIndices, FStackAttributeContainer& OutAttributes);
			UE_DEPRECATED(6.0, "BlendAttributesPerBone has been deprecated, use different signature")
			static ENGINE_API void BlendAttributesPerBoneFilter(const FStackAttributeContainer& BaseAttributes, TConstArrayView<FStackAttributeContainer> BlendAttributes, TConstArrayView<FPerBoneBlendWeight> BoneBlendWeights, FStackAttributeContainer& OutAttributes);
		};
	}
}

