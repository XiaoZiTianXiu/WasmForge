// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_EDITOR

#include "XcodeGPUDebuggerPluginCommands.h"

#define LOCTEXT_NAMESPACE "XcodeGPUDebuggerPlugin"

void FXcodeGPUDebuggerPluginCommands::RegisterCommands()
{
	UI_COMMAND(CaptureFrame, "Capture Frame", "Captures the next frame and launches Xcode (Shift+E)", EUserInterfaceActionType::Button, FInputChord(EKeys::E, EModifierKey::Shift));
}

#undef LOCTEXT_NAMESPACE

#endif // WITH_EDITOR
