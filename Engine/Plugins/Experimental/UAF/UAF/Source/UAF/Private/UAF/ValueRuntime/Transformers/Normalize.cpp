// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/ValueRuntime/Transformers/Normalize.h"

#include "UAF/ValueRuntime/IteratorUtils.h"

namespace UE::UAF::Transformers
{
	FName FNormalize::TransformerName = TEXT("UAF::Transformers::Normalize");

	void FNormalize::Apply(const FValueTransformerMapPtr& TransformerMap, FValueBundle& Collection)
	{
		const FValueTransformerList* TransformerList = TransformerMap->Find(TransformerName);
		if (TransformerList == nullptr)
		{
			// No transformer implementations have been registered
			return;
		}

		// Set maps
		InnerJoinBy(
			FValueTransformerListWithBoundMapCollectionJoinOp(),
			[](FRawTransformerFunc Transformer, FBoundValueMap* Map)
			{
				FTransformBoundValueMapFunc TypedTransformer = reinterpret_cast<FTransformBoundValueMapFunc>(Transformer);
				(*TypedTransformer)(Map);
			},
			TransformerList->CreateBoundValueMapTransformerIterator(),
			Collection.GetBoundValueMaps().CreateIterator());

		// Name/value maps
		InnerJoinBy(
			FValueTransformerListWithUnboundMapCollectionJoinOp(),
			[](FRawTransformerFunc Transformer, FUnboundValueMap* Map)
			{
				FTransformUnboundValueMapFunc TypedTransformer = reinterpret_cast<FTransformUnboundValueMapFunc>(Transformer);
				(*TypedTransformer)(Map);
			},
			TransformerList->CreateUnboundValueMapTransformerIterator(),
			Collection.GetUnboundValueMaps().CreateIterator());
	}

	namespace Private
	{
		using FNormalizeTransformRotationsFun = void(*)(TBoundValueMap<FBoneTransformAnimationAttribute>& Input);

		template<class TransformType>
		static void NormalizeTransformRotations(TBoundValueMap<FBoneTransformAnimationAttribute>& Input)
		{
			TransformType* InputTransforms = Input.GetData<TransformType>();
			const int32 NumTransforms = Input.Num();
			const TransformType* InputTransformsEnd = InputTransforms + NumTransforms;

			while (InputTransforms < InputTransformsEnd)
			{
				InputTransforms->NormalizeRotation();

				InputTransforms++;
			}
		}

		// Indexed by EBoneTransformType
		static const FNormalizeTransformRotationsFun NormalizeTransformRotationsFunMap[NUM_BONE_TRANSFORM_TYPES] =
		{
			&NormalizeTransformRotations<FVQSTransformf>,
			&NormalizeTransformRotations<FVQSTransformd>,
			&NormalizeTransformRotations<FVQVTransformf>,
			&NormalizeTransformRotations<FVQVTransformd>,
		};

		void FNormalize_BoneTransformAttribute::TransformBoundValueMap(FBoundValueMap* Map)
		{
			TBoundValueMap<FBoneTransformAnimationAttribute>* BoneTransforms = CastChecked<FBoneTransformAnimationAttribute>(Map);

			checkf((uint32)BoneTransforms->GetTransformType() < NUM_BONE_TRANSFORM_TYPES, TEXT("Unexpected format value."));

			const FNormalizeTransformRotationsFun ImplFun = NormalizeTransformRotationsFunMap[(uint8)BoneTransforms->GetTransformType()];
			(*ImplFun)(*BoneTransforms);
		}

		void FNormalize_BoneTransformAttribute::TransformUnboundValueMap(FUnboundValueMap* Map)
		{
			TUnboundValueMap<FBoneTransformAnimationAttribute>* BoneTransforms = CastChecked<FBoneTransformAnimationAttribute>(Map);

			for (auto It = BoneTransforms->CreateIterator(); It; ++It)
			{
				It.GetValue()->Value.NormalizeRotation();
			}
		}

		void FNormalize_TransformAttribute::TransformBoundValueMap(FBoundValueMap* Map)
		{
			TBoundValueMap<FTransformAnimationAttribute>* Transforms = CastChecked<FTransformAnimationAttribute>(Map);

			FTransformAnimationAttribute* TransformPtr = Transforms->GetData();
			const FTransformAnimationAttribute* TransformPtrEnd = TransformPtr + Transforms->Num();

			while (TransformPtr < TransformPtrEnd)
			{
				TransformPtr->Value.NormalizeRotation();

				TransformPtr++;
			}
		}

		void FNormalize_TransformAttribute::TransformUnboundValueMap(FUnboundValueMap* Map)
		{
			TUnboundValueMap<FTransformAnimationAttribute>* Transforms = CastChecked<FTransformAnimationAttribute>(Map);

			for (auto It = Transforms->CreateIterator(); It; ++It)
			{
				It.GetValue()->Value.NormalizeRotation();
			}
		}

		void FNormalize_QuaternionAttribute::TransformBoundValueMap(FBoundValueMap* Map)
		{
			TBoundValueMap<FQuaternionAnimationAttribute>* Quaternions = CastChecked<FQuaternionAnimationAttribute>(Map);

			FQuaternionAnimationAttribute* QuaternionPtr = Quaternions->GetData();
			const FQuaternionAnimationAttribute* QuaternionPtrEnd = QuaternionPtr + Quaternions->Num();

			while (QuaternionPtr < QuaternionPtrEnd)
			{
				QuaternionPtr->Value.Normalize();

				QuaternionPtr++;
			}
		}

		void FNormalize_QuaternionAttribute::TransformUnboundValueMap(FUnboundValueMap* Map)
		{
			TUnboundValueMap<FQuaternionAnimationAttribute>* Quaternions = CastChecked<FQuaternionAnimationAttribute>(Map);

			for (auto It = Quaternions->CreateIterator(); It; ++It)
			{
				It.GetValue()->Value.Normalize();
			}
		}
	}
}
