// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LevelInstancePropertyOverrideSamplePolicy.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(LevelInstancePropertyOverrideSamplePolicy)

#if WITH_EDITOR
bool ULevelInstancePropertyOverrideSamplePolicy::CanOverridePropertyImpl(const FProperty* InProperty) const
{
	// Add code here to prevent edit on properties
	return Super::CanOverridePropertyImpl(InProperty);
}
#endif
