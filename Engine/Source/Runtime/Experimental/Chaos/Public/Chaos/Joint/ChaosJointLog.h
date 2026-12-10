// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#if UE_BUILD_SHIPPING || UE_BUILD_TEST
CHAOS_API DECLARE_LOG_CATEGORY_EXTERN(LogChaosJoint, Warning, Warning);
#else
CHAOS_API DECLARE_LOG_CATEGORY_EXTERN(LogChaosJoint, Log, All);
#endif
