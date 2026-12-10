// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PhysicsSyncInsights.h"

#if UE_PHYSICS_SYNC_INSIGHTS

#include "HAL/IConsoleManager.h"

int32 GPhysicsSyncInformationInsights = 0;
static FAutoConsoleVariableRef CVarPhysicsSyncInformationInsights(
	TEXT("r.PhysicsSyncInformationInsights"),
	GPhysicsSyncInformationInsights,
	TEXT("Whether to show PhysicsSync events in UnrealInsights:")
	TEXT("0 - No information (default)")
	TEXT("1 - Per-stage bookmarks carrying frame counter")
	TEXT("2 - Per-stage bookmarks plus per-stage delta-ms in the bookmark name")
);

UE_TRACE_CHANNEL_DEFINE(PhysicsSyncChannel);

#endif // UE_PHYSICS_SYNC_INSIGHTS
