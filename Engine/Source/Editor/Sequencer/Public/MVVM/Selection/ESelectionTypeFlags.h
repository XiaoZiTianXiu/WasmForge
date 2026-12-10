// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"
#include "Misc/EnumClassFlags.h"

namespace UE::Sequencer
{
/** Specifies some parts of a Sequencer selection */
enum class ESelectionTypeFlags : uint8
{
	None,
	
	Outliner = 1 << 0,
	TrackArea = 1 << 1,
	KeySelection = 1 << 2,
	MarkedFrames = 1 << 3,
	
	All = Outliner | TrackArea | KeySelection | MarkedFrames
};
ENUM_CLASS_FLAGS(ESelectionTypeFlags);
}