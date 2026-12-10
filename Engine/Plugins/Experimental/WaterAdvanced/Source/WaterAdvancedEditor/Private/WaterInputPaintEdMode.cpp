// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WaterInputPaintEdMode.h"

#include "WaterInputPaintTool.h"
#include "WaterInputPaintCommands.h"
#include "WaterInputPaintEdModeToolkit.h"
#include "InteractiveToolManager.h"
#include "Modules/ModuleManager.h"

#define LOCTEXT_NAMESPACE "WaterInputPaintEdMode"

const FEditorModeID UWaterInputPaintEdMode::EM_WaterInputPaintModeId = TEXT("EM_WaterInputPaint");
FString UWaterInputPaintEdMode::PaintToolName = TEXT("WaterInputPaintTool");

UWaterInputPaintEdMode::UWaterInputPaintEdMode()
{
	FModuleManager::Get().LoadModule("EditorStyle");

	Info = FEditorModeInfo(
		EM_WaterInputPaintModeId,
		LOCTEXT("WaterInputPaintModeName", "Water Input Paint"),
		FSlateIcon(),
		// Hidden from the global modes dropdown - activated only via the river's "Paint Inputs" button
		// (the tool needs a ShallowWaterRiver selected, so a generic dropdown entry would be a dead mode).
		/*bIsVisible=*/false);
}

void UWaterInputPaintEdMode::Enter()
{
	UEdMode::Enter();

	const FWaterInputPaintCommands& Commands = FWaterInputPaintCommands::Get();
	RegisterTool(Commands.PaintTool, PaintToolName, NewObject<UWaterInputPaintToolBuilder>(this));

	// Auto-start the tool so painting works immediately on entering the mode (no palette click needed).
	GetToolManager()->SelectActiveToolType(EToolSide::Left, PaintToolName);
	GetToolManager()->ActivateTool(EToolSide::Left);
}

void UWaterInputPaintEdMode::CreateToolkit()
{
	Toolkit = MakeShareable(new FWaterInputPaintEdModeToolkit);
}

TMap<FName, TArray<TSharedPtr<FUICommandInfo>>> UWaterInputPaintEdMode::GetModeCommands() const
{
	return FWaterInputPaintCommands::Get().GetCommands();
}

#undef LOCTEXT_NAMESPACE
