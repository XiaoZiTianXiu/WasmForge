// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"

MESHPARTITIONEDITOR_API DECLARE_LOG_CATEGORY_EXTERN(LogMegaMeshEditor, Log, All);

struct FToolMenuContext;
class AStaticMeshActor;

namespace UE::MeshPartition
{
class FMeshPartitionEditorModule : public IModuleInterface
{
public:
	/** IModuleInterface implementation */
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

private:
	void OnPostEngineInit();
	void ModulesChangedCallback(FName InModuleName, EModuleChangeReason InChangeReason);

	void RegisterFoliageBaseIDClassIgnoreList();

	void OnMinimapWarmupTick(UWorld* World);

	TArray<FName> VisualizersToUnregisterOnShutdown;
};
} // namespace UE::MeshPartition