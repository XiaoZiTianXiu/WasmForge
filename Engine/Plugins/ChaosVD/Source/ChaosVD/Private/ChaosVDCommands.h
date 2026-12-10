// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Framework/Commands/Commands.h"
#include "Templates/SharedPointer.h"

class FChaosVDCommands : public TCommands<FChaosVDCommands>
{
public:

	FChaosVDCommands();

	// TCommands<> interface
	virtual void RegisterCommands() override;

	// Viewport Commands
	TSharedPtr<FUICommandInfo> ToggleFollowSelectedObject;
	TSharedPtr<FUICommandInfo> OverridePlaybackFrameRate;
	TSharedPtr<FUICommandInfo> AllowTranslucentSelection;
	TSharedPtr<FUICommandInfo> DeselectAll;
    TSharedPtr<FUICommandInfo> HideSelected;
    TSharedPtr<FUICommandInfo> ShowAll;

	// Main Toolbar Commands
	TSharedPtr<FUICommandInfo> OpenFile;
	TSharedPtr<FUICommandInfo> BrowseLiveSessions;
	TSharedPtr<FUICommandInfo> DisconnectFromLiveSession;
	TSharedPtr<FUICommandInfo> CombineOpenFiles;
	TSharedPtr<FUICommandInfo> OpenSceneQueryBrowser;

	// Playback Controls commands
	TSharedPtr<FUICommandInfo> PlayPauseTrack;
	TSharedPtr<FUICommandInfo> StopTrack;
	TSharedPtr<FUICommandInfo> NextFrame;
	TSharedPtr<FUICommandInfo> PrevFrame;
	TSharedPtr<FUICommandInfo> NextStage;
	TSharedPtr<FUICommandInfo> PrevStage;
};