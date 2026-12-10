// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AvaDataLinkEditorCommands.h"
#include "Styling/AppStyle.h"

#define LOCTEXT_NAMESPACE "AvaDataLinkEditorCommands"

namespace UE::AvaDataLink
{

FEditorCommands::FEditorCommands()
	: TCommands(TEXT("AvaDataLinkEditor")
	, LOCTEXT("AvaDataLinkEditor", "Motion Design Data Link Editor")
	, NAME_None
	, FAppStyle::GetAppStyleSetName())
{
}

void FEditorCommands::RegisterCommands()
{
	FUICommandInfo::MakeCommandInfo(SharedThis(this)
		, DataLinkActorTool
		, TEXT("DataLinkActorTool")
		, LOCTEXT("DataLinkActorTool", "Data Link Actor")
		, LOCTEXT("DataLinkActorTool_ToolTip", "Create a Motion Design Data Link Actor")
		, FSlateIcon(FAppStyle::GetAppStyleSetName(), "ClassIcon.Actor")
		, EUserInterfaceActionType::ToggleButton
		, FInputChord()
	);
}

} // UE::AvaDataLink

#undef LOCTEXT_NAMESPACE
