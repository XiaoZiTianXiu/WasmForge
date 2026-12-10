// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/IConsoleManager.h"

namespace PCGLandscapeCVars
{
	PCG_API extern TAutoConsoleVariable<int> CVarLandscapeRefreshTimeDelay;
	PCG_API extern TAutoConsoleVariable<bool> CVarLandscapeDisableRefreshTracking;
	PCG_API extern TAutoConsoleVariable<bool> CVarLandscapeDisableRefreshTrackingInLandscapeEditingMode;
	PCG_API extern TAutoConsoleVariable<bool> CVarLandscapeForceRefreshRuntimeGen;
}