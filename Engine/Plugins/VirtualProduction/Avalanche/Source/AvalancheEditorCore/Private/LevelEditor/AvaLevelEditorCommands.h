// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Framework/Commands/Commands.h"

class FAvaLevelEditorCommands : public TCommands<FAvaLevelEditorCommands>
{
public:
	FAvaLevelEditorCommands();

	//~ Begin TCommands
	virtual void RegisterCommands() override;
	//~ End TCommands

	TSharedPtr<FUICommandInfo> CreateScene;

	TSharedPtr<FUICommandInfo> ActivateScene;

	TSharedPtr<FUICommandInfo> DeactivateScene;
};
