// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CompositeEditorCommands.h"

#include "Framework/Commands/Commands.h"

#define LOCTEXT_NAMESPACE "FCompositeEditorCommands"

void FCompositeEditorCommands::RegisterCommands()
{
	UI_COMMAND(Enable, "Toggle Enable", "Toggle Enable State", EUserInterfaceActionType::Button, FInputChord(EModifierKey::None, EKeys::D));
	UI_COMMAND(RemoveActor, "Remove Actor", "Removes selected actor(s) from the list", EUserInterfaceActionType::Button, FInputChord(EModifierKey::None, EKeys::Delete));
}

#undef LOCTEXT_NAMESPACE
