// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LoreSourceControlCVars.h"
#include "LoreSourceControlModule.h"

namespace LoreSourceControlCVars
{

static bool gCompatibilityCheckV2 = true;
TAutoConsoleVariable<bool> CVarLoreRevisionControlCompatibilityCheckV2(
	TEXT("Lore.CompatibilityCheck"),
	gCompatibilityCheckV2,
	TEXT("Enables binary compatibility check."));

static int32 gAsyncSaveIntervalV2 = 1;
TAutoConsoleVariable<int32> CVarLoreRevisionControlAsyncSaveIntervalV2(
	TEXT("Lore.AsyncSaveInterval"),
	gAsyncSaveIntervalV2,
	TEXT("Configures async save interval in seconds."));

static int32 gAsyncPushIntervalV2 = 60;
TAutoConsoleVariable<int32> CVarLoreRevisionControlAsyncPushIntervalV2(
	TEXT("Lore.AsyncPushInterval"),
	gAsyncPushIntervalV2,
	TEXT("Configures async push interval in seconds."));

static bool gPruneDirectoriesEnable = true;
TAutoConsoleVariable<bool> CVarLoreRevisionControlPruneDirectoriesEnable(
	TEXT("Lore.PruneDirectories.Enable"),
	gPruneDirectoriesEnable,
	TEXT("Enables directory pruning on check-in."));

static bool gTrackDirectoriesEnable = true;
TAutoConsoleVariable<bool> CVarLoreRevisionControlTrackDirectoriesEnable(
	TEXT("Lore.TrackDirectories.Enable"),
	gTrackDirectoriesEnable,
	TEXT("Enables directory tracking on check-in."));

static bool gOptimizeParallelOperations = true;
TAutoConsoleVariable<bool> CVarLoreRevisionControlOptimizeParallelOperations(
	TEXT("Lore.Optimize.ParallelOperations"),
	gOptimizeParallelOperations,
	TEXT("Enables optimization for parallel SCC operations when applicable."));

static bool gOptimizeNoReset = true;
TAutoConsoleVariable<bool> CVarLoreRevisionControlOptimizeNoReset(
	TEXT("Lore.Optimize.NoReset"),
	gOptimizeNoReset,
	TEXT("Enables optimization for SCC operations without disk reset."));

static bool gOptimizeLockStatus = true;
TAutoConsoleVariable<bool> CVarLoreRevisionControlOptimizeLockStatus(
	TEXT("Lore.Optimize.LockStatus"),
	gOptimizeLockStatus,
	TEXT("Enables optimization for in-place lock status updates."));

static bool gTedsLogStateUpdates = false;
TAutoConsoleVariable<bool> CVarLoreRevisionControlTedsLogStateUpdates(
	TEXT("LoreSourceControl.TEDS.LogStateUpdates"),
	gTedsLogStateUpdates,
	TEXT("Logs each Lore source control state as it is written into TEDS."));

FAutoConsoleCommand CCmdLoreRevisionControlFocusConflictResolution(
	TEXT("LoreSourceControl.FocusConflictResolution"),
	TEXT("Bring conflict resolution panel into focus."),
	FConsoleCommandDelegate::CreateLambda([]() { FLoreSourceControlModule::Get().RequestConflictResolutionPanelFocus(); })
);

FAutoConsoleCommand CCmdLoreRevisionControlFocusBranchHistory(
	TEXT("LoreSourceControl.FocusBranchHistory"),
	TEXT("Bring branch history panel into focus."),
	FConsoleCommandDelegate::CreateLambda([]() { FLoreSourceControlModule::Get().RequestBranchHistoryPanelFocus(); })
);

FAutoConsoleCommand CCmdLoreRevisionControlFocusBranchExplorer(
	TEXT("LoreSourceControl.FocusBranchExplorer"),
	TEXT("Bring branch explorer panel into focus."),
	FConsoleCommandDelegate::CreateLambda([]() { FLoreSourceControlModule::Get().RequestBranchExplorerDrawerPanelFocus(); })
);

}
