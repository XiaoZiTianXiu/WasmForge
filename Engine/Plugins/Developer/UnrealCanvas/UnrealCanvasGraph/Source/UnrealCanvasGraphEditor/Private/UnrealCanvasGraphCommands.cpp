// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasGraphCommands.h"

#include "Styling/AppStyle.h"

#define LOCTEXT_NAMESPACE "UnrealCanvasGraphCommands"

FUnrealCanvasGraphCommands::FUnrealCanvasGraphCommands()
	: TCommands<FUnrealCanvasGraphCommands>(
		TEXT("UnrealCanvasGraph"),
		LOCTEXT("UnrealCanvasGraphCommandsContext", "Unreal Canvas Graph"),
		NAME_None,
		FAppStyle::GetAppStyleSetName())
{
}

void FUnrealCanvasGraphCommands::RegisterCommands()
{
	UI_COMMAND(FrameSelection, "Frame Selection", "Frame the selected nodes, or the whole graph when nothing is selected",
		EUserInterfaceActionType::Button, FInputChord(EKeys::F));
	UI_COMMAND(FrameAll, "Frame All", "Frame the whole graph",
		EUserInterfaceActionType::Button, FInputChord(EKeys::Home));
	UI_COMMAND(ToggleMaximize, "Maximize", "Maximize the selected node's result, or restore it",
		EUserInterfaceActionType::Button, FInputChord(EKeys::SpaceBar));

	// Unmodified W, as the web has it. Safe on this surface for the same reason Space is: the graph
	// holds no text entry -- prompts are edited in the details panel, which is a different focus path --
	// and the one place a bare letter would be wrong is the node search box, which is its own popup.
	UI_COMMAND(CompareSelection, "Compare", "Compare the two selected nodes' results",
		EUserInterfaceActionType::Button, FInputChord(EKeys::W));

	// Ctrl+Enter is the web's own run chord, but there it is bound INSIDE a param editor (flush the
	// pending write, then execute -- see `pendingNodeWrites.ts`); the canvas surface itself has no run
	// key at all, because every runnable node carries a visible Run button. Slate keeps the button and
	// promotes the chord to the surface, which costs nothing and is the difference between a run being
	// drivable from the keyboard and only being drivable by hitting a 40px target.
	UI_COMMAND(RunSelection, "Run", "Run the selected node",
		EUserInterfaceActionType::Button, FInputChord(EModifierKey::Control, EKeys::Enter));
	UI_COMMAND(CancelSelection, "Stop", "Stop the selected node's run",
		EUserInterfaceActionType::Button, FInputChord(EModifierKey::Control | EModifierKey::Shift, EKeys::Enter));
}

#undef LOCTEXT_NAMESPACE
