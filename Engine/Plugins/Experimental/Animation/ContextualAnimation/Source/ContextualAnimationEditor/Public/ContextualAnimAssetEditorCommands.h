// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Framework/Commands/Commands.h"
#include "Styling/AppStyle.h"

class FContextualAnimAssetEditorCommands : public TCommands<FContextualAnimAssetEditorCommands>
{
public:
	FContextualAnimAssetEditorCommands()
		: TCommands<FContextualAnimAssetEditorCommands>(TEXT("ContextualAnimAssetEditor"), NSLOCTEXT("Contexts", "ContextualAnim", "Contextual Anim"), NAME_None, FAppStyle::GetAppStyleSetName())
	{
	}

	virtual void RegisterCommands() override;

public:

	TSharedPtr<FUICommandInfo> ResetPreviewScene;

	TSharedPtr<FUICommandInfo> NewAnimSet;

	TSharedPtr<FUICommandInfo> ShowIKTargetsDrawSelected;
	TSharedPtr<FUICommandInfo> ShowIKTargetsDrawAll;
	TSharedPtr<FUICommandInfo> ShowIKTargetsDrawNone;

	TSharedPtr<FUICommandInfo> ShowSelectionCriteriaActiveSet;
	TSharedPtr<FUICommandInfo> ShowSelectionCriteriaAllSets;
	TSharedPtr<FUICommandInfo> ShowSelectionCriteriaNone;

	TSharedPtr<FUICommandInfo> ShowEntryPosesActiveSet;
	TSharedPtr<FUICommandInfo> ShowEntryPosesAllSets;
	TSharedPtr<FUICommandInfo> ShowEntryPosesNone;

	TSharedPtr<FUICommandInfo> Simulate;
};
