// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AvaMaskEditorCommands.h"

#define LOCTEXT_NAMESPACE "AvalancheMaskEditor"

void FAvaMaskEditorCommands::RegisterCommands()
{
	UI_COMMAND(
		ShowVisualizeMasks,
		"ShowVisualizeMasks",
		"Visualize Masks",
		EUserInterfaceActionType::Button,
		FInputChord());
	
	UI_COMMAND(
		ToggleMaskMode,
		"ToggleMaskMode",
		"Toggle Mask Mode",
		EUserInterfaceActionType::ToggleButton,
		FInputChord());

	UI_COMMAND(
		ToggleShowAllMasks,
		"ToggleShowAllMasks",
		"Show all Mask objects",
		EUserInterfaceActionType::ToggleButton,
		FInputChord());

	UI_COMMAND(
    	ToggleIsolateMask,
    	"Toggle Isolate Mask",
    	"Isolate selected mask",
    	EUserInterfaceActionType::ToggleButton,
    	FInputChord());
    		
	UI_COMMAND(
		ToggleEnableMask,
		"ToggleEnableMask",
		"Toggle masks on/off",
		EUserInterfaceActionType::ToggleButton,
		FInputChord());
}

#undef LOCTEXT_NAMESPACE
