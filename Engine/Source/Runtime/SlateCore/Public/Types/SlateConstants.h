// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "HAL/IConsoleManager.h"

/** How much to scroll for each click of the mouse wheel (in Slate Screen Units). */
extern SLATECORE_API TAutoConsoleVariable<float> GlobalScrollAmount;
inline float GetGlobalScrollAmount() { return GlobalScrollAmount.GetValueOnAnyThread(); }

/** How much to multiply scroll amount when using gamepad. */
extern SLATECORE_API TAutoConsoleVariable<float> GlobalGamepadScrollMultiplier;
inline float GetGlobalGamepadScrollMultiplier() { return GlobalGamepadScrollMultiplier.GetValueOnAnyThread(); }

/**  */
extern SLATECORE_API float GSlateContrast;
