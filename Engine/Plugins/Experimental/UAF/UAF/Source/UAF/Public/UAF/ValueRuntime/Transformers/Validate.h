// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "UAF/Attributes/EngineAttributes.h"
#include "UAF/ValueRuntime/Transformers/Transformer.h"

// We validate mapped values in development and debug builds
#define UE_UAF_VALIDATE_MAPPED_VALUES !(UE_BUILD_SHIPPING || UE_BUILD_TEST)

#define UE_API UAF_API

namespace UE::UAF::Transformers
{
	// Whether FValidate requires rotations to be normalized
	enum class EValidateRotations : uint8
	{
		MustBeNormalized,

		// For intermediate values, e.g. a partial weighted sum that a later step normalizes
		AllowUnnormalized,
	};

	// Attribute value transformer to check values for NaN and non-normalized rotations, values are never modified
	// Transforms, vectors, and quaternions also report Inf as invalid (see ContainsNaN), floats allow Inf
	// Specializations are only registered when UE_UAF_VALIDATE_MAPPED_VALUES is enabled, otherwise every value is reported valid
	struct FValidate final : public FValueTransformer
	{
		static UE_API FName TransformerName;

		// Each specialization returns false if a value in the map is invalid
		using FTransformBoundValueMapFunc = bool (*)(const FBoundValueMap* Map, EValidateRotations ValidateRotations);
		using FTransformUnboundValueMapFunc = bool (*)(const FUnboundValueMap* Map, EValidateRotations ValidateRotations);

		// Returns false if any attribute value is invalid, the first invalid value of each map is logged
		[[nodiscard]] static UE_API bool Apply(const FValueTransformerMapPtr& TransformerMap, const FValueBundle& Collection, EValidateRotations ValidateRotations = EValidateRotations::MustBeNormalized);
	};

	//////////////////////////////////////////////////////////////////////////
	// Engine built-in value type specializations

#if UE_UAF_VALIDATE_MAPPED_VALUES
	namespace Private
	{
		struct FValidate_BoneTransformAttribute
		{
			using TransformerType = FValidate;
			using ValueType = FBoneTransformAnimationAttribute;

			static bool TransformBoundValueMap(const FBoundValueMap* Map, EValidateRotations ValidateRotations);
			static bool TransformUnboundValueMap(const FUnboundValueMap* Map, EValidateRotations ValidateRotations);
		};

		struct FValidate_FloatAttribute
		{
			using TransformerType = FValidate;
			using ValueType = FFloatAnimationAttribute;

			static bool TransformBoundValueMap(const FBoundValueMap* Map, EValidateRotations ValidateRotations);
			static bool TransformUnboundValueMap(const FUnboundValueMap* Map, EValidateRotations ValidateRotations);
		};

		struct FValidate_TransformAttribute
		{
			using TransformerType = FValidate;
			using ValueType = FTransformAnimationAttribute;

			static bool TransformBoundValueMap(const FBoundValueMap* Map, EValidateRotations ValidateRotations);
			static bool TransformUnboundValueMap(const FUnboundValueMap* Map, EValidateRotations ValidateRotations);
		};

		struct FValidate_VectorAttribute
		{
			using TransformerType = FValidate;
			using ValueType = FVectorAnimationAttribute;

			static bool TransformBoundValueMap(const FBoundValueMap* Map, EValidateRotations ValidateRotations);
			static bool TransformUnboundValueMap(const FUnboundValueMap* Map, EValidateRotations ValidateRotations);
		};

		struct FValidate_QuaternionAttribute
		{
			using TransformerType = FValidate;
			using ValueType = FQuaternionAnimationAttribute;

			static bool TransformBoundValueMap(const FBoundValueMap* Map, EValidateRotations ValidateRotations);
			static bool TransformUnboundValueMap(const FUnboundValueMap* Map, EValidateRotations ValidateRotations);
		};
	}
#endif
}

#undef UE_API
