// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAFLayeringEditorModeToolkit.h"

#define LOCTEXT_NAMESPACE "FUAFLayeringEditorModeToolkit"

FName FUAFLayeringEditorModeToolkit::GetToolkitFName() const
{
	return FName("UAFLayeringEditorModeToolkit");
}

FText FUAFLayeringEditorModeToolkit::GetBaseToolkitName() const
{
	return LOCTEXT("ToolkitName", "UAF Layering Mode Toolkit");
}

void FUAFLayeringEditorModeToolkit::RequestModeUITabs()
{
	// Empty implementation to avoid spawning empty mode tab
}

#undef LOCTEXT_NAMESPACE // "FUAFLayeringEditorModeToolkit"
