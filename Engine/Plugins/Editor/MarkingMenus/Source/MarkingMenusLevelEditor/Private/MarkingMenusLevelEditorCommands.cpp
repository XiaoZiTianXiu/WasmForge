// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MarkingMenusLevelEditorCommands.h"

#include "Framework/Commands/InputChord.h"
#include "InputCoreTypes.h"
#include "Internationalization/Internationalization.h"
#include "Styling/AppStyle.h"
#include "UObject/NameTypes.h"

#define LOCTEXT_NAMESPACE "MarkingMenusLevelEditorCommands"

FMarkingMenusLevelEditorCommands::FMarkingMenusLevelEditorCommands()
	// No parent context: one related to EditorViewport would make Space conflict with CycleTransformGizmos in Keyboard Shortcuts and at startup. The overlap is intended (hold opens the menu; tap passes through).
	: TCommands<FMarkingMenusLevelEditorCommands>("MarkingMenusLevelEditor", LOCTEXT("MarkingMenusLevelEditorContext", "Marking Menus - Level Viewport"), NAME_None, FAppStyle::GetAppStyleSetName())
{
}

void FMarkingMenusLevelEditorCommands::RegisterCommands()
{
	UI_COMMAND(Navigation, "Viewport Marking Menus", "Hold to open the Cameras marking menu over a level viewport, or hold it and press the right mouse button for the Animation marking menu. A quick tap performs the key's normal action.", EUserInterfaceActionType::Button, FInputChord(EKeys::SpaceBar));
}

#undef LOCTEXT_NAMESPACE
