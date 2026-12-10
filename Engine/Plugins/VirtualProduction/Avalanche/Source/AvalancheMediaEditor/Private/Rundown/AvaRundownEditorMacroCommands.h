// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AvaRundownEditorMacroCommands.generated.h"

/** Available macro commands for Ava rundown editor. */
UENUM()
enum class EAvaRundownEditorMacroCommand : uint8
{
	None,
	// Playback commands
	LoadPage,
	UnloadPage,
	TakeIn,
	TakeOut,
	ForceTakeOut,
	TakeNext,
	Continue,
	PreviewIn,
	PreviewOut,
	ForcePreviewOut,
	PreviewNext,
	ContinuePreview,
	TakeToProgram,
	StopPageTransition,
	StartChannel,
	StopChannel,
	PreviewFrame
};

struct FAvaRundownEditorMacroCommands
{
	static FName GetCommandName(EAvaRundownEditorMacroCommand InCommand);
	static FName GetShortCommandName(EAvaRundownEditorMacroCommand InCommand);
};
