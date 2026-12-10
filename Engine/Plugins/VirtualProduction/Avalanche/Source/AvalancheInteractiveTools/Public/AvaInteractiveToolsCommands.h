// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Framework/Commands/Commands.h"

class FAvaInteractiveToolsCommands : public TCommands<FAvaInteractiveToolsCommands>
{
public:
	static AVALANCHEINTERACTIVETOOLS_API const FAvaInteractiveToolsCommands* GetExternal();

	FAvaInteractiveToolsCommands();

	//~ Begin TCommands
	virtual void RegisterCommands() override;
	//~ End TCommands

	void RegisterEdModeCommands();
	void RegisterCategoryCommands();
	void RegisterActorCommands();

	// Ed Mode
	TSharedPtr<FUICommandInfo> CancelActiveTool;
	TSharedPtr<FUICommandInfo> ToggleViewportToolbar;
	TSharedPtr<FUICommandInfo> OpenViewportToolbarSettings;

	// Categories
	TSharedPtr<FUICommandInfo> Category_2D;
	TSharedPtr<FUICommandInfo> Category_3D;
	TSharedPtr<FUICommandInfo> Category_Actor;
	TSharedPtr<FUICommandInfo> Category_Cloner;
	TSharedPtr<FUICommandInfo> Category_Effector;

	TSharedPtr<FUICommandInfo> Tool_Actor_Null;
	TSharedPtr<FUICommandInfo> Tool_Actor_Spline;
};
