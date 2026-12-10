// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WaterInputPaintEdModeToolkit.h"
#include "Toolkits/BaseToolkit.h"

#define LOCTEXT_NAMESPACE "WaterInputPaintEdModeToolkit"

FWaterInputPaintEdModeToolkit::FWaterInputPaintEdModeToolkit()
{
}

void FWaterInputPaintEdModeToolkit::Init(const TSharedPtr<IToolkitHost>& InitToolkitHost, TWeakObjectPtr<UEdMode> InOwningMode)
{
	FModeToolkit::Init(InitToolkitHost, InOwningMode);
}

void FWaterInputPaintEdModeToolkit::GetToolPaletteNames(TArray<FName>& PaletteNames) const
{
	PaletteNames.Add(NAME_Default);
}

FName FWaterInputPaintEdModeToolkit::GetToolkitFName() const
{
	return FName("WaterInputPaintEditorMode");
}

FText FWaterInputPaintEdModeToolkit::GetBaseToolkitName() const
{
	return LOCTEXT("DisplayName", "Water Input Paint");
}

#undef LOCTEXT_NAMESPACE
