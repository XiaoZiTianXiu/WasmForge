// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAFLayeringEditorMode.h"

#include "UAFLayeringEditorModeToolkit.h"
#include "Toolkits/ToolkitManager.h"

#define LOCTEXT_NAMESPACE "UAFLayeringEditorMode"

const FEditorModeID UUAFLayeringEditorMode::EM_UAFLayeringMode("UAFLayeringEditorMode");

UUAFLayeringEditorMode::UUAFLayeringEditorMode()
{
	Info = FEditorModeInfo(UUAFLayeringEditorMode::EM_UAFLayeringMode,
	LOCTEXT("UAFLayeringEditorModeName", "UAFLayeringEditorMode"),
	FSlateIcon(),
	false);
}

void UUAFLayeringEditorMode::Exit()
{
	if (Toolkit.IsValid())
	{
		FToolkitManager::Get().CloseToolkit(Toolkit.ToSharedRef());
		Toolkit.Reset();
	}
	
	Super::Exit();
}

void UUAFLayeringEditorMode::CreateToolkit()
{
	Toolkit = MakeShared<FUAFLayeringEditorModeToolkit>();
}

#undef LOCTEXT_NAMESPACE // "UAFLayeringEditorMode"
