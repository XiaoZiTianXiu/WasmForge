// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SKMMorphTargetEditingToolsCommands.h"
#include "SKMMorphTargetEditingToolsStyle.h"

#define LOCTEXT_NAMESPACE "SkeletalMeshMorphTargetEditingToolsCommands"



FSkeletalMeshMorphTargetEditingToolsCommands::FSkeletalMeshMorphTargetEditingToolsCommands()
	: TCommands<FSkeletalMeshMorphTargetEditingToolsCommands>(
		"SkeletalMeshMorphTargetEditingToolsCommands", // Context name for fast lookup
		NSLOCTEXT("Contexts", "SkeletalMeshMorphTargetEditingToolsCommands", "Skeletal Mesh Morph Target Editing Tools"), // Localized context name for displaying
		NAME_None, // Parent
		FSkeletalMeshMorphTargetEditingToolsStyle::Get().GetStyleSetName() // Icon Style Set
		)
{
}

void FSkeletalMeshMorphTargetEditingToolsCommands::RegisterCommands()
{
	UI_COMMAND(BeginMorphTargetTool, "Morph", "Edit Morph Targets", EUserInterfaceActionType::ToggleButton, FInputChord());
	
	UI_COMMAND(BeginMorphTargetSculptTool, "Sculpt Morph Target", "To use this tool, select a Morph Target for editing from the morph target tab using the radio button", EUserInterfaceActionType::ToggleButton, FInputChord());
	UI_COMMAND(BeginMorphTargetMaskTool, "Mask Morph Target", "To use this tool, select a Morph Target for editing from the morph target tab using the radio button", EUserInterfaceActionType::ToggleButton, FInputChord());
}

#undef LOCTEXT_NAMESPACE

