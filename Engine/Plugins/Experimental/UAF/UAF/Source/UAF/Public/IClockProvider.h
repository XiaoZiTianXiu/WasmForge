// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"

namespace UE::UAF
{

// Implemented by a host that supplies the clock a UAF System runs on, such as UUAFComponent following its actor's time dilation.
// Bind with FSystemReference::BindClockToProvider. A System with no provider runs on the tick delta.
// TODO: Under Scene Graph, implement this from the owning entity's clock.
class IClockProvider
{
public:
	virtual ~IClockProvider() = default;

	// Called on a worker thread once per frame, by the System's first event. Returns the host's clock delta.
	// @param    InTickDeltaTime    The event's tick delta, which already includes world time dilation
	virtual float GetClockDeltaTime(float InTickDeltaTime) const = 0;
};

}
