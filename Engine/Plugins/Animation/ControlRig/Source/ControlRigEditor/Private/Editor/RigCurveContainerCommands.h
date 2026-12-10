// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Framework/Commands/Commands.h"
#include "Styling/AppStyle.h"

/**
* Class containing commands for curve viewer actions
*/
class FCurveContainerCommands : public TCommands<FCurveContainerCommands>
{
public:
	FCurveContainerCommands()
	: TCommands<FCurveContainerCommands>
		(
			TEXT("CurveContainer"), // Context name for fast lookup
			NSLOCTEXT("Contexts", "CurveContainer", "Curve Viewer"), // Localized context name for displaying
			NAME_None, // Parent context name.  
			FAppStyle::GetAppStyleSetName() // Icon Style Set
		)
	{}

	/** Initialize commands */
	virtual void RegisterCommands() override;

	/** Add curve */
	TSharedPtr< FUICommandInfo > AddCurve;
};


