// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "HAL/PlatformMemory.h"

namespace PlatformMemoryHelpers
{

	//@return platform specific current memory statistics - caches value for same frame to avoid repeated costly platform calls.
	CORE_API FPlatformMemoryStats GetFrameMemoryStats();
}