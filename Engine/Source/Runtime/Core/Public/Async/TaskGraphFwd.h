// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/*=============================================================================
	TaskGraphFwd.h: TaskGraph library
=============================================================================*/

#pragma once

#include "Templates/RefCounting.h"

class FBaseGraphTask;

/** Generic task used by the task graph system */
using FGraphEvent = FBaseGraphTask;

/** Convenience typedef for a reference counted pointer to a graph event */
using FGraphEventRef = TRefCountPtr<FBaseGraphTask>;
