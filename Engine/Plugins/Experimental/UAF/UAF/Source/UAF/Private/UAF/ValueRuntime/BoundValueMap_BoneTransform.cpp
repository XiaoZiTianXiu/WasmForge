// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/ValueRuntime/BoundValueMap.h"

#include <algorithm>

namespace UE::UAF
{
	namespace Private
	{
		template<class TransformType>
		static FBoneTransformAnimationAttribute TransformGetter(const TBoundValueMap<FBoneTransformAnimationAttribute>& BoneTransforms, FAttributeSetIndex Index)
		{
			const TransformType* Transforms = BoneTransforms.GetData<TransformType>();

			const VectorRegister4Double Rotation = Transforms[Index.GetInt()].GetRotationRegister();
			const VectorRegister4Double Translation = VectorSet_W0(Transforms[Index.GetInt()].GetTranslationRegister());
			const VectorRegister4Double Scale = VectorSet_W0(Transforms[Index.GetInt()].GetScaleRegister());

			return FBoneTransformAnimationAttribute{ FTransform(Rotation, Translation, Scale) };
		}

		template<class TransformType>
		static void TransformSetter(TBoundValueMap<FBoneTransformAnimationAttribute>& BoneTransforms, FAttributeSetIndex Index, const FBoneTransformAnimationAttribute& Transform)
		{
			using RegisterType = typename TransformType::RegisterType;

			TransformType* Transforms = BoneTransforms.GetData<TransformType>();

			const RegisterType Rotation = VectorRegisterCast<RegisterType>(Transform.Value.GetRotationRegister());
			Transforms[Index.GetInt()].SetRotationRegister(Rotation);

			const RegisterType Translation = VectorRegisterCast<RegisterType>(Transform.Value.GetTranslationRegister());
			Transforms[Index.GetInt()].SetTranslationRegister(Translation);

			if constexpr (TransformType::bIsScaleUniform)
			{
				// Truncate scale
				ensureMsgf(Transform.Value.GetScale3D().IsUniform(), TEXT("Target transform type only supports uniform scale but source scale is non-uniform."));
			}

			const RegisterType Scale = VectorRegisterCast<RegisterType>(Transform.Value.GetScale3DRegister());
			Transforms[Index.GetInt()].SetScaleRegister(Scale);
		}

		template<class TransformType>
		static void FillTransformsWithValueImpl(TBoundValueMap<FBoneTransformAnimationAttribute>& BoneTransforms, const FBoneTransformAnimationAttribute& Transform)
		{
			using RegisterType = typename TransformType::RegisterType;

			TransformType CoercedTransform;
			CoercedTransform.SetRotationRegister(VectorRegisterCast<RegisterType>(Transform.Value.GetRotationRegister()));
			CoercedTransform.SetTranslationRegister(VectorRegisterCast<RegisterType>(Transform.Value.GetTranslationRegister()));

			if constexpr (TransformType::bIsScaleUniform)
			{
				// Truncate scale
				ensureMsgf(Transform.Value.GetScale3D().IsUniform(), TEXT("Target transform type only supports uniform scale but source scale is non-uniform."));
			}

			CoercedTransform.SetScaleRegister(VectorRegisterCast<RegisterType>(Transform.Value.GetScale3DRegister()));

			TransformType* Transforms = BoneTransforms.GetData<TransformType>();
			const int32 NumTransforms = BoneTransforms.Num();

			std::fill(Transforms, Transforms + NumTransforms, CoercedTransform);
		}

		// Source and destination have the same format
		static void CopyAssignTransforms_MemCopyImpl(const TBoundValueMap<FBoneTransformAnimationAttribute>& SrcValues, TBoundValueMap<FBoneTransformAnimationAttribute>& DstValues)
		{
			constexpr uint32 TransformSizes[NUM_BONE_TRANSFORM_TYPES] = { sizeof(FVQSTransformf), sizeof(FVQSTransformd), sizeof(FVQVTransformf), sizeof(FVQVTransformd) };	// Indexed by EBoneTransformType
			checkf((uint32)SrcValues.GetTransformType() < NUM_BONE_TRANSFORM_TYPES, TEXT("Unexpected transform type."));
			const uint32 TransformSize = TransformSizes[(uint8)SrcValues.GetTransformType()];

			// Source and destination formats are identical, bulk copy
			FMemory::Memcpy(DstValues.GetRawData(), SrcValues.GetRawData(), TransformSize * SrcValues.Num());
		}

