// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "NavigationDataResolution.generated.h"

UENUM()
enum class ENavigationDataResolution : uint8
{
	Low = 0,
	Default = 1,
	High = 2,
	Invalid = 3 UMETA(DisplayName="None"),
	MAX = 3,
};