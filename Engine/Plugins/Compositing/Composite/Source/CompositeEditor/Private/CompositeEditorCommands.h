// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Framework/Commands/Commands.h"
#include "Styling/AppStyle.h"

/**
 * UI commands for actions that are specific to Composite editor
 */
class FCompositeEditorCommands : public TCommands<FCompositeEditorCommands>
{
public:
	FCompositeEditorCommands()
		: TCommands<FCompositeEditorCommands>(
			"CompositeEditor",
			NSLOCTEXT("FCompositeEditorCommands", "CompositeEditor", "Composite Editor"),
			NAME_None, FAppStyle::GetAppStyleSetName()
		)
	{ }

	virtual void RegisterCommands() override;

public:
	TSharedPtr<FUICommandInfo> Enable;
	TSharedPtr<FUICommandInfo> RemoveActor;
};
