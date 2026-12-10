// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Submodes/Submode.h"
#include "Toolkits/BaseToolkit.h"

using namespace UE::MeshTerrain;

// FSubmodeToolPalette

FSubmodeToolPalette::FSubmodeToolPalette(
	const FText& InPaletteLabel,
	const TArray<TSharedPtr<FUICommandInfo>>& InToolCommands)
: PaletteLabel(InPaletteLabel)
, ToolCommands(InToolCommands)
{
	
}

FSubmodeToolPalette::FSubmodeToolPalette(const FSubmodeToolPalette& Other)
: PaletteLabel(Other.PaletteLabel)
, ToolCommands(Other.ToolCommands)
{
	
}


// FSubmode

FSubmode::FSubmode(const TSharedPtr<FModeToolkit>& InToolkit)
	: Toolkit(InToolkit)
{
	
}


TSharedPtr<FUICommandInfo> FSubmode::GetEnterSubmodeAction() const
{
	return EnterSubmodeAction;
}

const TArray<FSubmodeToolPalette>& FSubmode::GetToolPalettes() const
{
	return ToolPalettes;
}

void FSubmode::AddToolPalette(const FSubmodeToolPalette& Palette)
{
	ToolPalettes.Add(Palette);
}
