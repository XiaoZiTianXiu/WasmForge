// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

#include "TakeRecorderSpawnableBehavior.generated.h"

UENUM(BlueprintType)
enum class ETakeRecorderSpawnableOverwriteBehavior : uint8
{
	/** Use the project default to determine if spawnables are overwritten */
	ProjectDefault,
	/** Overwrite one existing spawnable similar to behavior in UE 5.7 and below */
	OverwriteLegacy UMETA(DisplayName = "Overwrite (Legacy)"),
	/** Creates a new spawnable */
	CreateNew
};