// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WorkspaceEditorCommands.h"

#include "Framework/Commands/Commands.h"
#include "Framework/Commands/InputChord.h"
#include "Framework/Commands/UICommandInfo.h"
#include "Styling/AppStyle.h"

#define LOCTEXT_NAMESPACE "WorkspaceEditorCommands"

namespace UE::Workspace
{
	FWorkspaceAssetEditorCommands::FWorkspaceAssetEditorCommands()
		: TCommands<FWorkspaceAssetEditorCommands>(
				"WorkspaceAssetEditor",
				NSLOCTEXT("Contexts", "WorkspaceAssetEditor", "Workspace Editor"),
				NAME_None,
				FAppStyle::GetAppStyleSetName()
			)
	{
	}

	void FWorkspaceAssetEditorCommands::RegisterCommands()
	{
		UI_COMMAND(NavigateBackward, "Navigate Backward", "Moves backwards to previous location",
			EUserInterfaceActionType::Button, FInputChord(EKeys::ThumbMouseButton), FInputChord(EKeys::Left, EModifierKey::Alt));
		UI_COMMAND(NavigateForward, "Navigate Forward", "Moves forwards to previous location",
			EUserInterfaceActionType::Button, FInputChord(EKeys::ThumbMouseButton2), FInputChord(EKeys::Right, EModifierKey::Alt));
		UI_COMMAND(SaveAssetEntries, "Save Assets", "Saves all loaded and modified assets in the workspace", EUserInterfaceActionType::Button, FInputChord());
		UI_COMMAND(Open, "Open", "Open items", EUserInterfaceActionType::Button, FInputChord(EKeys::Enter))
	}

	FWorkspaceOutlinerCommands::FWorkspaceOutlinerCommands()
		: TCommands<FWorkspaceOutlinerCommands>(
				"WorkspaceOutliner",
				NSLOCTEXT("Contexts", "WorkspaceOutliner", "Workspace Outliner"),
				NAME_None,
				FAppStyle::GetAppStyleSetName()
			)
	{
	}

	void FWorkspaceOutlinerCommands::RegisterCommands()
	{
		UI_COMMAND(ExpandAll, "Expand All", "Expands every entry in the outliner.", EUserInterfaceActionType::Button, FInputChord(EModifierKey::Control | EModifierKey::Shift, EKeys::X));
		UI_COMMAND(CollapseAll, "Collapse All", "Collapses every entry in the outliner.", EUserInterfaceActionType::Button, FInputChord(EModifierKey::Control | EModifierKey::Shift, EKeys::C));
		UI_COMMAND(CollapseAllExceptSelected, "Collapse All Except Selected", "Collapses every entry except the ancestor path leading to the current selection.", EUserInterfaceActionType::Button, FInputChord(EModifierKey::Control | EModifierKey::Shift, EKeys::E));
	}

}  // namespace UE::Workspace

#undef LOCTEXT_NAMESPACE

