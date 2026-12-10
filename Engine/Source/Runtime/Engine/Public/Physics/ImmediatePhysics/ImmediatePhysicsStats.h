// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Stats/Stats.h"

DECLARE_STATS_GROUP(TEXT("Immediate Physics"), STATGROUP_ImmediatePhysics, STATCAT_Advanced);
DECLARE_STATS_GROUP(TEXT("Immediate Physics Counters"), STATGROUP_ImmediatePhysicsCounters, STATCAT_Advanced);

DECLARE_CYCLE_STAT_EXTERN(TEXT("RigidBodyNodeInitTime"), STAT_RigidBodyNodeInitTime, STATGROUP_ImmediatePhysics,);
DECLARE_CYCLE_STAT_EXTERN(TEXT("RigidBodyNodeInitTime_SetupSimulation"), STAT_RigidBodyNodeInitTime_SetupSimulation, STATGROUP_ImmediatePhysics,);
