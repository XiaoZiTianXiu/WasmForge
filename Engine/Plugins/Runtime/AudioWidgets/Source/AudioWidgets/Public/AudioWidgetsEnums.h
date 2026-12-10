// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AudioWidgetsEnums.generated.h"

UENUM(BlueprintType)
enum class EAudioPanelLayoutType : uint8
{
	Basic    UMETA(DisplayName = "Basic"),
	Advanced UMETA(DisplayName = "Advanced")
};

UENUM()
enum class EAudioUnitsValueType : uint8
{
	Linear,
	Frequency UMETA(DisplayName = "Frequency (Log)"),
	Volume
};
