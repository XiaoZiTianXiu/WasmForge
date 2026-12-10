// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "OutlinerCommands.h"

#define LOCTEXT_NAMESPACE "OutlinerCommands"

namespace UE::UAF::Editor
{
void FOutlinerCommands::RegisterCommands()
{
	UI_COMMAND(SaveAsset, "Save Asset", "Save the selected asset.", EUserInterfaceActionType::Button, FInputChord());

	UI_COMMAND(FindReferences, "Find References", "Open the Find panel and search the current asset for references to the selected variable.", EUserInterfaceActionType::Button, FInputChord());
	UI_COMMAND(ReplaceReferencesInProject, "In Project", "Replaces references to the selected items across assets in the project.", EUserInterfaceActionType::Button, FInputChord());
	UI_COMMAND(ReplaceReferencesInWorkspace, "In Workspace", "Replaces references to the selected items across assets in the current workspace.", EUserInterfaceActionType::Button, FInputChord());
	UI_COMMAND(ReplaceReferencesInAsset, "In Asset", "Replaces references to the selected items in the currently opened asset.", EUserInterfaceActionType::Button, FInputChord());

	UI_COMMAND(MakeEntryPublic, "Sets Entry to Public", "Sets Entry to be Public.", EUserInterfaceActionType::Button, FInputChord());
	UI_COMMAND(MakeEntryPrivate, "Sets Entry to Private", "Sets Entry to be Private.", EUserInterfaceActionType::Button, FInputChord());

	UI_COMMAND(OpenInNewTab, "Open in New Tab", "Opens the selected item in a new tab.", EUserInterfaceActionType::Button, FInputChord());
	
	UI_COMMAND(ExpandEntries, "Expand Entries", "Expands entries in the current selection.", EUserInterfaceActionType::Button, FInputChord());
	UI_COMMAND(CollapseEntries, "Collapse Entries", "Collapses entries in the current selection.", EUserInterfaceActionType::Button, FInputChord());

	UI_COMMAND(ExpandAllEntries, "Expand All", "Expands every entry in the outliner.", EUserInterfaceActionType::Button, FInputChord(EModifierKey::Control | EModifierKey::Shift, EKeys::X));
	UI_COMMAND(CollapseAllEntries, "Collapse All", "Collapses every entry in the outliner.", EUserInterfaceActionType::Button, FInputChord(EModifierKey::Control | EModifierKey::Shift, EKeys::C));
	UI_COMMAND(CollapseEntriesExceptSelected, "Collapse All Except Selected", "Collapses every entry except the ancestor path leading to the current selection.", EUserInterfaceActionType::Button, FInputChord(EModifierKey::Control | EModifierKey::Shift, EKeys::E));
}
}

#undef LOCTEXT_NAMESPACE
