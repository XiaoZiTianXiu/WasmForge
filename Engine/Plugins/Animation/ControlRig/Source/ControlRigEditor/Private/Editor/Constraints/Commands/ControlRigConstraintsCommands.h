// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Framework/Commands/Commands.h"

class FControlRigConstraintsCommands : public TCommands<FControlRigConstraintsCommands>
{
public:

	FControlRigConstraintsCommands();

	//~ Begin TCommands Interface
	virtual void RegisterCommands() override;
	//~ End TCommands Interface

	/** Exchanges the constraint's parent with its (last) child. */
	TSharedPtr<FUICommandInfo> SwapChildrenAndParent;

	/** Sets the constraint's children to the current viewport selection. */
	TSharedPtr<FUICommandInfo> PickChildrenFromSelection;
	/** Sets the constraint's parent to the current viewport selection. */
	TSharedPtr<FUICommandInfo> PickParentFromSelection;

	/** Creates the constraint from the configured parent and children. */
	TSharedPtr<FUICommandInfo> CreateConstraint;

	/** Bakes the selected constraints into keys using the bake settings. */
	TSharedPtr<FUICommandInfo> Bake;

	/** Toggles the selection auto mode between None and Cycle. */
	TSharedPtr<FUICommandInfo> ToggleCycle;

	/** Toggles the in-viewport constraint visualization on and off. */
	TSharedPtr<FUICommandInfo> ToggleConstraintsVisualization;
};
