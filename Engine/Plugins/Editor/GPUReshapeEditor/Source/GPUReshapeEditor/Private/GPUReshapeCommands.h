// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/CoreMiscDefines.h"

#if WITH_EDITOR

#include "GPUReshapeStyle.h"
#include "Framework/Commands/Commands.h"

class FGPUReshapeCommands : public TCommands<FGPUReshapeCommands>
{
public:
	FGPUReshapeCommands() : TCommands(TEXT("GPUReshape"), NSLOCTEXT("Contexts", "GPUReshape", "GPUReshape Plugin"), NAME_None, FGPUReshapeStyle::Get()->GetStyleSetName())
	{
		
	}

	/** TCommands overrides */
	virtual void RegisterCommands() override;

	TSharedPtr<class FUICommandInfo> OpenApp;
};

#endif // WITH_EDITOR
