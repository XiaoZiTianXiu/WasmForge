// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Framework/Commands/Commands.h"

class FWorldBookmarkCommands : public TCommands<FWorldBookmarkCommands>
{
public:
	FWorldBookmarkCommands();

	// Context Menu
	TSharedPtr<FUICommandInfo> LoadBookmark;
	TSharedPtr<FUICommandInfo> UpdateBookmark;
	TSharedPtr<FUICommandInfo> AddToFavorite;
	TSharedPtr<FUICommandInfo> RemoveFromFavorite;
	TSharedPtr<FUICommandInfo> PlayFromLocation;
	TSharedPtr<FUICommandInfo> MoveCameraToLocation;
	TSharedPtr<FUICommandInfo> MoveBookmarkToNewFolder;
	TSharedPtr<FUICommandInfo> CreateBookmarkInFolder;
	
	/**
	 * Initialize commands
	 */
	virtual void RegisterCommands() override;
};