// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "ProfilingDebugging/CsvProfiler.h"

CHAOS_API DECLARE_LOG_CATEGORY_EXTERN(LogChaosGeneral, Log, All);
CHAOS_API DECLARE_LOG_CATEGORY_EXTERN(LogChaosThread, Log, All);
CHAOS_API DECLARE_LOG_CATEGORY_EXTERN(LogChaosSimulation, Log, All);
CHAOS_API DECLARE_LOG_CATEGORY_EXTERN(LogChaosDebug, Log, All);
CHAOS_API DECLARE_LOG_CATEGORY_EXTERN(LogChaosDataflow, Log, All);

CHAOS_API DECLARE_LOG_CATEGORY_EXTERN(LogChaos, Log, All);

UE_DEPRECATED(5.7, "Use LogChaos instead")
CHAOS_API DECLARE_LOG_CATEGORY_EXTERN(UManagedArrayLogging, NoLogging, All);

CSV_DECLARE_CATEGORY_MODULE_EXTERN(CHAOS_API, Chaos);

CSV_DECLARE_CATEGORY_MODULE_EXTERN(CHAOS_API, PhysicsVerbose);
CSV_DECLARE_CATEGORY_MODULE_EXTERN(CHAOS_API, PhysicsCounters);
