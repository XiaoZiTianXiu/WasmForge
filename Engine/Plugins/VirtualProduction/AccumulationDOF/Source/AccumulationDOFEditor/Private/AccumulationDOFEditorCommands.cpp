// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AccumulationDOFEditorCommands.h"

#define LOCTEXT_NAMESPACE "AccumulationDOFEditor"

void FAccumulationDOFEditorCommands::RegisterCommands()
{
	UI_COMMAND(
		ToggleAccumulate,
		"Toggle Accumulate",
		"Toggle accumulation depth of field preview in the active viewport",
		EUserInterfaceActionType::ToggleButton,
		FInputChord(EModifierKey::Alt, EKeys::D)
	);
}

#undef LOCTEXT_NAMESPACE
