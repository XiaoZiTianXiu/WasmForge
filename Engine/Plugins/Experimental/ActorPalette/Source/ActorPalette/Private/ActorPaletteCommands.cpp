// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ActorPaletteCommands.h"

#define LOCTEXT_NAMESPACE "ActorPalette"

void FActorPaletteCommands::RegisterCommands()
{
	UI_COMMAND(ToggleGameView, "Game View", "Toggles game view.  Game view shows the scene as it appears in game", EUserInterfaceActionType::ToggleButton, FInputChord(EKeys::G));
	UI_COMMAND(ResetCameraView, "Reset Camera", "Resets the camera view", EUserInterfaceActionType::Button, FInputChord());
}

#undef LOCTEXT_NAMESPACE
