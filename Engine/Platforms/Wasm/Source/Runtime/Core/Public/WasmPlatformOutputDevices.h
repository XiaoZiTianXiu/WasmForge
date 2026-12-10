// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "GenericPlatform/GenericPlatformOutputDevices.h"

class FOutputDevice;
class FOutputDeviceError;

struct FWasmOutputDevices : public FGenericPlatformOutputDevices
{
	/**
	 * The generic devices, plus the console route -stdout gives on desktop: with -stdout and engine stdio allowed, in a run
	 * that is not a commandlet (a commandlet gets the engine loop's own FOutputDeviceStdOutput), a device that prints what
	 * FOutputDeviceStdOutput prints to the browser console.
	 */
	static CORE_API void SetupOutputDevices();

	static CORE_API FOutputDeviceError* GetError();

	/**
	 * The generic log file name, made absolute. With Saved on OPFS another instance of the page can hold that file (OPFS
	 * allows one writer per file): the old instance of a reload, for a moment, or a second tab of the same site. The
	 * first call waits for a reload's old instance (until about 2.5 s after the page's navigation), then picks
	 * <Project>_2.log (_3, ...) instead, and says so in one Display line.
	 */
	static CORE_API FString GetAbsoluteLogFilename();
};

typedef FWasmOutputDevices FPlatformOutputDevices;
