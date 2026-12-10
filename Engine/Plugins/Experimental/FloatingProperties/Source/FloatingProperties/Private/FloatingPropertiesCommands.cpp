// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "FloatingPropertiesCommands.h"
#include "Styling/AppStyle.h"

#define LOCTEXT_NAMESPACE "FloatingPropertiesCommands"

FFloatingPropertiesCommands::FFloatingPropertiesCommands()
	: TCommands<FFloatingPropertiesCommands>(TEXT("FloatingProperties")
		, LOCTEXT("FloatingProperties", "FloatingProperties")
		, NAME_None
		, FAppStyle::GetAppStyleSetName()
	)
{
}

void FFloatingPropertiesCommands::RegisterCommands()
{
	UI_COMMAND(ToggleEnabled
		, "Floating Properties"
		, "Toggle floating properties on and off."
		, EUserInterfaceActionType::ToggleButton
		, FInputChord());	
}

#undef LOCTEXT_NAMESPACE
