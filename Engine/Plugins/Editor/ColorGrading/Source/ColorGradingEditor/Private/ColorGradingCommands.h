// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "ColorGradingEditorStyle.h"
#include "Framework/Commands/Commands.h"
#include "Styling/AppStyle.h"

/** Command list for the color grading drawer */
class FColorGradingCommands
	: public TCommands<FColorGradingCommands>
{
public:
	FColorGradingCommands()
		: TCommands<FColorGradingCommands>(TEXT("ColorGrading"),
			NSLOCTEXT("Contexts", "ColorGrading", "Display Cluster Color Grading"), NAME_None, FColorGradingEditorStyle::Get().GetStyleSetName())
	{ }

	virtual void RegisterCommands() override;

public:
	TSharedPtr<FUICommandInfo> SaturationColorWheelVisibility;
	TSharedPtr<FUICommandInfo> ContrastColorWheelVisibility;
	TSharedPtr<FUICommandInfo> ColorWheelSliderOrientationHorizontal;
	TSharedPtr<FUICommandInfo> ColorWheelSliderOrientationVertical;
};