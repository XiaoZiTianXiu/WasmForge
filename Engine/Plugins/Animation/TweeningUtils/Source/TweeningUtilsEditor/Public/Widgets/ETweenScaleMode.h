// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

namespace UE::TweeningUtilsEditor
{
/** Affects how blend values, which are normalized to the range -1.0 to 1.0, are interpreted. */
enum class ETweenScaleMode : uint8
{
	/** -1.0 to 1.0 maps to -100% to +100% */
	Normalized,
	/** -1.0 to 1.0 maps to -200% to +200% */
	Overshoot
};
}