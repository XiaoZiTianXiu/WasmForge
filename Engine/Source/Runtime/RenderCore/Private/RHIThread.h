// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Misc/Optional.h"

enum class ERHIThreadMode
{
	None,
	DedicatedThread,
	Tasks
};

// Start the dedicated RHI thread
void StartRHIThread();

// Stop the dedicated RHI thread
void StopRHIThread();

extern TOptional<ERHIThreadMode> GPendingRHIThreadMode;
