// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ExampleCharacterFXEditorModeToolkit.h"
#include "ExampleCharacterFXEditorCommands.h"
#include "ExampleCharacterFXEditorStyle.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"

#define LOCTEXT_NAMESPACE "FExampleCharacterFXEditorModeToolkit"

FName FExampleCharacterFXEditorModeToolkit::GetToolkitFName() const
{
	return FName("ExampleCharacterFXEditorModeToolkit");
}

FText FExampleCharacterFXEditorModeToolkit::GetBaseToolkitName() const
{
	return NSLOCTEXT("ExampleCharacterFXEditorModeToolkit", "DisplayName", "ExampleCharacterFXEditorModeToolkit");
}

const FSlateBrush* FExampleCharacterFXEditorModeToolkit::GetActiveToolIcon(const FString& ActiveToolIdentifier) const
{
	FName ActiveToolIconName = ISlateStyle::Join(FExampleCharacterFXEditorCommands::Get().GetContextName(), TCHAR_TO_ANSI(*ActiveToolIdentifier));
	return FExampleCharacterFXEditorStyle::Get().GetOptionalBrush(ActiveToolIconName);
}

void FExampleCharacterFXEditorModeToolkit::BuildToolPalette(FName PaletteIndex, class FToolBarBuilder& ToolbarBuilder)
{
	const FExampleCharacterFXEditorCommands& Commands = FExampleCharacterFXEditorCommands::Get();

	if (PaletteIndex == ToolsTabName)
	{
		ToolbarBuilder.AddToolBarButton(Commands.BeginAttributeEditorTool);
	}
}

#undef LOCTEXT_NAMESPACE
