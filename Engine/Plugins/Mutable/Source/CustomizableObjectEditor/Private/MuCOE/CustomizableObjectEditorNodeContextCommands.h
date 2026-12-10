// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Framework/Commands/Commands.h"
#include "Styling/AppStyle.h"

class FUICommandInfo;

/**
* Class containing commands for viewport menu actions
*/
class FCustomizableObjectEditorNodeContextCommands : public TCommands<FCustomizableObjectEditorNodeContextCommands>
{
public:
	FCustomizableObjectEditorNodeContextCommands()
		: TCommands<FCustomizableObjectEditorNodeContextCommands>
		(
			TEXT("CustomizableObjectEditorNodeContext"), // Context name for fast lookup
			NSLOCTEXT("Contexts", "CustomizableObjectEditorNodeContext", "CustomizableObject Editor Node Context"), // Localized context name for displaying
			NAME_None, // Parent context name.  
			FAppStyle::GetAppStyleSetName() // Icon Style Set
			)
	{
	}

	/** Create comment*/
	TSharedPtr<FUICommandInfo> CreateComment;

public:
	/** Registers our commands with the binding system */
	virtual void RegisterCommands() override;
};


