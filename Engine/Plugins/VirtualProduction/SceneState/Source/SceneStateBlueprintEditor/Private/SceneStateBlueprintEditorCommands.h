// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Framework/Commands/Commands.h"

namespace UE::SceneState::Editor
{

class FBlueprintEditorCommands : public TCommands<FBlueprintEditorCommands>
{
public:
	FBlueprintEditorCommands();

	//~ Begin TCommands
	virtual void RegisterCommands() override;
	//~ End TCommands

	TSharedPtr<FUICommandInfo> AddStateMachine;

	TSharedPtr<FUICommandInfo> DebugPushEvent;
	TSharedPtr<FUICommandInfo> DebugRunSelection;
};

} // UE::SceneState::Editor
