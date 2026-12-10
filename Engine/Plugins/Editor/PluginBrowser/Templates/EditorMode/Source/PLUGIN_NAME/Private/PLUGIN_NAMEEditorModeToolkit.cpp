// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PLUGIN_NAMEEditorModeToolkit.h"
#include "PLUGIN_NAMEEditorMode.h"
#include "Engine/Selection.h"

#include "Modules/ModuleManager.h"
#include "PropertyEditorModule.h"
#include "IDetailsView.h"
#include "EditorModeManager.h"

#define LOCTEXT_NAMESPACE "PLUGIN_NAMEEditorModeToolkit"

FPLUGIN_NAMEEditorModeToolkit::FPLUGIN_NAMEEditorModeToolkit()
{
}

void FPLUGIN_NAMEEditorModeToolkit::Init(const TSharedPtr<IToolkitHost>& InitToolkitHost, TWeakObjectPtr<UEdMode> InOwningMode)
{
	FModeToolkit::Init(InitToolkitHost, InOwningMode);
}

void FPLUGIN_NAMEEditorModeToolkit::GetToolPaletteNames(TArray<FName>& PaletteNames) const
{
	PaletteNames.Add(NAME_Default);
}


FName FPLUGIN_NAMEEditorModeToolkit::GetToolkitFName() const
{
	return FName("PLUGIN_NAMEEditorMode");
}

FText FPLUGIN_NAMEEditorModeToolkit::GetBaseToolkitName() const
{
	return LOCTEXT("DisplayName", "PLUGIN_NAMEEditorMode Toolkit");
}

#undef LOCTEXT_NAMESPACE
