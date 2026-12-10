// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AssetTypeActions_Base.h"
#include "Templates/SharedPointer.h"
#include "Framework/Commands/Commands.h"

class FGroomEditorCommands : public TCommands<FGroomEditorCommands>
{
public:

	FGroomEditorCommands();

	TSharedPtr<FUICommandInfo> BeginHairPlaceTool;
	
	TSharedPtr<FUICommandInfo> ResetSimulation;	
	TSharedPtr<FUICommandInfo> PauseSimulation;
	TSharedPtr<FUICommandInfo> PlaySimulation;

	TSharedPtr<FUICommandInfo> PlayAnimation;
	TSharedPtr<FUICommandInfo> StopAnimation;

	TSharedPtr<FUICommandInfo> Simulate;

	virtual void RegisterCommands() override;
};


class FGroomViewportLODCommands : public TCommands<FGroomViewportLODCommands>
{
public:
	FGroomViewportLODCommands();

	TSharedPtr< FUICommandInfo > LODAuto;
	TSharedPtr< FUICommandInfo > LOD0;

	virtual void RegisterCommands() override;
};