		// Source and destination can use any format
		template<class SrcTransformType, class DstTransformType>
		static void CopyAssignTransforms_CoerceImpl(const TBoundValueMap<FBoneTransformAnimationAttribute>& SrcValues, TBoundValueMap<FBoneTransformAnimationAttribute>& DstValues)
		{
			using DstRegisterType = typename DstTransformType::RegisterType;

			const SrcTransformType* SrcTransforms = SrcValues.GetData<SrcTransformType>();
			DstTransformType* DstTransforms = DstValues.GetData<DstTransformType>();
			const int32 NumTransforms = SrcValues.Num();

			for (int32 TransformIndex = 0; TransformIndex < NumTransforms; ++TransformIndex)
			{
				const SrcTransformType& SrcTransform = SrcTransforms[TransformIndex];

				const DstRegisterType Rotation = VectorRegisterCast<DstRegisterType>(SrcTransform.GetRotationRegister());
				const DstRegisterType Translation = VectorRegisterCast<DstRegisterType>(SrcTransform.GetTranslationRegister());
				const DstRegisterType Scale = VectorRegisterCast<DstRegisterType>(SrcTransform.GetScaleRegister());

				DstTransforms[TransformIndex] = DstTransformType(Rotation, Translation, Scale);
			}
		}
	}

	// Indexed by EBoneTransformType
	const TBoundValueMap<FBoneTransformAnimationAttribute>::FTransformGetterFun TBoundValueMap<FBoneTransformAnimationAttribute>::TransformGetterFunMap[NUM_BONE_TRANSFORM_TYPES] =
	{
		&Private::TransformGetter<FVQSTransformf>,
		&Private::TransformGetter<FVQSTransformd>,
		&Private::TransformGetter<FVQVTransformf>,
		&Private::TransformGetter<FVQVTransformd>,
	};

	// Indexed by EBoneTransformType
	const TBoundValueMap<FBoneTransformAnimationAttribute>::FTransformSetterFun TBoundValueMap<FBoneTransformAnimationAttribute>::TransformSetterFunMap[NUM_BONE_TRANSFORM_TYPES] =
	{
		&Private::TransformSetter<FVQSTransformf>,
		&Private::TransformSetter<FVQSTransformd>,
		&Private::TransformSetter<FVQVTransformf>,
		&Private::TransformSetter<FVQVTransformd>,
	};

	// Indexed by EBoneTransformType
	const TBoundValueMap<FBoneTransformAnimationAttribute>::FFillTransformsWithValueFun TBoundValueMap<FBoneTransformAnimationAttribute>::FillTransformsWithValueFunMap[NUM_BONE_TRANSFORM_TYPES] =
	{
		&Private::FillTransformsWithValueImpl<FVQSTransformf>,
		&Private::FillTransformsWithValueImpl<FVQSTransformd>,
		&Private::FillTransformsWithValueImpl<FVQVTransformf>,
		&Private::FillTransformsWithValueImpl<FVQVTransformd>,
	};

	// Indexed by source/destination EBoneTransformType
	const TBoundValueMap<FBoneTransformAnimationAttribute>::FCopyAssignTransformsFun TBoundValueMap<FBoneTransformAnimationAttribute>::CopyAssignTransformsFunMap[NUM_BONE_TRANSFORM_TYPES][NUM_BONE_TRANSFORM_TYPES] =
	{
		// FVQSTransformf ->
		{
			&Private::CopyAssignTransforms_MemCopyImpl,
			&Private::CopyAssignTransforms_CoerceImpl<FVQSTransformf, FVQSTransformd>,
			&Private::CopyAssignTransforms_CoerceImpl<FVQSTransformf, FVQVTransformf>,
			&Private::CopyAssignTransforms_CoerceImpl<FVQSTransformf, FVQVTransformd>,
		},

		// FVQSTransformd ->
		{
			&Private::CopyAssignTransforms_CoerceImpl<FVQSTransformd, FVQSTransformf>,
			&Private::CopyAssignTransforms_MemCopyImpl,
			&Private::CopyAssignTransforms_CoerceImpl<FVQSTransformd, FVQVTransformf>,
			&Private::CopyAssignTransforms_CoerceImpl<FVQSTransformd, FVQVTransformd>,
		},

		// FVQVTransformf ->
		{
			&Private::CopyAssignTransforms_CoerceImpl<FVQVTransformf, FVQSTransformf>,
			&Private::CopyAssignTransforms_CoerceImpl<FVQVTransformf, FVQSTransformd>,
			&Private::CopyAssignTransforms_MemCopyImpl,
			&Private::CopyAssignTransforms_CoerceImpl<FVQVTransformf, FVQVTransformd>,
		},

		// FVQVTransformd ->
		{
			&Private::CopyAssignTransforms_CoerceImpl<FVQVTransformd, FVQSTransformf>,
			&Private::CopyAssignTransforms_CoerceImpl<FVQVTransformd, FVQSTransformd>,
			&Private::CopyAssignTransforms_CoerceImpl<FVQVTransformd, FVQVTransformf>,
			&Private::CopyAssignTransforms_MemCopyImpl,
		},
	};
}
