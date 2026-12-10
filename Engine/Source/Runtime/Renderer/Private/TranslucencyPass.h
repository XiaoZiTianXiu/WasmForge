// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/EnumClassFlags.h"

enum class ETranslucencyView
{
	None       = 0,
	UnderWater = 1 << 0,
	AboveWater = 1 << 1,
	RayTracing = 1 << 2
};
ENUM_CLASS_FLAGS(ETranslucencyView);