// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"
#include "Misc/EnumClassFlags.h"

namespace UE::TakeRecorder
{
enum class EHitchDrawFlags : uint8
{
	None = 0,

	DrawSkippedTimecodeMarkers = 1 << 0,
	DrawRepeatedTimecodeMarkers = 1 << 1,
	DrawCatchupRanges = 1 << 2,

	All = DrawSkippedTimecodeMarkers | DrawRepeatedTimecodeMarkers | DrawCatchupRanges
};
ENUM_CLASS_FLAGS(EHitchDrawFlags);
}
