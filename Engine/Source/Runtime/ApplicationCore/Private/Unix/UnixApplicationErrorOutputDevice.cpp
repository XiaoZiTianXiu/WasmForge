// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Unix/UnixApplicationErrorOutputDevice.h"
#include "HAL/PlatformApplicationMisc.h"
#include "Misc/App.h"

void FUnixApplicationErrorOutputDevice::HandleErrorRestoreUI()
{
	// do not copy if graphics have not been initialized or if we're on the wrong thread
	if (FApp::CanEverRender() && IsInGameThread())
	{
		FPlatformApplicationMisc::ClipboardCopy(GErrorHist);
	}
}
