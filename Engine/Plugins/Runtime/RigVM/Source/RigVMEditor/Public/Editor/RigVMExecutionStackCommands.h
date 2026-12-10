// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Framework/Commands/Commands.h"

class FRigVMExecutionStackCommands : public TCommands<FRigVMExecutionStackCommands>
{
public:
	FRigVMExecutionStackCommands() : TCommands<FRigVMExecutionStackCommands>
	(
		"RigVMExecutionStack",
		NSLOCTEXT("Contexts", "RigStack", "Execution Stack"),
		NAME_None, // "MainFrame" // @todo Fix this crash
		"RigVMEditorStyle" // Icon Style Set
	)
	{}
	
	/** Focuses on a selected operator's node */
	TSharedPtr< FUICommandInfo > FocusOnSelection;

	/** Looks for a specific instruction by index and brings it into focus */
	TSharedPtr< FUICommandInfo > GoToInstruction;

	/** Selects the target instruction(s) of an instruction */
	TSharedPtr< FUICommandInfo > SelectTargetInstructions;

	/** Sets or unsets the preview here early exit instruction */
	TSharedPtr< FUICommandInfo > ToggleEarlyExitInstruction;

	/** Steps to the next early exist instruction */
	TSharedPtr< FUICommandInfo > StepEarlyExitInstruction;

	/**
	 * Initialize commands
	 */
	RIGVMEDITOR_API virtual void RegisterCommands() override;
};
