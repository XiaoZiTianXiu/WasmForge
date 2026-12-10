// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Async/ParallelFor.h"

#include "CoreTypes.h"
#include "HAL/IConsoleManager.h"

CORE_API int32 GParallelForBackgroundYieldingTimeoutMs = 8;
static FAutoConsoleVariableRef CVarParallelForBackgroundYieldingTimeout(
	TEXT("Async.ParallelFor.YieldingTimeout"),
	GParallelForBackgroundYieldingTimeoutMs,
	TEXT("The timeout (in ms) when background priority parallel for task will yield execution to give higher priority tasks the chance to run.")
);

CORE_API bool GParallelForDisableOversubscription = false;
static FAutoConsoleVariableRef CVarParallelForDisableOversubscription(
	TEXT("Async.ParallelFor.DisableOversubscription"),
	GParallelForDisableOversubscription,
	TEXT("If true, do not enable new threads to handle tasks while waiting for a ParallelFor to finish, because new threads can decrease overall performance.")
);