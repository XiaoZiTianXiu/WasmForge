// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasProjectSettings.h"
#include "UnrealCanvasBridgeModule.h"
#include "Modules/ModuleManager.h"

#if WITH_EDITOR
static void RestartServerForProjectSettings()
{
	if (FUnrealCanvasBridgeModule* Module = FModuleManager::GetModulePtr<FUnrealCanvasBridgeModule>("UnrealCanvasBridge"))
	{
		Module->RestartServer();
	}
}

void UUnrealCanvasProjectSettings::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	// Both reach the server only at launch: switching the project target swaps the
	// --project-config (the registry is locked per process), and the server reads
	// its catalogs when it starts. So restart.
	const FName PropertyName = PropertyChangedEvent.GetPropertyName();
	if (PropertyName == GET_MEMBER_NAME_CHECKED(UUnrealCanvasProjectSettings, ProjectTarget)
		|| PropertyName == GET_MEMBER_NAME_CHECKED(UUnrealCanvasProjectSettings, ExtensionCatalog))
	{
		RestartServerForProjectSettings();
	}
}

void UUnrealCanvasProjectSettings::PostEditUndo()
{
	Super::PostEditUndo();

	// Undo and redo restore a value without PostEditChangeProperty. Every property here
	// reaches the server only at launch, so whichever one this restored, restart.
	RestartServerForProjectSettings();
}
#endif
