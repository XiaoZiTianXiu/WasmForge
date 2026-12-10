// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "ToolMenuContext.h"
#include "Misc/Optional.h"
#include "Modules/ModuleInterface.h"
#include "ToolsetCore/ToolsetRegistration.h"

struct FGraphPanelNodeFactory;
class URigMapperDefinition;
class FRigMapperLinkedDefinitionsAssetTypeActions;
class URigMapperLinkedDefinitions;
class FSpawnTabArgs;
class SDockTab;
class UToolMenu;
class FRigMapperDefinitionAssetTypeActions;
class FSlateStyleSet;

/**
 * FRigMapperEditorModule
 * The Editor Module for the Rig Mapper plugin
 */
class FRigMapperEditorModule : public IModuleInterface
{
public:
	//~ Begin IModuleInterface interface
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
	//~ End IModuleInterface interface

	static void RegisterRigMapperDefinitionContextMenuEntries();
	static void RegisterRigMapperDefinitionToolbarEntries();
	static void ConstructApplyStatusSection(UToolMenu* InToolMenu);
	static void RegisterRigMapperLinkedDefinitionsContextMenuEntries();
	static void RegisterRigMapperLinkedDefinitionsToolbarEntries();

	static const FName CrossRigLauncherTabId;

private:
	void RegisterSlateStyle();
	void RegisterCrossRigLauncherTab();
	void UnregisterCrossRigLauncherTab();
	static TSharedRef<SDockTab> SpawnCrossRigLauncherTab(const FSpawnTabArgs& InSpawnTabArgs);
	static bool GetUserPickedPath(FString& OutPath, bool bImport = true);
	static void LoadFromJson(const FToolMenuContext& ToolMenuContext, bool bFromAssetEditor);
	static void ExportToJson(const FToolMenuContext& ToolMenuContext, bool bFromAssetEditor);
	static void ValidateDefinition(const FToolMenuContext& ToolMenuContext, bool bFromAssetEditor);
	static void BakeDefinitions(const FToolMenuContext& ToolMenuContext, bool bFromAssetEditor);
	static void ValidateLinkedDefinitions(const FToolMenuContext& ToolMenuContext, bool bFromAssetEditor);
	static void OpenPreviewTab(const FToolMenuContext& ToolMenuContext, bool bFromAssetEditor);
	static void OpenPosePairsTab(const FToolMenuContext& ToolMenuContext, bool bFromAssetEditor);
	static void PopulateInputNodesFromMesh(const FToolMenuContext& ToolMenuContext, bool bFromAssetEditor);
	static void PopulateOutputNodesFromMesh(const FToolMenuContext& ToolMenuContext, bool bFromAssetEditor);
	static TArray<URigMapperDefinition*> GetDefinitionsFromContext(const FToolMenuContext& ToolMenuContext, bool bFromAssetEditor);
	static TArray<URigMapperLinkedDefinitions*> GetLinkedDefinitionsFromContext(const FToolMenuContext& ToolMenuContext, bool bFromAssetEditor);
	
public:
	static const FName AppIdentifier;
	static const FName MessageLogIdentifier;
	
private:
	TSharedPtr<FSlateStyleSet> Style;
	
	TSharedPtr<FRigMapperDefinitionAssetTypeActions> RigMapperDefinitionAssetTypeActions;
	TSharedPtr<FRigMapperLinkedDefinitionsAssetTypeActions> RigMapperLinkedDefinitionsAssetTypeActions;
	TSharedPtr<FGraphPanelNodeFactory> RigMapperDefinitionGraphEditorNodeFactory;

	// AI toolsets; each registers whenever a toolset registry is loaded.
	TOptional<UE::Toolset::FToolsetRegistration> AssetServiceToolsetRegistration;
	TOptional<UE::Toolset::FToolsetRegistration> DefinitionServiceToolsetRegistration;
	TOptional<UE::Toolset::FToolsetRegistration> GraphServiceToolsetRegistration;
	TOptional<UE::Toolset::FToolsetRegistration> AuthoringSubsystemToolsetRegistration;
};