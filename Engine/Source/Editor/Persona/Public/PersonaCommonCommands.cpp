// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PersonaCommonCommands.h"

#include "Framework/Commands/InputChord.h"
#include "Framework/Commands/UICommandInfo.h"
#include "InputCoreTypes.h"

#define LOCTEXT_NAMESPACE "PersonaCommonCommands"

void FPersonaCommonCommands::RegisterCommands()
{
	UI_COMMAND(TogglePlay, "Play/Pause", "Play or pause the current animation", EUserInterfaceActionType::ToggleButton, FInputChord(EKeys::SpaceBar));
}

const FPersonaCommonCommands& FPersonaCommonCommands::Get()
{
	return TCommands<FPersonaCommonCommands>::Get();
}

#undef LOCTEXT_NAMESPACE
