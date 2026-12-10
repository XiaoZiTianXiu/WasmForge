// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_EDITOR

#include "PixWinPluginCommands.h"

#define LOCTEXT_NAMESPACE "PixWinPlugin"

void FPixWinPluginCommands::RegisterCommands()
{
	UI_COMMAND(CaptureFrame, "Capture Frame", "Captures the next frame and launches the PIX UI if not attached (Alt+F12)", EUserInterfaceActionType::Button, FInputChord(EKeys::F12, EModifierKey::Alt));
}

#undef LOCTEXT_NAMESPACE

#endif //WITH_EDITOR
