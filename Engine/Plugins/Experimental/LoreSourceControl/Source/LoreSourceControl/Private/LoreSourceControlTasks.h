// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Tasks/Task.h"

// Tasks for revision control work; game thread work only runs when pumped so unrelated game thread waits (eg, viewport resizes) can't pick it up
namespace LoreSourceControlTasks
{

void Startup();
void Shutdown();

/** Executes work on a worker thread once the prerequisites have completed. */
UE::Tasks::FTask Execute(const TCHAR* InDebugName, TUniqueFunction<void()>&& InWork, TConstArrayView<UE::Tasks::FTask> InPrerequisites = {});

/** Executes work on a worker thread and waits for it to complete. */
void ExecuteAndWait(const TCHAR* InDebugName, TUniqueFunction<void()>&& InWork);

/** Executes work on the game thread, or immediately when already on the game thread. */
UE::Tasks::FTask ExecuteOnGameThread(const TCHAR* InDebugName, TUniqueFunction<void()>&& InWork);

/** Executes work on the game thread and waits for it to complete. */
void ExecuteOnGameThreadAndWait(const TCHAR* InDebugName, TUniqueFunction<void()>&& InWork);

/** Runs pending game thread work. Must be called from the game thread, at a point where it's safe to run the work. */
void ProcessGameThreadUntilIdle();

}
