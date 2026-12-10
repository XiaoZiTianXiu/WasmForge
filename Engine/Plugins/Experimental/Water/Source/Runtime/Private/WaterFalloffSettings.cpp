// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WaterFalloffSettings.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(WaterFalloffSettings)

FWaterFalloffSettings::FWaterFalloffSettings()
	: FalloffMode(EWaterBrushFalloffMode::Angle)
	, FalloffAngle(45.0f)
	, FalloffWidth(1024.0f)
	, EdgeOffset(0)
	, ZOffset(0)
{
}

