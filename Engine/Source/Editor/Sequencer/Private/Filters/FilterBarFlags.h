// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "HAL/Platform.h"
#include "Misc/EnumClassFlags.h"

namespace UE::Sequencer
{
/** Flags that affect filtering */
enum class EFilterFlags : uint8
{
	None = 0,
	
	/** If set, then USequencerSettings::bIncludePinnedInFilter is allowed to effect. If the setting is disabled, pinned items skip filters. */
	PinnedItemsCanSkipFiltering = 1 << 0
};
ENUM_CLASS_FLAGS(EFilterFlags);
} // namespace UE::Sequencer
