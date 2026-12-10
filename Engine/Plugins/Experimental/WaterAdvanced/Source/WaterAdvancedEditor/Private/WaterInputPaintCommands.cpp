// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WaterInputPaintCommands.h"
#include "Styling/AppStyle.h"

#define LOCTEXT_NAMESPACE "WaterInputPaintCommands"

FWaterInputPaintCommands::FWaterInputPaintCommands()
	: TCommands<FWaterInputPaintCommands>("WaterInputPaintEditorMode",
		NSLOCTEXT("WaterInputPaintEditorMode", "WaterInputPaintCommands", "Water Input Paint Mode"),
		NAME_None,
		FAppStyle::GetAppStyleSetName())
{
}

void FWaterInputPaintCommands::RegisterCommands()
{
	TArray<TSharedPtr<FUICommandInfo>>& ToolCommands = Commands.FindOrAdd(NAME_Default);

	UI_COMMAND(PaintTool, "Paint Inputs", "Paint sim (accel/drag/source/sink) and material (normal blend) inputs onto the river's water bodies.", EUserInterfaceActionType::ToggleButton, FInputChord());
	ToolCommands.Add(PaintTool);
}

TMap<FName, TArray<TSharedPtr<FUICommandInfo>>> FWaterInputPaintCommands::GetCommands()
{
	return FWaterInputPaintCommands::Get().Commands;
}

#undef LOCTEXT_NAMESPACE
