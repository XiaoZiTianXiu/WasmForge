// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "OutputMeterDashboardSettings.generated.h"

USTRUCT()
struct FOutputMeterDashboardSettings
{
	GENERATED_BODY()

	UPROPERTY(config)
	float LoudnessMetersSlotSize = 0.75f;

	UPROPERTY(config)
	float RMSMeterSlotSize = 0.25f;

	UPROPERTY(config)
	bool bLoudnessMetersCollapsed = false;

	UPROPERTY(config)
	bool bRMSMeterCollapsed = false;
};
