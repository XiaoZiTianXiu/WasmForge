// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AudioOscilloscopeEnums.generated.h"

UENUM(BlueprintType)
enum class EAudioOscilloscopeTriggerMode : uint8
{
	None    UMETA(DisplayName = "None"),
	Rising  UMETA(DisplayName = "Rising"),
	Falling UMETA(DisplayName = "Falling")
};
