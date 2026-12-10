// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuCOE/CustomizableObjectEditorNodeContextCommands.h"


#define LOCTEXT_NAMESPACE "CustomizableObjectEditorNodeContextCommands"

void FCustomizableObjectEditorNodeContextCommands::RegisterCommands()
{
	FKey CommentSpawnKey = FKey(TEXT("C"));
	UI_COMMAND(CreateComment, "Create a Comment node", "Create a Comment node", EUserInterfaceActionType::Button, FInputChord(CommentSpawnKey));
}
#undef LOCTEXT_NAMESPACE
