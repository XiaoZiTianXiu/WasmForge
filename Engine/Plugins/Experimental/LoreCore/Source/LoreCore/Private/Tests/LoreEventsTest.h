// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

extern "C" {
#include "lore.h"
}

#include "LoreTypes.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace LoreEvents
{
	/**
	 * Synthetic events, shaped as LoreLib would deliver them.
	 */
	lore_event_t MakeLogEvent(lore_log_level_t Level, const FString& Message);
	lore_event_t MakeErrorEvent(uint32 ErrorType, const FString& ErrorInner);
	lore_event_t MakeCompleteEvent(int32 Status);
	lore_event_t MakeEndEvent();
	lore_event_t MakeLockFileQueryBeginEvent(uint64 Count);
	lore_event_t MakeLockFileQueryEvent(const FLoreBranchId& Branch, const FString& Path,
		const FString& Owner, uint64 LockedAt);
}

#endif // WITH_DEV_AUTOMATION_TESTS
