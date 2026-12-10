// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/IConsoleManager.h"

/**
 * Enable/disable media.
 * 
 * May be useful if media needs to be disabled without doing any changes to the nDisplay configuration asset.
 */
extern TAutoConsoleVariable<bool> CVarMediaEnabled;
