// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Framework/Commands/Commands.h"
#include "PLUGIN_NAMEStyle.h"

class FPLUGIN_NAMECommands : public TCommands<FPLUGIN_NAMECommands>
{
public:

	FPLUGIN_NAMECommands()
		: TCommands<FPLUGIN_NAMECommands>(TEXT("PLUGIN_NAME"), NSLOCTEXT("Contexts", "PLUGIN_NAME", "PLUGIN_NAME Plugin"), NAME_None, FPLUGIN_NAMEStyle::GetStyleSetName())
	{
	}

	// TCommands<> interface
	virtual void RegisterCommands() override;

public:
	TSharedPtr< FUICommandInfo > OpenPluginWindow;
};