// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "UAF/Attributes/EngineAttributes.h"
#include "UAF/ValueRuntime/Transformers/Transformer.h"

#define UE_API UAF_API

namespace UE::UAF::Transformers
{
	// Struct containing various settings to control ExtrapolationTowards
	struct FExtrapolateTowardsSettings
	{
		float PoseDeltaTime = 0.0f;
		float ExtrapolationTime = 0.0f;

		float MinSmoothingTime = 0.0f;
		float MaxSmoothingTime = 0.0f;

		float MaxLinearVelocity = 0.0;
		float MaxAngularVelocity = 0.0f;
		float MaxScalarVelocity = 0.0f;

		float LocationThreshold = 0.0f;
		float RotationThreshold = 0.0f;
		float ScaleThreshold = 0.0f;
	};

	// Attribute value transformer to extrapolate values
	struct FExtrapolateTowards final : public FValueTransformer
	{
		static UE_API FName TransformerName;

		// If the output buffer is nullptr, an allocator is provided and the implementation is responsible for allocating the output buffer and returning it
		using FTransformBoundValueMapFunc = void (*)(const FBoundValueMap* PrevSource, const FBoundValueMap* CurrSource, const FBoundValueMap* PrevTarget, const FBoundValueMap* CurrTarget, const FExtrapolateTowardsSettings& Settings, FBoundValueMap*& OutputMap, FReallocFun OutputAllocator);
		using FTransformUnboundValueMapFunc = void (*)(const FUnboundValueMap* PrevSource, const FUnboundValueMap* CurrSource, const FUnboundValueMap* PrevTarget, const FUnboundValueMap* CurrTarget, const FExtrapolateTowardsSettings& Settings, FUnboundValueMap*& OutputMap, FReallocFun OutputAllocator);

		// Extrapolate attribute values
		static UE_API void Apply(const FValueTransformerMapPtr& TransformerMap, const FValueBundle& PrevSource, const FValueBundle& CurrSource, const FValueBundle& PrevTarget, const FValueBundle& CurrTarget, const FExtrapolateTowardsSettings& Settings, FValueBundle& Output);
	};

	//////////////////////////////////////////////////////////////////////////
	// Engine built-in value type specializations

	namespace Private
	{
		struct FExtrapolateTowards_BoneTransformAttribute
		{
			using TransformerType = FExtrapolateTowards;
			using ValueType = FBoneTransformAnimationAttribute;

			static void TransformBoundValueMap(const FBoundValueMap* PrevSource, const FBoundValueMap* CurrSource, const FBoundValueMap* PrevTarget, const FBoundValueMap* CurrTarget, const FExtrapolateTowardsSettings& Settings, FBoundValueMap*& OutputMap, FReallocFun OutputAllocator);
			static void TransformUnboundValueMap(const FUnboundValueMap* PrevSource, const FUnboundValueMap* CurrSource, const FUnboundValueMap* PrevTarget, const FUnboundValueMap* CurrTarget, const FExtrapolateTowardsSettings& Settings, FUnboundValueMap*& OutputMap, FReallocFun OutputAllocator);
		};

		struct FExtrapolateTowards_FloatAttribute
		{
			using TransformerType = FExtrapolateTowards;
			using ValueType = FFloatAnimationAttribute;

			static void TransformBoundValueMap(const FBoundValueMap* PrevSource, const FBoundValueMap* CurrSource, const FBoundValueMap* PrevTarget, const FBoundValueMap* CurrTarget, const FExtrapolateTowardsSettings& Settings, FBoundValueMap*& OutputMap, FReallocFun OutputAllocator);
			static void TransformUnboundValueMap(const FUnboundValueMap* PrevSource, const FUnboundValueMap* CurrSource, const FUnboundValueMap* PrevTarget, const FUnboundValueMap* CurrTarget, const FExtrapolateTowardsSettings& Settings, FUnboundValueMap*& OutputMap, FReallocFun OutputAllocator);
		};

		struct FExtrapolateTowards_IntegerAttribute
		{
			using TransformerType = FExtrapolateTowards;
			using ValueType = FIntegerAnimationAttribute;

			static void TransformBoundValueMap(const FBoundValueMap* PrevSource, const FBoundValueMap* CurrSource, const FBoundValueMap* PrevTarget, const FBoundValueMap* CurrTarget, const FExtrapolateTowardsSettings& Settings, FBoundValueMap*& OutputMap, FReallocFun OutputAllocator);
			static void TransformUnboundValueMap(const FUnboundValueMap* PrevSource, const FUnboundValueMap* CurrSource, const FUnboundValueMap* PrevTarget, const FUnboundValueMap* CurrTarget, const FExtrapolateTowardsSettings& Settings, FUnboundValueMap*& OutputMap, FReallocFun OutputAllocator);
		};

		struct FExtrapolateTowards_TransformAttribute
		{
			using TransformerType = FExtrapolateTowards;
			using ValueType = FTransformAnimationAttribute;

			static void TransformBoundValueMap(const FBoundValueMap* PrevSource, const FBoundValueMap* CurrSource, const FBoundValueMap* PrevTarget, const FBoundValueMap* CurrTarget, const FExtrapolateTowardsSettings& Settings, FBoundValueMap*& OutputMap, FReallocFun OutputAllocator);
			static void TransformUnboundValueMap(const FUnboundValueMap* PrevSource, const FUnboundValueMap* CurrSource, const FUnboundValueMap* PrevTarget, const FUnboundValueMap* CurrTarget, const FExtrapolateTowardsSettings& Settings, FUnboundValueMap*& OutputMap, FReallocFun OutputAllocator);
		};

		struct FExtrapolateTowards_VectorAttribute
		{
			using TransformerType = FExtrapolateTowards;
			using ValueType = FVectorAnimationAttribute;

			static void TransformBoundValueMap(const FBoundValueMap* PrevSource, const FBoundValueMap* CurrSource, const FBoundValueMap* PrevTarget, const FBoundValueMap* CurrTarget, const FExtrapolateTowardsSettings& Settings, FBoundValueMap*& OutputMap, FReallocFun OutputAllocator);
			static void TransformUnboundValueMap(const FUnboundValueMap* PrevSource, const FUnboundValueMap* CurrSource, const FUnboundValueMap* PrevTarget, const FUnboundValueMap* CurrTarget, const FExtrapolateTowardsSettings& Settings, FUnboundValueMap*& OutputMap, FReallocFun OutputAllocator);
		};

		struct FExtrapolateTowards_QuaternionAttribute
		{
			using TransformerType = FExtrapolateTowards;
			using ValueType = FQuaternionAnimationAttribute;

			static void TransformBoundValueMap(const FBoundValueMap* PrevSource, const FBoundValueMap* CurrSource, const FBoundValueMap* PrevTarget, const FBoundValueMap* CurrTarget, const FExtrapolateTowardsSettings& Settings, FBoundValueMap*& OutputMap, FReallocFun OutputAllocator);
			static void TransformUnboundValueMap(const FUnboundValueMap* PrevSource, const FUnboundValueMap* CurrSource, const FUnboundValueMap* PrevTarget, const FUnboundValueMap* CurrTarget, const FExtrapolateTowardsSettings& Settings, FUnboundValueMap*& OutputMap, FReallocFun OutputAllocator);
		};
	}
}

#undef UE_API
