// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Debugger/AvaTransitionDebugDefinitions.h"
#include "Framework/Commands/Commands.h"

class FAvaTransitionEditorCommands : public TCommands<FAvaTransitionEditorCommands>
{
public:
	FAvaTransitionEditorCommands();

	//~ Begin TCommands
	virtual void RegisterCommands() override;
	//~ End TCommands

	TSharedPtr<FUICommandInfo> AddComment;
	TSharedPtr<FUICommandInfo> RemoveComment;

	TSharedPtr<FUICommandInfo> AddSiblingState;
	TSharedPtr<FUICommandInfo> AddChildState;
	TSharedPtr<FUICommandInfo> EnableStates;

	TSharedPtr<FUICommandInfo> ImportTransitionTree;
	TSharedPtr<FUICommandInfo> ExportTransitionTree;

	TSharedPtr<FUICommandInfo> Compile;
	TSharedPtr<FUICommandInfo> SaveOnCompile_Never;
	TSharedPtr<FUICommandInfo> SaveOnCompile_SuccessOnly;
	TSharedPtr<FUICommandInfo> SaveOnCompile_Always;

#if UE_AVA_WITH_TRANSITION_DEBUG
	TSharedPtr<FUICommandInfo> ToggleDebug;
#endif
};
