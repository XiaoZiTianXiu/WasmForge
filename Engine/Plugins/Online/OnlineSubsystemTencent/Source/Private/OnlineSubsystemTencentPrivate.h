// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "OnlineSubsystem.h"


#if WITH_ENGINE
#endif

#define RAIL_METADATA_KEY_SEPARATOR TEXT(",")

/** pre-pended to all mcp logging */
#undef ONLINE_LOG_PREFIX
#define ONLINE_LOG_PREFIX TEXT("TENCENT: ")
