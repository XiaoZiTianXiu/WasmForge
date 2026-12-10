// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Framework/Commands/Commands.h"

class FModularRigEventQueueCommands : public TCommands<FModularRigEventQueueCommands>
{
public:
	FModularRigEventQueueCommands() : TCommands<FModularRigEventQueueCommands>
	(
		"FModularRigEventQueue",
		NSLOCTEXT("Contexts", "ModularRig", "Event Queue"),
		NAME_None, // "MainFrame" // @todo Fix this crash
		"ControlRigEditorStyle" // Icon Style Set
	)
	{}
	
	/** Focuses on a selected event's module */
	TSharedPtr< FUICommandInfo > FocusOnSelection;

	/**
	 * Initialize commands
	 */
	CONTROLRIGEDITOR_API virtual void RegisterCommands() override;
};
