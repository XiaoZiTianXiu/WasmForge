// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Framework/Commands/Commands.h"

class FPVEditorCommands : public TCommands<FPVEditorCommands>
{
public:
	FPVEditorCommands();

	// ~Begin TCommands<> interface
	virtual void RegisterCommands() override;
	// ~End TCommands<> interface

	//Editor Commands
	TSharedPtr<FUICommandInfo> Export;

	//Viewport Commands
	TSharedPtr<FUICommandInfo> ShowMannequin;
	TSharedPtr<FUICommandInfo> ShowScaleVisualization;
	TSharedPtr<FUICommandInfo> AutoFocusViewport;
	TSharedPtr<FUICommandInfo> ShowStats;
	TSharedPtr<FUICommandInfo> LockNodeInspection;
};