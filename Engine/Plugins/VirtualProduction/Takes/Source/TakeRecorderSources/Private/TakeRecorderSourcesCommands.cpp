// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TakeRecorderSourcesCommands.h"
#include "Styling/AppStyle.h"

#define LOCTEXT_NAMESPACE "TakeRecorderSourcesCommands"

FTakeRecorderSourcesCommands::FTakeRecorderSourcesCommands()
	: TCommands<FTakeRecorderSourcesCommands>("TakeRecorderSources", LOCTEXT("Common", "Common"), NAME_None, FAppStyle::GetAppStyleSetName())
{
}

void FTakeRecorderSourcesCommands::RegisterCommands()
{
	UI_COMMAND(RecordSelectedActors, "Record Selected Actors", "Record selected actors", EUserInterfaceActionType::Button, FInputChord(EModifierKey::Alt, EKeys::R) );
}

#undef LOCTEXT_NAMESPACE
