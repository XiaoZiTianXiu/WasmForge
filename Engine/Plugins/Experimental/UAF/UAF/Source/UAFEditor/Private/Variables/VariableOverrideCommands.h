// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Framework/Commands/Commands.h"

namespace UE::UAF
{

// The Commands for the variable overrides menu
class FVariableOverrideCommands : public TCommands<FVariableOverrideCommands>
{
public:
	FVariableOverrideCommands();

	virtual void RegisterCommands() override;

	TSharedPtr<FUICommandInfo> OverrideVariable;
	TSharedPtr<FUICommandInfo> ResetPropertyToDefault;
	TSharedPtr<FUICommandInfo> ClearOverride;
};

}