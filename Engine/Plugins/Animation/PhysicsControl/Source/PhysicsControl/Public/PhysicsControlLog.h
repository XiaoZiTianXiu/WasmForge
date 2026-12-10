// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Logging/LogMacros.h"

#if UE_BUILD_SHIPPING || UE_BUILD_TEST
PHYSICSCONTROL_API DECLARE_LOG_CATEGORY_EXTERN(LogPhysicsControl, Warning, Warning);
#else
PHYSICSCONTROL_API DECLARE_LOG_CATEGORY_EXTERN(LogPhysicsControl, Log, All);
#endif


