// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Rundown/AvaRundownEditorMacroCommands.h"

#include "UObject/Class.h"

FName FAvaRundownEditorMacroCommands::GetCommandName(EAvaRundownEditorMacroCommand InCommand)
{
	return StaticEnum<EAvaRundownEditorMacroCommand>()->GetNameByValue(static_cast<int64>(InCommand));
}

FName FAvaRundownEditorMacroCommands::GetShortCommandName(EAvaRundownEditorMacroCommand InCommand)
{
	return FName(StaticEnum<EAvaRundownEditorMacroCommand>()->GetNameStringByValue(static_cast<int64>(InCommand)));
}