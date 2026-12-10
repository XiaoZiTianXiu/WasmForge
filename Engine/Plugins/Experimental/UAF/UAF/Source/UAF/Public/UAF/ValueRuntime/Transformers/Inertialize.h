// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "UAF/Attributes/EngineAttributes.h"
#include "UAF/ValueRuntime/Transformers/Transformer.h"

#define UE_API UAF_API

namespace UE::UAF::Transformers
{
	// Attribute value transformer to inertialize values and create an additive offset
	struct FInertialize final : public FValueTransformer
	{
		static UE_API FName TransformerName;

		// If the output buffer is nullptr, an allocator is provided and the implementation is responsible for allocating the output buffer and returning it
		using FTransformBoundValueMapFunc = void (*)(const FBoundValueMap* PrevSource, const FBoundValueMap* CurrSource, const FBoundValueMap* PrevTarget, const FBoundValueMap* CurrTarget, const float TimeElapsed, const float Duration, const float PoseDeltaTime, FBoundValueMap*& OutputMap, FReallocFun OutputAllocator);
		using FTransformUnboundValueMapFunc = void (*)(const FUnboundValueMap* PrevSource, const FUnboundValueMap* CurrSource, const FUnboundValueMap* PrevTarget, const FUnboundValueMap* CurrTarget, const float TimeElapsed, const float Duration, const float PoseDeltaTime, FUnboundValueMap*& OutputMap, FReallocFun OutputAllocator);

		// Inertialize attribute values
		static UE_API void Apply(const FValueTransformerMapPtr& TransformerMap, const FValueBundle& PrevSource, const FValueBundle& CurrSource, const FValueBundle& PrevTarget, const FValueBundle& CurrTarget, const float TimeElapsed, const float Duration, const float PoseDeltaTime, FValueBundle& Output);
	};

	//////////////////////////////////////////////////////////////////////////
	// Engine built-in value type specializations

	namespace Private
	{
		struct FInertialize_BoneTransformAttribute
		{
			using TransformerType = FInertialize;
			using ValueType = FBoneTransformAnimationAttribute;

			static void TransformBoundValueMap(const FBoundValueMap* PrevSource, const FBoundValueMap* CurrSource, const FBoundValueMap* PrevTarget, const FBoundValueMap* CurrTarget, const float TimeElapsed, const float Duration, const float PoseDeltaTime, FBoundValueMap*& OutputMap, FReallocFun OutputAllocator);
			static void TransformUnboundValueMap(const FUnboundValueMap* PrevSource, const FUnboundValueMap* CurrSource, const FUnboundValueMap* PrevTarget, const FUnboundValueMap* CurrTarget, const float TimeElapsed, const float Duration, const float PoseDeltaTime, FUnboundValueMap*& OutputMap, FReallocFun OutputAllocator);
		};

		struct FInertialize_FloatAttribute
		{
			using TransformerType = FInertialize;
			using ValueType = FFloatAnimationAttribute;

			static void TransformBoundValueMap(const FBoundValueMap* PrevSource, const FBoundValueMap* CurrSource, const FBoundValueMap* PrevTarget, const FBoundValueMap* CurrTarget, const float TimeElapsed, const float Duration, const float PoseDeltaTime, FBoundValueMap*& OutputMap, FReallocFun OutputAllocator);
			static void TransformUnboundValueMap(const FUnboundValueMap* PrevSource, const FUnboundValueMap* CurrSource, const FUnboundValueMap* PrevTarget, const FUnboundValueMap* CurrTarget, const float TimeElapsed, const float Duration, const float PoseDeltaTime, FUnboundValueMap*& OutputMap, FReallocFun OutputAllocator);
		};

		struct FInertialize_TransformAttribute
		{
			using TransformerType = FInertialize;
			using ValueType = FTransformAnimationAttribute;

			static void TransformBoundValueMap(const FBoundValueMap* PrevSource, const FBoundValueMap* CurrSource, const FBoundValueMap* PrevTarget, const FBoundValueMap* CurrTarget, const float TimeElapsed, const float Duration, const float PoseDeltaTime, FBoundValueMap*& OutputMap, FReallocFun OutputAllocator);
			static void TransformUnboundValueMap(const FUnboundValueMap* PrevSource, const FUnboundValueMap* CurrSource, const FUnboundValueMap* PrevTarget, const FUnboundValueMap* CurrTarget, const float TimeElapsed, const float Duration, const float PoseDeltaTime, FUnboundValueMap*& OutputMap, FReallocFun OutputAllocator);
		};

		struct FInertialize_VectorAttribute
		{
			using TransformerType = FInertialize;
			using ValueType = FVectorAnimationAttribute;

			static void TransformBoundValueMap(const FBoundValueMap* PrevSource, const FBoundValueMap* CurrSource, const FBoundValueMap* PrevTarget, const FBoundValueMap* CurrTarget, const float TimeElapsed, const float Duration, const float PoseDeltaTime, FBoundValueMap*& OutputMap, FReallocFun OutputAllocator);
			static void TransformUnboundValueMap(const FUnboundValueMap* PrevSource, const FUnboundValueMap* CurrSource, const FUnboundValueMap* PrevTarget, const FUnboundValueMap* CurrTarget, const float TimeElapsed, const float Duration, const float PoseDeltaTime, FUnboundValueMap*& OutputMap, FReallocFun OutputAllocator);
		};

		struct FInertialize_QuaternionAttribute
		{
			using TransformerType = FInertialize;
			using ValueType = FQuaternionAnimationAttribute;

			static void TransformBoundValueMap(const FBoundValueMap* PrevSource, const FBoundValueMap* CurrSource, const FBoundValueMap* PrevTarget, const FBoundValueMap* CurrTarget, const float TimeElapsed, const float Duration, const float PoseDeltaTime, FBoundValueMap*& OutputMap, FReallocFun OutputAllocator);
			static void TransformUnboundValueMap(const FUnboundValueMap* PrevSource, const FUnboundValueMap* CurrSource, const FUnboundValueMap* PrevTarget, const FUnboundValueMap* CurrTarget, const float TimeElapsed, const float Duration, const float PoseDeltaTime, FUnboundValueMap*& OutputMap, FReallocFun OutputAllocator);
		};
	}
}

#undef UE_API
