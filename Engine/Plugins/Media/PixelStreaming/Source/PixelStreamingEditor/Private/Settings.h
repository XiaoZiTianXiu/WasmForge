// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "HAL/IConsoleManager.h"
#include "Misc/CommandLine.h"

namespace UE::EditorPixelStreaming::Settings
{
    extern void InitialiseSettings();

	// Begin Editor CVars
	extern TAutoConsoleVariable<bool> CVarEditorPixelStreamingStartOnLaunch;
	extern TAutoConsoleVariable<bool> CVarEditorPixelStreamingUseRemoteSignallingServer;
    extern TAutoConsoleVariable<FString> CVarEditorPixelStreamingSource;
    // End Editor CVars
}