// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PerformanceCaptureCommands.h"

#define LOCTEXT_NAMESPACE "FPerformanceCaptureModule"

void FPerformanceCaptureCommands::RegisterCommands()
{
	UI_COMMAND(OpenPluginWindow, "Mocap Manager", "Open Mocap Manager", EUserInterfaceActionType::Button, FInputChord());
}

#undef LOCTEXT_NAMESPACE