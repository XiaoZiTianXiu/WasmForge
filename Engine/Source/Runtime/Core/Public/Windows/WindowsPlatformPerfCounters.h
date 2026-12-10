// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"

class FWindowsPlatformPerfCounters
{
public:
	static CORE_API void Init();
	static CORE_API void Shutdown();
};

typedef FWindowsPlatformPerfCounters FPlatformPerfCounters;