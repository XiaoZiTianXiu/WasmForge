// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"

namespace UE
{
	namespace Anim
	{
		struct FAttributeBlendData;
		struct FStackAttributeContainer;

		/** Interface required to implement for user-defined blending behaviour of an animation attribute type. See TAttributeBlendOperator for an example implementation. */
		class IAttributeBlendOperator
		{
		public:
			virtual ~IAttributeBlendOperator() = default;

			/** Invoked when two or multiple sets of attribute container inputs are to be blended together*/
			virtual void Blend(const FAttributeBlendData& BlendData, FStackAttributeContainer* OutAttributes) const = 0;

			/**
			 * Invoked when two sets of attribute container inputs are to be blended together, where the first of the two inputs doubles
			 * as the output container. The result has to match Blend writing into an empty container, which is what the default
			 * implementation falls back to - override it to blend without staging the result in a temporary container first.
			 * Note that adding entries to InOutAttributes invalidates the attribute identifiers BlendData refers to, so any entry that
			 * is missing from it has to be added once BlendData is no longer iterated over.
			 */
			ENGINE_API virtual void BlendInPlace(const FAttributeBlendData& BlendData, FStackAttributeContainer* InOutAttributes) const;

			/** Invoked when two or multiple sets of attribute container inputs are to be blended together, using individual bone weights */
			virtual void BlendPerBone(const FAttributeBlendData& BlendData, FStackAttributeContainer* OutAttributes) const = 0;

			/**
			 * Invoked when two sets of attribute container inputs are to be blended together, using individual bone weights, where the
			 * first of the two inputs doubles as the output container. The result has to match BlendPerBone writing into an empty container,
			 * which is what the default implementation falls back to - override it to blend without staging the result in a temporary
			 * container first. Note that adding entries to InOutAttributes invalidates the attribute identifiers BlendData refers to, so
			 * any entry that is missing from it has to be added once BlendData is no longer iterated over.
			 */
			ENGINE_API virtual void BlendPerBoneInPlace(const FAttributeBlendData& BlendData, FStackAttributeContainer* InOutAttributes) const;

			/** Invoked when an attribute container A is expected to override attributes in container B */
			virtual void Override(const FAttributeBlendData& BlendData, FStackAttributeContainer* OutAttributes) const = 0;

			/** Invoked when an attribute container A is accumulated into container B */
			virtual void Accumulate(const FAttributeBlendData& BlendData, FStackAttributeContainer* OutAttributes) const = 0;
			
			/** Invoked when an attribute container A is accumulated into container B with additional per attribute weight overrides */
			virtual void AccumulateWithOverrideWeights(const FAttributeBlendData& BlendData, FStackAttributeContainer* OutAttributes) const = 0;

			/** Invoked when an attribute container is supposed to be made additive with regards to container B */
			virtual void ConvertToAdditive(const FAttributeBlendData& BlendData, FStackAttributeContainer* OutAdditiveAttributes) const = 0;

			/** Invoked to interpolate between two individual attribute type values, according to the provided alpha */
			virtual void Interpolate(const void* FromData, const void* ToData, float Alpha, void* InOutData) const = 0;
		};
	}
}
