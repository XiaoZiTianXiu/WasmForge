// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreFwd.h"
#include "UObject/ObjectMacros.h"
#include "UObject/UObjectGlobals.h"
#include "LevelInstance/LevelInstancePropertyOverridePolicy.h"
#include "LevelInstancePropertyOverrideSamplePolicy.generated.h"

UCLASS(MinimalAPI)
class ULevelInstancePropertyOverrideSamplePolicy : public ULevelInstancePropertyOverridePolicy
{
	GENERATED_BODY()
public:
	ULevelInstancePropertyOverrideSamplePolicy() {}
	virtual ~ULevelInstancePropertyOverrideSamplePolicy() = default;

#if WITH_EDITOR
	virtual bool CanOverridePropertyImpl(const FProperty* InProperty) const override;
#endif
};
