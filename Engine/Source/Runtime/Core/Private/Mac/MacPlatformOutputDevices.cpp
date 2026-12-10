// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Mac/MacPlatformOutputDevices.h"
#include "Mac/MacErrorOutputDevice.h"

class FOutputDevice* FMacPlatformOutputDevices::GetEventLog()
{
	return NULL;
}

FOutputDeviceError* FMacPlatformOutputDevices::GetError()
{
	static FMacErrorOutputDevice Singleton;
	return &Singleton;
}

