// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if !PLATFORM_WINDOWS
	#error this code should only be included on Windows
#endif

#include "HAL/Platform.h"

#if PLATFORM_CPU_X86_FAMILY
	#include <intrin.h>
	#include <smmintrin.h>
#endif

#include "Microsoft/MicrosoftPlatformMath.h"

typedef FMicrosoftPlatformMathBase FWindowsPlatformMath;
typedef FWindowsPlatformMath FPlatformMath;
