// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Framework/Commands/Commands.h"
#include "Styling/AppStyle.h"

#define LOCTEXT_NAMESPACE "ProxyTableEditorCommands"
	
class FProxyTableEditorCommands : public TCommands<FProxyTableEditorCommands>
{
public:
	/** Constructor */
	FProxyTableEditorCommands() 
		: TCommands<FProxyTableEditorCommands>("ProxyTableEditor", NSLOCTEXT("Contexts", "ProxyTableEditor", "Proxy Table Editor"), NAME_None, FAppStyle::GetAppStyleSetName())
	{
	}

	TSharedPtr<FUICommandInfo> EditTableSettings;
	TSharedPtr<FUICommandInfo> OverrideRow;
	TSharedPtr<FUICommandInfo> RemoveOverride;
	TSharedPtr<FUICommandInfo> AddGroup;

	/** Initialize commands */
	virtual void RegisterCommands() override
	{
		UI_COMMAND(EditTableSettings, "Table Settings", "Edit the root properties of the ChooserTable asset.", EUserInterfaceActionType::Button, FInputChord())
		UI_COMMAND(OverrideRow, "Override", "Snapshot the inherited entry into this table so it can be edited locally, without moving the row out of its inherited section.", EUserInterfaceActionType::Button, FInputChord())
		UI_COMMAND(RemoveOverride, "Remove Override", "Revert this row back to the value inherited from its parent table.", EUserInterfaceActionType::Button, FInputChord())
		UI_COMMAND(AddGroup, "Add Group", "Create a new group to organize proxy table rows.", EUserInterfaceActionType::Button, FInputChord())
	}
};
	
#undef LOCTEXT_NAMESPACE
