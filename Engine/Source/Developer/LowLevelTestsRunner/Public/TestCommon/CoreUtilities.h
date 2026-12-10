// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Async/TaskGraphInterfaces.h"

void InitGWarn();

void InitIOThreadPool(bool MultiThreaded = false, int32 StackSize = 128 * 1024);

void InitThreadPool(bool MultiThreaded = false, int32 StackSize = 128 * 1024);

void InitBackgroundPriorityThreadPool(bool MultiThreaded = false, int32 StackSize = 128 * 1024);

void InitAllThreadPools(bool MultiThreaded = false);

void CleanupThreadPool();

void CleanupIOThreadPool();

void CleanupBackgroundPriorityThreadPool();

void CleanupAllThreadPools();

void InitTaskGraph(bool MultiThreaded = false, ENamedThreads::Type ThreadToAttach = ENamedThreads::GameThread);

void CleanupTaskGraph();

void InitTaskGraphAndDependencies(bool MultiThreaded = false);

void CleanupTaskGraphAndDependencies();

void CleanupPlatform();