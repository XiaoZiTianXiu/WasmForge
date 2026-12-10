// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "UAF/Attributes/EngineAttributes.h"
#include "UAF/ValueRuntime/Transformers/Transformer.h"

#define UE_API UAF_API

namespace UE::UAF::Transformers
{
	// Attribute value transformer to interpolate values
	// Make sure to also implement variations for Overwrite and Accumulate
	struct FInterpolate final : public FValueTransformer
	{
		static UE_API FName TransformerName;

		// If the output buffer is nullptr, an allocator is provided and the implementation is responsible for allocating the output buffer and returning it
		// Note that the input/output buffers can be the same buffer
		// Per-value map is optional, we have 2 cases:
		//   - Per-value weights is set, (bound values only) here WeightB is unused because each bound value will have a well-defined weight to use.
		//     - The typed set of the per-value weights must match the inputs (we assert this) so the weights map is guaranteed to have a weight for each value.
		//   - Per-value weights is not set, here WeightB is the flat weight to apply to all values and PerValueWeightsScaleFactor must go unused.
		//   - In either case one parameter goes unused but this is intentional.
		// Unbound values do not support per-value weights, they use a flat WeightB to apply to all values.
		using FTransformBoundValueMapFunc = void (*)(const FBoundValueMap* MapA, const FBoundValueMap* MapB, const FBoundValueMap* PerValueWeightMapB, float WeightB, float PerValueWeightsScaleFactor, FBoundValueMap*& OutputMap, FReallocFun OutputAllocator);
		using FTransformUnboundValueMapFunc = void (*)(const FUnboundValueMap* MapA, const FUnboundValueMap* MapB, float WeightB, FUnboundValueMap*& OutputMap, FReallocFun OutputAllocator);

		// Interpolate attribute values
		// Output = lerp(A, B, WeightB)
		// Output = (A * (1.0 - WeightB)) + (B * WeightB)
		// This function supports outputting to either input
		static UE_API void Apply(const FValueTransformerMapPtr& TransformerMap, const FValueBundle& InputA, const FValueBundle& InputB, float WeightB, FValueBundle& Output);

		// Interpolate attribute values using per-value weights
		// Per-value weights are only applied to bound values.
		// PerValueWeightsScaleFactor is only applied to the per-value weights, not WeightB. This also means PerValueWeightsScaleFactor only ever affects bound values.
		// Likewise, WeightB is only ever applied when not using per-value weights.
		// Bound:   Output = lerp(A, B, PerValueWeightB * PerValueWeightsScaleFactor)
		// Unbound: Output = lerp(A, B, WeightB)
		// This function supports outputting to either input
		static UE_API void Apply(const FValueTransformerMapPtr& TransformerMap, const FValueBundle& InputA, const FValueBundle& InputB, const FValueBundle& PerValueWeightsB, float WeightB, float PerValueWeightsScaleFactor, FValueBundle& Output);
	};

	//////////////////////////////////////////////////////////////////////////
	// Engine built-in value type specializations

	namespace Private
	{
		struct FInterpolate_BoneTransformAttribute
		{
			using TransformerType = FInterpolate;
			using ValueType = FBoneTransformAnimationAttribute;

			static void TransformBoundValueMap(const FBoundValueMap* MapA, const FBoundValueMap* MapB, const FBoundValueMap* PerValueWeightMapB, float WeightB, float PerValueWeightsScaleFactor, FBoundValueMap*& OutputMap, FReallocFun OutputAllocator);
			static void TransformUnboundValueMap(const FUnboundValueMap* MapA, const FUnboundValueMap* MapB, float WeightB, FUnboundValueMap*& OutputMap, FReallocFun OutputAllocator);
		};

		struct FInterpolate_FloatAttribute
		{
			using TransformerType = FInterpolate;
			using ValueType = FFloatAnimationAttribute;

			static void TransformBoundValueMap(const FBoundValueMap* MapA, const FBoundValueMap* MapB, const FBoundValueMap* PerValueWeightMapB, float WeightB, float PerValueWeightsScaleFactor, FBoundValueMap*& OutputMap, FReallocFun OutputAllocator);
			static void TransformUnboundValueMap(const FUnboundValueMap* MapA, const FUnboundValueMap* MapB, float WeightB, FUnboundValueMap*& OutputMap, FReallocFun OutputAllocator);
		};

		struct FInterpolate_IntegerAttribute
		{
			using TransformerType = FInterpolate;
			using ValueType = FIntegerAnimationAttribute;

			static void TransformBoundValueMap(const FBoundValueMap* MapA, const FBoundValueMap* MapB, const FBoundValueMap* PerValueWeightMapB, float WeightB, float PerValueWeightsScaleFactor, FBoundValueMap*& OutputMap, FReallocFun OutputAllocator);
			static void TransformUnboundValueMap(const FUnboundValueMap* MapA, const FUnboundValueMap* MapB, float WeightB, FUnboundValueMap*& OutputMap, FReallocFun OutputAllocator);
		};

		struct FInterpolate_TransformAttribute
		{
			using TransformerType = FInterpolate;
			using ValueType = FTransformAnimationAttribute;

			static void TransformBoundValueMap(const FBoundValueMap* MapA, const FBoundValueMap* MapB, const FBoundValueMap* PerValueWeightMapB, float WeightB, float PerValueWeightsScaleFactor, FBoundValueMap*& OutputMap, FReallocFun OutputAllocator);
			static void TransformUnboundValueMap(const FUnboundValueMap* MapA, const FUnboundValueMap* MapB, float WeightB, FUnboundValueMap*& OutputMap, FReallocFun OutputAllocator);
		};

		struct FInterpolate_VectorAttribute
		{
			using TransformerType = FInterpolate;
			using ValueType = FVectorAnimationAttribute;

			static void TransformBoundValueMap(const FBoundValueMap* MapA, const FBoundValueMap* MapB, const FBoundValueMap* PerValueWeightMapB, float WeightB, float PerValueWeightsScaleFactor, FBoundValueMap*& OutputMap, FReallocFun OutputAllocator);
			static void TransformUnboundValueMap(const FUnboundValueMap* MapA, const FUnboundValueMap* MapB, float WeightB, FUnboundValueMap*& OutputMap, FReallocFun OutputAllocator);
		};

		struct FInterpolate_QuaternionAttribute
		{
			using TransformerType = FInterpolate;
			using ValueType = FQuaternionAnimationAttribute;

			static void TransformBoundValueMap(const FBoundValueMap* MapA, const FBoundValueMap* MapB, const FBoundValueMap* PerValueWeightMapB, float WeightB, float PerValueWeightsScaleFactor, FBoundValueMap*& OutputMap, FReallocFun OutputAllocator);
			static void TransformUnboundValueMap(const FUnboundValueMap* MapA, const FUnboundValueMap* MapB, float WeightB, FUnboundValueMap*& OutputMap, FReallocFun OutputAllocator);
		};
	}
}

#undef UE_API
