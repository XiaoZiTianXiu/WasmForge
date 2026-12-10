// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"

/** 
 * Interface for ticking runnables when there's only one thread available and 
 * multithreading is disabled.
 */
class FSingleThreadRunnable
{
public:

	virtual ~FSingleThreadRunnable() = default;

	/* Tick function. */
	virtual void Tick() = 0;
};
