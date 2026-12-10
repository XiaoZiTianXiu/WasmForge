// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "UAF/Math/VQSTransform.h"
#include "UAF/Math/VQVTransform.h"

namespace UE::UAF
{
	// List of supported bone transform types
	enum class EBoneTransformType : uint8
	{
		// A VQS transform supports rotation, translation, and uniform scaling
		// @see TVQSTransform
		VQSf,
		VQSd,

		// A VQV transform supports rotation, translation, and pseudo-non-uniform scaling
		// @see TVQVTransform, FTransform
		VQVf,
		VQVd,
	};

	// How many bone transform types we support
	inline constexpr uint32 NUM_BONE_TRANSFORM_TYPES = 4;

	// Non-uniform scale is common (MetaHuman correctives, RigLogic joints) so we default to it
	inline constexpr EBoneTransformType DEFAULT_BONE_TRANSFORM_TYPE = EBoneTransformType::VQVd;

	// Template function that returns the bone transform type from a transform type
	template<class TransformType>
	constexpr EBoneTransformType GetBoneTransformType();

	template<>
	constexpr EBoneTransformType GetBoneTransformType<FVQSTransformf>()
	{
		return EBoneTransformType::VQSf;
	}

	template<>
	constexpr EBoneTransformType GetBoneTransformType<FVQSTransformd>()
	{
		return EBoneTransformType::VQSd;
	}

	template<>
	constexpr EBoneTransformType GetBoneTransformType<FVQVTransformf>()
	{
		return EBoneTransformType::VQVf;
	}

	template<>
	constexpr EBoneTransformType GetBoneTransformType<FVQVTransformd>()
	{
		return EBoneTransformType::VQVd;
	}
}
