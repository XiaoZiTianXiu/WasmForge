// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SequencerPlaylistsCommands.h"


#define LOCTEXT_NAMESPACE "SequencerPlaylists"

void FSequencerPlaylistsCommands::RegisterCommands()
{
	UI_COMMAND(OpenPluginWindow, "Sequencer Playlists", "Bring up Sequencer Playlists window", EUserInterfaceActionType::Button, FInputChord());
}

#undef LOCTEXT_NAMESPACE
