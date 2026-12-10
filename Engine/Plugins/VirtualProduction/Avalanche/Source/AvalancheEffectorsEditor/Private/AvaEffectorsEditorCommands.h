// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Framework/Commands/Commands.h"

class FAvaEffectorsEditorCommands : public TCommands<FAvaEffectorsEditorCommands>
{
public:
	FAvaEffectorsEditorCommands();

	//~ Begin TCommands
	virtual void RegisterCommands() override;
	//~ End TCommands

	TMap<FName, TSharedPtr<FUICommandInfo>> Tool_Actor_Cloners;
	TMap<FName, TSharedPtr<FUICommandInfo>> Tool_Actor_Effectors;
};
