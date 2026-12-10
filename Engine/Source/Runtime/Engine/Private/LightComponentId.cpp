// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LightComponentId.h"
#include "HAL/ThreadSafeCounter.h"
#include "AutoRTFM.h"

FThreadSafeCounter FLightComponentId::NextLightId = 0;

FLightComponentId FLightComponentId::GetNextId()
{
	return FLightComponentId{ AutoRTFM::Open([]() -> uint32 { return NextLightId.Increment(); }) };
}