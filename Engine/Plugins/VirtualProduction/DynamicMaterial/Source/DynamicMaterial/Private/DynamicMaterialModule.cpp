// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DynamicMaterialModule.h"

#include "CoreGlobals.h"
#include "HAL/IConsoleManager.h"
#include "Misc/CoreDelegates.h"
#include "Modules/ModuleManager.h"
#include "UObject/UObjectBase.h"

DEFINE_LOG_CATEGORY(LogDynamicMaterial);

static TAutoConsoleVariable<bool> CVarExportMaterials(
	TEXT("DM.ExportMaterials"),
	false,
	TEXT("If enabled, all materials, including previews, are exported to /Game/DynamicMaterials."),
	ECVF_SetByConsole);

bool FDynamicMaterialModule::IsMaterialExportEnabled()
{
	return CVarExportMaterials.GetValueOnAnyThread();
}

bool FDynamicMaterialModule::AreUObjectsSafe()
{
	return UObjectInitialized() && !IsEngineExitRequested();
}

FDynamicMaterialModule& FDynamicMaterialModule::Get()
{
	return FModuleManager::LoadModuleChecked<FDynamicMaterialModule>("DynamicMaterial");
}

IMPLEMENT_MODULE(FDynamicMaterialModule, DynamicMaterial)
