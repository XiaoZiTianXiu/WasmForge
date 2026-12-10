// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Framework/Commands/Commands.h"
#include "Styling/AppStyle.h"

class FWebAPIEditorCommands
	: public TCommands<FWebAPIEditorCommands>
{
public:
	FWebAPIEditorCommands()
		: TCommands<FWebAPIEditorCommands>(TEXT("WebAPIEditor"),
			NSLOCTEXT("Contexts", "WebAPIEditor", "WebAPI Definition Editor"),
			NAME_None,
			FAppStyle::GetAppStyleSetName())
	{ }

	/** Generate command to execute code generation. */
	TSharedPtr<FUICommandInfo> Generate;

	/** Registers all associated commands. */
	virtual void RegisterCommands() override;
};
