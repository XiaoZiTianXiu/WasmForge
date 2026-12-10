// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SVGImporterEditorCommands.h"
#include "ISVGImporterEditorModule.h"

#define LOCTEXT_NAMESPACE "AvaSVGEditorCommands"

const FSVGImporterEditorCommands& FSVGImporterEditorCommands::GetExternal()
{
	if (!IsRegistered())
	{
		Register();
	}

	return Get();
}

const FSVGImporterEditorCommands& FSVGImporterEditorCommands::GetInternal()
{
	return Get();
}

FSVGImporterEditorCommands::FSVGImporterEditorCommands()
	: TCommands<FSVGImporterEditorCommands>(
		TEXT("SVGImporterEditor")
		, LOCTEXT("SVGImporterEditor", "SVG Importer Editor")
		, NAME_None
		, ISVGImporterEditorModule::Get().GetStyleName()
	)
{
}

void FSVGImporterEditorCommands::RegisterCommands()
{
	UI_COMMAND(SpawnSVGActor
		, "SVG Actor"
		, "Create a new SVG Actor in the viewport."
		, EUserInterfaceActionType::ToggleButton
		, FInputChord());
}

#undef LOCTEXT_NAMESPACE
