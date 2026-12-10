// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "UObject/ObjectMacros.h"
#include "TimeSyncOption.generated.h"

UENUM(BlueprintType)
enum class ETimeSyncOption : uint8
{
	// Time setting will always be as authored
	None = 0,
	// Time setting is interpreted as a multiple of quarter note(s) and kept in sync with the current tempo.
	TempoSync	UMETA(Json="TempoSync"),
	// Time setting is multiplied by the current music playback speed.
	SpeedScale	UMETA(Json="SpeedScale"),
	Num			UMETA(Hidden)
};
