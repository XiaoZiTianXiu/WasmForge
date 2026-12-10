// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Commands/Text3DEditorFontSelectorCommands.h"

#define LOCTEXT_NAMESPACE "Text3DEditorFontSelectorCommands"

FText3DEditorFontSelectorCommands::FText3DEditorFontSelectorCommands()
	: TCommands<FText3DEditorFontSelectorCommands>(UE_MODULE_NAME
	, LOCTEXT("FontSelectorCommandDesc", "Text3D Font Selector Commands")
	, NAME_None
	, FAppStyle::GetAppStyleSetName())
{
}

void FText3DEditorFontSelectorCommands::RegisterCommands()
{
	UI_COMMAND(ShowMonospacedFonts
		, "Monospaced"
		, "Filter monospaced fonts"
		, EUserInterfaceActionType::ToggleButton
		, FInputChord());

	UI_COMMAND(ShowBoldFonts
		, "Bold"
		, "Filter fonts with bold typefaces available"
		, EUserInterfaceActionType::ToggleButton
		, FInputChord());

	UI_COMMAND(ShowItalicFonts
		, "Italic"
		, "Filter fonts with italic typefaces available"
		, EUserInterfaceActionType::ToggleButton
		, FInputChord());
}

#undef LOCTEXT_NAMESPACE
