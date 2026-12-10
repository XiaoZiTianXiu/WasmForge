// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SceneStateBlueprintEditorCommands.h"
#include "SceneStateBlueprintEditorStyle.h"

#define LOCTEXT_NAMESPACE "SceneStateBlueprintEditorCommands"

namespace UE::SceneState::Editor
{

FBlueprintEditorCommands::FBlueprintEditorCommands()
	: TCommands(TEXT("SceneStateBlueprintEditor")
	, LOCTEXT("SceneStateBlueprintEditor", "Scene State Blueprint Editor")
	, NAME_None
	, FBlueprintEditorStyle::Get().GetStyleSetName())
{
}

void FBlueprintEditorCommands::RegisterCommands()
{
	UI_COMMAND(AddStateMachine
		, "Add State Machine"
		, "Adds a new state machine graph"
		, EUserInterfaceActionType::Button
		, FInputChord());

	UI_COMMAND(DebugRunSelection
		, "Run Selection"
		, "Runs the selected element (state, task) in standalone"
		, EUserInterfaceActionType::Button
		, FInputChord());

	UI_COMMAND(DebugPushEvent
		, "Push Events"
		, "Pushes the debug events to the currently debugged object"
		, EUserInterfaceActionType::Button
		, FInputChord());
}

} // UE::SceneState::Editor

#undef LOCTEXT_NAMESPACE
