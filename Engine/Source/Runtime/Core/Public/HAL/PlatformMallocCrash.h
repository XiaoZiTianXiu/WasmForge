// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreTypes.h"

#include "GenericPlatform/GenericPlatformMallocCrash.h"

#if PLATFORM_USES_STACKBASED_MALLOC_CRASH
typedef FGenericStackBasedMallocCrash FPlatformMallocCrash;
#else
typedef FGenericPlatformMallocCrash FPlatformMallocCrash;
#endif
