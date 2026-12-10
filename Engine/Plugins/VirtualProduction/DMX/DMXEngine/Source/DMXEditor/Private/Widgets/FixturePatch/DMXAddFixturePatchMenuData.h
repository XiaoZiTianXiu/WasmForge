// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Object.h"

#include "DMXAddFixturePatchMenuData.generated.h"


class UDMXEntityFixtureType;


UCLASS(Config = DMXEditor)
class UDMXAddFixturePatchMenuData
	: public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY(Config)
	TSoftObjectPtr<UDMXEntityFixtureType> SoftFixtureType;

	UPROPERTY(Config)
	int32 ActiveModeIndex = 0;

	UPROPERTY(Config)
	int32 NumPatches = 0;

	UPROPERTY(Config)
	bool bIncrementChannelAfterPatching = true;
};
