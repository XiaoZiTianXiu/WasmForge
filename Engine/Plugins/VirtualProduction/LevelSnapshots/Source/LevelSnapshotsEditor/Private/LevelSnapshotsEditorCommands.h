// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Framework/Commands/Commands.h"
#include "Styling/AppStyle.h"


class FLevelSnapshotsEditorCommands
	: public TCommands<FLevelSnapshotsEditorCommands>
{
public:
	FLevelSnapshotsEditorCommands()
		: TCommands<FLevelSnapshotsEditorCommands>(TEXT("LevelSnapshotsEditor"),
			NSLOCTEXT("Contexts", "LevelSnapshotsEditor", "Level Snapshots Editor"), NAME_None, FAppStyle::GetAppStyleSetName())
	{ }

	virtual void RegisterCommands() override;

	TSharedPtr<FUICommandInfo> Apply;
	TSharedPtr<FUICommandInfo> UpdateResults;
	
	TSharedPtr<FUICommandInfo> UseCreationFormToggle;
	TSharedPtr<FUICommandInfo> OpenLevelSnapshotsEditorToolbarButton;
	TSharedPtr<FUICommandInfo> LevelSnapshotsSettings;
};
