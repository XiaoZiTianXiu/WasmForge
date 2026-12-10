// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Containers/UnrealString.h"

/**
 * Session-side record types: the typed records the RetainInSession policy writes into the
 * session-owned maps. Kept out of TraceSession.h so the shared providers can name these without
 * pulling the session header.
 */

// Timer spec from CPU profiler
struct FTimerInfo
{
	FString Name;
	uint32 TimerId = 0;
};

// One CPU scope enter/exit pair
struct FScopeEvent
{
	double StartTime = 0.0;
	double Duration = 0.0;          // inclusive time (end - start)
	double ExclusiveDuration = 0.0; // duration minus direct children
	uint32 ThreadId = 0;
	int32 Depth = 0;
	uint32 ParentTimerId = 0; // resolved timer ID of direct parent (0 = root)
};

// Counter spec
struct FCounterInfo
{
	FString Name;
	FString Group;
	bool bIsFloat = false;
	uint16 CounterId = 0;
};

// Counter sample
struct FCounterSample
{
	double Time = 0.0;
	double Value = 0.0; // int64 values promoted to double
};
