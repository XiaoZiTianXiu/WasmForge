// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreFwd.h"
#include "UObject/ObjectMacros.h"
#include "UObject/UObjectGlobals.h"
#include "WorldPartition/WorldPartitionPropertyOverride.h"
#include "LevelInstancePropertyOverridePolicy.generated.h"

UCLASS(Abstract, NotBlueprintable)
class ULevelInstancePropertyOverridePolicy : public UWorldPartitionPropertyOverridePolicy
{
	GENERATED_BODY()
public:
	ENGINE_API ULevelInstancePropertyOverridePolicy(FVTableHelper& Helper);
	ULevelInstancePropertyOverridePolicy() = default;
	virtual ~ULevelInstancePropertyOverridePolicy() = default;

#if WITH_EDITOR
	ENGINE_API virtual bool CanOverrideProperty(const FProperty* InProperty) const override final;

protected:
	virtual bool CanOverridePropertyImpl(const FProperty* InProperty) const { return true; }
#endif
};
