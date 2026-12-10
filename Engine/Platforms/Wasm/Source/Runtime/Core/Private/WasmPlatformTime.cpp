// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WasmPlatformTime.h"

double FWasmPlatformTime::InitTiming()
{
	// Cycles() and Cycles64() count microseconds
	SecondsPerCycle = 1e-6;
	SecondsPerCycle64 = 1e-6;
	return FWasmPlatformTime::Seconds();
}
