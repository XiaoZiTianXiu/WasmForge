// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PCGMeshPartitionInteropEditorModule.h"

#include "PCGMeshPartitionInteropEditorSettings.h"
#include "Data/PCGMeshTerrainSectionData.h"
#include "Visualizations/PCGMeshTerrainSectionDataVisualization.h"

#include "PCGEditorModule.h"
#include "PCGModule.h"
#include "ChangeTracking/PCGEditorToolTracker.h"
#include "Data/Registry/PCGDataTypeRegistry.h"
#include "PCGDataVisualizationRegistry.h"

#include "MeshTerrainMode.h"
#include "ModelingToolsEditorMode.h"
#include "Misc/CoreDelegates.h"
#include "Modules/ModuleManager.h"

IMPLEMENT_MODULE(FPCGMegaMeshInteropEditorModule, PCGMeshPartitionInteropEditor);

DEFINE_LOG_CATEGORY(LogPCGMegaMeshInteropEditor);

void FPCGMegaMeshInteropEditorModule::StartupModule()
{
	RegisterPinColors();
	RegisterDataVisualizations();
	RegisterEditorToolTracking();

	// Register onto the PreExit, because we need the class to be still valid to remove them from the mapping
	FCoreDelegates::OnPreExit.AddRaw(this, &FPCGMegaMeshInteropEditorModule::PreExit);
}

void FPCGMegaMeshInteropEditorModule::ShutdownModule()
{
	// Make sure to do the cleanup in PreExit if the module is shutdown while the engine still runs (like in the UnitTests for example)
	if (!IsEngineExitRequested())
	{
		PreExit();
	}

	FCoreDelegates::OnPreExit.RemoveAll(this);
}

void FPCGMegaMeshInteropEditorModule::PreExit()
{
	UnregisterEditorToolTracking();
	UnregisterDataVisualizations();
	UnregisterPinColors();
}

void FPCGMegaMeshInteropEditorModule::RegisterPinColors()
{
	FPCGDataTypeRegistry& Registry = FPCGModule::GetMutableDataTypeRegistry();
	Registry.RegisterPinColorFunction(UE::MeshPartition::FPCGDataTypeInfoMeshTerrainSection::AsId(), [](const FPCGDataTypeIdentifier&)
	{
		return GetDefault<UPCGMeshPartitionInteropEditorSettings>()->MeshTerrainSectionDataPinColor;
	});
}

void FPCGMegaMeshInteropEditorModule::UnregisterPinColors()
{
	FPCGDataTypeRegistry& Registry = FPCGModule::GetMutableDataTypeRegistry();
	Registry.UnregisterPinColorFunction(UE::MeshPartition::FPCGDataTypeInfoMeshTerrainSection::AsId());
}

void FPCGMegaMeshInteropEditorModule::RegisterDataVisualizations()
{
	FPCGDataVisualizationRegistry& DataVisRegistry = FPCGModule::GetMutablePCGDataVisualizationRegistry();
	DataVisRegistry.RegisterPCGDataVisualization(UE::MeshPartition::UPCGMeshTerrainSectionData::StaticClass(), MakeUnique<const FPCGMeshTerrainSectionDataVisualization>());
}

void FPCGMegaMeshInteropEditorModule::UnregisterDataVisualizations()
{
	if (FPCGModule::IsPCGModuleLoaded())
	{
		FPCGDataVisualizationRegistry& DataVisRegistry = FPCGModule::GetMutablePCGDataVisualizationRegistry();
		DataVisRegistry.UnregisterPCGDataVisualization(UE::MeshPartition::UPCGMeshTerrainSectionData::StaticClass());
	}
}

void FPCGMegaMeshInteropEditorModule::RegisterEditorToolTracking()
{
	FPCGEditorToolTracker& ToolTracker = FPCGEditorModule::GetMutableEditorToolTracker();

	ToolTracker.RegisterMode(UE::MeshTerrain::UMeshTerrainMode::EM_MeshTerrainEditorModeId);
	ToolTracker.RegisterMode(UModelingToolsEditorMode::EM_ModelingToolsEditorModeId);
}

void FPCGMegaMeshInteropEditorModule::UnregisterEditorToolTracking()
{
	FPCGEditorToolTracker& ToolTracker = FPCGEditorModule::GetMutableEditorToolTracker();

	ToolTracker.UnregisterMode(UE::MeshTerrain::UMeshTerrainMode::EM_MeshTerrainEditorModeId);
	ToolTracker.UnregisterMode(UModelingToolsEditorMode::EM_ModelingToolsEditorModeId);
}
