// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Framework/Commands/Commands.h"
#include "Styling/AppStyle.h"

#define LOCTEXT_NAMESPACE "VariablesOutlinerCommands"

class FVariablesOutlinerCommands : public TCommands<FVariablesOutlinerCommands>
{
public:

	FVariablesOutlinerCommands() : TCommands<FVariablesOutlinerCommands>( TEXT("VariablesOutliner"), LOCTEXT("VariablesOutlinerCommands", "Variables Outliner Commands"), NAME_None, FAppStyle::GetAppStyleSetName() )
	{
	}
	
	virtual void RegisterCommands() override;

	TSharedPtr<FUICommandInfo> AddNewVariable;
	TSharedPtr<FUICommandInfo> AddNewVariables;
	TSharedPtr<FUICommandInfo> CreateSharedVariablesAssets;
};

#undef LOCTEXT_NAMESPACE