// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Logging/LogMacros.h"

CHAOSMOVER_API DECLARE_LOG_CATEGORY_EXTERN(LogChaosMover, Log, All);

// Logging from inside a simulation step. The message is followed by whose step it is: owner, server/client, the
// owner's role, the server frame and whether the step is a resimulation (UChaosMoverSimulation::DescribeNetContext).
// Simulation is a UChaosMoverSimulation pointer, TimeStep an FMoverTimeStep. Use these rather than UE_LOGF for
// anything a mode, executor, source, transition, effect or behavior logs, so every such line can be told apart across
// the characters and the server and clients that share a log.
#define CHAOSMOVER_STEP_LOGF(Verbosity, Simulation, TimeStep, Format, ...) \
	UE_LOGF(LogChaosMover, Verbosity, Format " %ls", ##__VA_ARGS__, *(Simulation)->DescribeNetContext(TimeStep))

// The same outside a step (init, teardown, rollback): owner, side and role, no frame.
#define CHAOSMOVER_OWNER_LOGF(Verbosity, Simulation, Format, ...) \
	UE_LOGF(LogChaosMover, Verbosity, Format " %ls", ##__VA_ARGS__, *(Simulation)->DescribeNetContext())