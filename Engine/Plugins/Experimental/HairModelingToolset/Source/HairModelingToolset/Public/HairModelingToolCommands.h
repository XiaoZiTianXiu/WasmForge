// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Framework/Commands/Commands.h"

/**
 * TInteractiveToolCommands implementation for this module that provides standard Editor hotkey support
 */
class HAIRMODELINGTOOLSET_API FHairModelingToolCommands : public TCommands<FHairModelingToolCommands>
{
public:
	FHairModelingToolCommands();

	TSharedPtr<FUICommandInfo> HairToolsTabButton;

	TSharedPtr<FUICommandInfo> BeginGroomToMeshTool;
	TSharedPtr<FUICommandInfo> BeginGenerateLODMeshesTool;
	TSharedPtr<FUICommandInfo> BeginGroomCardsEditorTool;

	/**
	 * Initialize commands
	 */
	virtual void RegisterCommands() override;
};
