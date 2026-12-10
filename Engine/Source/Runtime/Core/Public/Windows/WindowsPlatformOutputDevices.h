// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "GenericPlatform/GenericPlatformOutputDevices.h"

class FOutputDevice;
class FOutputDeviceConsole;
class FOutputDeviceError;
class FFeedbackContext;

struct FWindowsPlatformOutputDevices
	: public FGenericPlatformOutputDevices
{
	static CORE_API FOutputDevice*			GetEventLog();
	static CORE_API FOutputDeviceError*      GetError();
};


typedef FWindowsPlatformOutputDevices FPlatformOutputDevices;
