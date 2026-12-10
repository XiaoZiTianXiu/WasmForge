// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "VisualLogger/VisualLoggerDefines.h"
#include "UObject/Object.h"
#include "UObject/WeakObjectPtr.h"
#include "Templates/Casts.h"

#ifndef WITH_GAMEPLAYTASK_DEBUG
#define WITH_GAMEPLAYTASK_DEBUG (WITH_UNREAL_DEVELOPER_TOOLS || !(UE_BUILD_SHIPPING || UE_BUILD_TEST) || UE_DEBUG_RENDERING_ENABLED)
#endif // WITH_GAMEPLAYTASK_DEBUG

namespace FGameplayTasks
{
	inline constexpr uint8 DefaultPriority = 127;
	inline constexpr uint8 ScriptedPriority = 192;
}

