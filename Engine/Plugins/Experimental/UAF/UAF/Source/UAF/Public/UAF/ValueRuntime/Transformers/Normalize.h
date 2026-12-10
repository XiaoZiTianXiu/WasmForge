// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "UAF/Attributes/EngineAttributes.h"
#include "UAF/ValueRuntime/Transformers/Transformer.h"

#define UE_API UAF_API

namespace UE::UAF::Transformers
{
	// Attribute value transformer to normalize rotations (and other like values)
	// Blending (e.g. accumulating weighted rotations) produces non-unit rotations, this restores them
	struct FNormalize final : public FValueTransformer
	{
		static UE_API FName TransformerName;

		using FTransformBoundValueMapFunc = void (*)(FBoundValueMap* Map);
		using FTransformUnboundValueMapFunc = void (*)(FUnboundValueMap* Map);

		// Normalize attribute values in place
		static UE_API void Apply(const FValueTransformerMapPtr& TransformerMap, FValueBundle& Collection);
	};

	//////////////////////////////////////////////////////////////////////////
	// Engine built-in value type specializations

	namespace Private
	{
		struct FNormalize_BoneTransformAttribute
		{
			using TransformerType = FNormalize;
			using ValueType = FBoneTransformAnimationAttribute;

			static void TransformBoundValueMap(FBoundValueMap* Map);
			static void TransformUnboundValueMap(FUnboundValueMap* Map);
		};

		struct FNormalize_TransformAttribute
		{
			using TransformerType = FNormalize;
			using ValueType = FTransformAnimationAttribute;

			static void TransformBoundValueMap(FBoundValueMap* Map);
			static void TransformUnboundValueMap(FUnboundValueMap* Map);
		};

		struct FNormalize_QuaternionAttribute
		{
			using TransformerType = FNormalize;
			using ValueType = FQuaternionAnimationAttribute;

			static void TransformBoundValueMap(FBoundValueMap* Map);
			static void TransformUnboundValueMap(FUnboundValueMap* Map);
		};
	}
}

#undef UE_API
