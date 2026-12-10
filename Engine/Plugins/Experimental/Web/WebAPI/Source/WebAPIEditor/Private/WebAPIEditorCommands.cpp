// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WebAPIEditorCommands.h"

#define LOCTEXT_NAMESPACE "WebAPIEditorCommands"

void FWebAPIEditorCommands::RegisterCommands()
{
	UI_COMMAND(Generate, "Generate", "Generate files for the current Web API", EUserInterfaceActionType::Button, FInputChord());
}

#undef LOCTEXT_NAMESPACE
