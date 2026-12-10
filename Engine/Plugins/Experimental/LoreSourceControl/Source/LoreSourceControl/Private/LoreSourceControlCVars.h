// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "HAL/IConsoleManager.h"

namespace LoreSourceControlCVars
{

// Is the URCv2 binary compatibility check enabled?
extern TAutoConsoleVariable<bool> CVarLoreRevisionControlCompatibilityCheckV2;

// The interval for the async save timer.
extern TAutoConsoleVariable<int32> CVarLoreRevisionControlAsyncSaveIntervalV2;

// The interval for the async push timer.
extern TAutoConsoleVariable<int32> CVarLoreRevisionControlAsyncPushIntervalV2;

// Is the directory pruning enabled or not?
extern TAutoConsoleVariable<bool> CVarLoreRevisionControlPruneDirectoriesEnable;

// Is the directory tracking enabled or not?
extern TAutoConsoleVariable<bool> CVarLoreRevisionControlTrackDirectoriesEnable;

// Is the support for parallel SCC operations enabled or not?
extern TAutoConsoleVariable<bool> CVarLoreRevisionControlOptimizeParallelOperations;

// Is the support for SCC operations without disk reset enabled or not?
extern TAutoConsoleVariable<bool> CVarLoreRevisionControlOptimizeNoReset;

// Is the support for in-place lock status updates enabled or not?
extern TAutoConsoleVariable<bool> CVarLoreRevisionControlOptimizeLockStatus;

// Is the diagnostic logging of source control states written into TEDS enabled or not?
extern TAutoConsoleVariable<bool> CVarLoreRevisionControlTedsLogStateUpdates;

}