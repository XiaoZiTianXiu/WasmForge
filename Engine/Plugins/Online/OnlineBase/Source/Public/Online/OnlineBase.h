// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"
#include "HAL/IConsoleManager.h"

#ifndef ONLINE_SUCCESS
#define ONLINE_SUCCESS 0
#endif

#ifndef ONLINE_FAIL
#define ONLINE_FAIL (uint32)-1
#endif

#ifndef ONLINE_IO_PENDING
#define ONLINE_IO_PENDING 997
#endif

ONLINEBASE_API TAutoConsoleVariable<int32>&  GetBuildIdOverrideCVar();