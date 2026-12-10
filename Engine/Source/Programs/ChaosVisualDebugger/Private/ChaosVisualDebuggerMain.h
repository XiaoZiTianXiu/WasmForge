// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "HAL/Platform.h"

// This is the platform independent entry point to the visual debugger
// It returns the error level
int32 RunChaosVisualDebugger(const TCHAR* CommandLine);