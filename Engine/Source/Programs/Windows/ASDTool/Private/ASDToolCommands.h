// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

// ASDTool - Advanced Shader Delivery Tool. See ASDTool.cpp for the user-facing usage.

DECLARE_LOG_CATEGORY_EXTERN(LogASDTool, Log, All);

namespace ASDTool
{

// Subcommand entry points. See each .cpp for argument parsing and behavior.
int32 GenerateSODBs();
int32 SetupCompileJobs();
int32 CompilePSDBs();        // Dispatcher: spawn N workers, merge shards, compress.
int32 CompilePSDBWorker();   // Spawned-child compile loop. Not user-facing.
int32 CompilePSO();          // Single-PSO debug repro tool (in-process).
int32 RegisterPSDBs();

};
