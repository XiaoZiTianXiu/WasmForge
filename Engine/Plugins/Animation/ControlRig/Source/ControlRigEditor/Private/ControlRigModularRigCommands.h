// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Framework/Commands/Commands.h"
#include "ControlRigEditorStyle.h"

class FControlRigModularRigCommands : public TCommands<FControlRigModularRigCommands>
{
public:
	FControlRigModularRigCommands() : TCommands<FControlRigModularRigCommands>
	(
		"ControlRigModularRigModel",
		NSLOCTEXT("Contexts", "ModularRigModel", "Modular Rig Modules"),
		NAME_None, // "MainFrame" // @todo Fix this crash
		FControlRigEditorStyle::Get().GetStyleSetName() // Icon Style Set
	)
	{}
	
	/** Add Module at root */
	TSharedPtr< FUICommandInfo > AddModuleItem;

	/** Rename Module */
	TSharedPtr< FUICommandInfo > RenameModuleItem;

	/** Delete Module */
	TSharedPtr< FUICommandInfo > DeleteModuleItem;

	/** Duplicate Module */
	TSharedPtr< FUICommandInfo > DuplicateModuleItem;

	/** Mirror Module */
	TSharedPtr< FUICommandInfo > MirrorModuleItem;

	/** Reresolve Module */
	TSharedPtr< FUICommandInfo > ReresolveModuleItem;

	/** Swap Module Class */
	TSharedPtr< FUICommandInfo > SwapModuleClassItem;

	/** Copy module settings */
	TSharedPtr< FUICommandInfo > CopyModuleSettings;

	/** Paste module settings */
	TSharedPtr< FUICommandInfo > PasteModuleSettings;

	/** Toggle visibility of secondary connectors */
	TSharedPtr< FUICommandInfo > ToggleShowSecondaryContectors;

	/** Toggle visibility of optional connectors */
	TSharedPtr< FUICommandInfo > ToggleShowOptionalContectors;

	/** Toggle visibility of unresolved connectors */
	TSharedPtr< FUICommandInfo > ToggleShowUnresolvedContectors;

	/** Toggle visibility of the nativized column */
	TSharedPtr< FUICommandInfo > ToggleShowNativizedColumn;

	/**
	 * Initialize commands
	 */
	virtual void RegisterCommands() override;
};
