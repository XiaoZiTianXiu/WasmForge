// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Object.h"

#include "AudioPropertiesBindings.generated.h"

UCLASS(MinimalAPI)
class UAudioPropertiesBindings : public UObject
{
	GENERATED_BODY()

	UAudioPropertiesBindings() = default;

public:
	UPROPERTY(EditDefaultsOnly, Category = "Default")
	TMap<FName, FName> ObjectPropertyToSheetPropertyMap;
};
