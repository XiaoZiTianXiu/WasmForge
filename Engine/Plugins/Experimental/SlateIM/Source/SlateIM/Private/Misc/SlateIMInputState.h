// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "InputCoreTypes.h"

enum class ESlateIMKeyState : uint8
{
	Idle,
	Pressed,
	Held,
	Released,
};

struct FSlateIMInputState
{
	TMap<FKey, ESlateIMKeyState> KeyStateMap;
	TMap<FKey, float> AnalogValueMap;
};
