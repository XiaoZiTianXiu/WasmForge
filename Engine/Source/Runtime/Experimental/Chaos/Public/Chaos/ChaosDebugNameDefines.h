// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#ifndef CHAOS_DEBUG_NAME
#define CHAOS_DEBUG_NAME 0
#endif

#ifndef CHAOS_SOLVER_DEBUG_NAME
#define CHAOS_SOLVER_DEBUG_NAME CHAOS_DEBUG_NAME || WITH_CHAOS_VISUAL_DEBUGGER
#endif