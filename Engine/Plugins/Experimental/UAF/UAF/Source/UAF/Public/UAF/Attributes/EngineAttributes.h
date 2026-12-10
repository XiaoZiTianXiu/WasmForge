// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Animation/BuiltInAttributeTypes.h"

#include "EngineAttributes.generated.h"

#define UE_API UAF_API

// A bone transform is a special attribute type that allows for template specialization
USTRUCT(BlueprintType)
struct FBoneTransformAnimationAttribute : public FTransformAnimationAttribute
{
	GENERATED_BODY()

	// Allow promotion from plain transform to bone transform
	using FTransformAnimationAttribute::operator=;
};

namespace UE::Anim
{
	template<>
	struct TAttributeTypeTraits<FBoneTransformAnimationAttribute> : public TAttributeTypeTraits<FTransformAnimationAttribute>
	{
		// Inherit the flags from FTransformAnimationAttribute
	};
}

namespace UE::UAF
{
	// Handles registration for built-in engine attributes and value types
	UE_API void RegisterEngineAttributes();
}

#undef UE_API
