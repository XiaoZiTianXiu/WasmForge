// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Views/OutputMapping/DisplayClusterConfiguratorViewOutputMapping.h"

#include "DisplayClusterConfiguratorBlueprintEditor.h"
#include "IDisplayClusterConfigurator.h"
#include "Views/OutputMapping/DisplayClusterConfiguratorGraph.h"
#include "Views/OutputMapping/DisplayClusterConfiguratorGraphSchema.h"
#include "Views/OutputMapping/DisplayClusterConfiguratorOutputMappingCommands.h"
#include "Views/OutputMapping/SDisplayClusterConfiguratorViewOutputMapping.h"
#include "Views/OutputMapping/SDisplayClusterConfiguratorGraphEditor.h"

#include "Framework/Commands/UICommandList.h"
#include "Settings/DisplayClusterConfiguratorOutputMappingSettings.h"

#define LOCTEXT_NAMESPACE "FDisplayClusterConfiguratorViewOutputMapping"

#define MAP_TOGGLE_COMMAND(Command, Setting) CommandList->MapAction(Command, FExecuteAction::CreateLambda([this]() { ToggleFlag(Setting); }), FCanExecuteAction(), FIsActionChecked::CreateLambda([this]() { return Setting; }));

FDisplayClusterConfiguratorViewOutputMapping::FDisplayClusterConfiguratorViewOutputMapping(const TSharedRef<FDisplayClusterConfiguratorBlueprintEditor>& InToolkit)
	: ToolkitPtr(InToolkit)
{
	// Create the graph
	FName UniqueGraphName = MakeUniqueObjectName(GetTransientPackage(), UWorld::StaticClass(), FName(*(LOCTEXT("DisplayClusterConfiguratorGraph", "Graph").ToString())));
	GraphObj = TStrongObjectPtr<UDisplayClusterConfiguratorGraph>(NewObject< UDisplayClusterConfiguratorGraph >(GetTransientPackage(), UniqueGraphName, RF_Transactional));
	GraphObj->Schema = UDisplayClusterConfiguratorGraphSchema::StaticClass();
	GraphObj->Initialize(InToolkit);

	BindCommands();
}

FDisplayClusterConfiguratorViewOutputMapping::~FDisplayClusterConfiguratorViewOutputMapping()
{
	SaveSettings();
}

const FOutputMappingSettings& FDisplayClusterConfiguratorViewOutputMapping::GetOutputMappingSettings() const
{
	return GetDefault<UDisplayClusterConfiguratorOutputMappingSettings>()->CanvasSettings;
}

FOutputMappingSettings& FDisplayClusterConfiguratorViewOutputMapping::GetOutputMappingSettings()
{
	return GetMutableDefault<UDisplayClusterConfiguratorOutputMappingSettings>()->CanvasSettings;
}

const FHostNodeArrangementSettings& FDisplayClusterConfiguratorViewOutputMapping::GetHostArrangementSettings() const
{
	return GetDefault<UDisplayClusterConfiguratorOutputMappingSettings>()->HostArrangementSettings;
}

FHostNodeArrangementSettings& FDisplayClusterConfiguratorViewOutputMapping::GetHostArrangementSettings()
{
	return GetMutableDefault<UDisplayClusterConfiguratorOutputMappingSettings>()->HostArrangementSettings;
}

const FNodeAlignmentSettings& FDisplayClusterConfiguratorViewOutputMapping::GetNodeAlignmentSettings() const
{
	return GetDefault<UDisplayClusterConfiguratorOutputMappingSettings>()->NodeAlignmentSettings;
}

FNodeAlignmentSettings& FDisplayClusterConfiguratorViewOutputMapping::GetNodeAlignmentSettings()
{
	return GetMutableDefault<UDisplayClusterConfiguratorOutputMappingSettings>()->NodeAlignmentSettings;
}

TSharedRef<SWidget> FDisplayClusterConfiguratorViewOutputMapping::CreateWidget()
{
	if (!ViewOutputMapping.IsValid())
	{
		GraphEditor = SNew(SDisplayClusterConfiguratorGraphEditor, ToolkitPtr.Pin().ToSharedRef(), SharedThis(this))
			.GraphToEdit(GraphObj.Get());

		 SAssignNew(ViewOutputMapping, SDisplayClusterConfiguratorViewOutputMapping, ToolkitPtr.Pin().ToSharedRef(), GraphEditor.ToSharedRef(), SharedThis(this))
			 .AdditionalCommands(CommandList);
	}

	return ViewOutputMapping.ToSharedRef();
}

TSharedRef<SWidget> FDisplayClusterConfiguratorViewOutputMapping::GetWidget()
{
	return ViewOutputMapping.ToSharedRef();
}

void FDisplayClusterConfiguratorViewOutputMapping::SetEnabled(bool bInEnabled)
{
	if (GraphEditor.IsValid())
	{
		GraphEditor->SetEnabled(bInEnabled);
	}
}

void FDisplayClusterConfiguratorViewOutputMapping::Cleanup()
{
	if (GraphObj.IsValid())
	{
		GraphObj->Cleanup();
	}
}

FDelegateHandle FDisplayClusterConfiguratorViewOutputMapping::RegisterOnOutputMappingBuilt(const FOnOutputMappingBuiltDelegate& Delegate)
{
	return OnOutputMappingBuilt.Add(Delegate);
}

void FDisplayClusterConfiguratorViewOutputMapping::UnregisterOnOutputMappingBuilt(FDelegateHandle DelegateHandle)
{
	OnOutputMappingBuilt.Remove(DelegateHandle);
}

void FDisplayClusterConfiguratorViewOutputMapping::FindAndSelectObjects(const TArray<UObject*>& ObjectsToSelect)
{
	if (GraphEditor.IsValid())
	{
		GraphEditor->FindAndSelectObjects(ObjectsToSelect);
	}
}

void FDisplayClusterConfiguratorViewOutputMapping::JumpToObject(UObject* InObject)
{
	if (GraphEditor.IsValid())
	{
		GraphEditor->JumpToObject(InObject);
	}
}

void FDisplayClusterConfiguratorViewOutputMapping::RefreshNodePositions()
{
	if (GraphObj.IsValid())
	{
		GraphObj->RefreshNodePositions();
	}
}

void FDisplayClusterConfiguratorViewOutputMapping::BindCommands()
{
	CommandList = MakeShareable(new FUICommandList);

	const FDisplayClusterConfiguratorOutputMappingCommands& Commands = FDisplayClusterConfiguratorOutputMappingCommands::Get();

	CommandList->MapAction(
		Commands.ShowWindowInfo, 
		FExecuteAction::CreateLambda([this]() { GetOutputMappingSettings().bShowWindowInfo = true; GetOutputMappingSettings().bShowWindowCornerImage = true; SaveSettings(); }),
		FCanExecuteAction(),
		FIsActionChecked::CreateLambda([this]() { return GetOutputMappingSettings().bShowWindowInfo && GetOutputMappingSettings().bShowWindowCornerImage; }));

	CommandList->MapAction(
		Commands.ShowWindowCorner, 
		FExecuteAction::CreateLambda([this]() { GetOutputMappingSettings().bShowWindowInfo = false; GetOutputMappingSettings().bShowWindowCornerImage = true; SaveSettings(); }),
		FCanExecuteAction(),
		FIsActionChecked::CreateLambda([this]() { return !GetOutputMappingSettings().bShowWindowInfo && GetOutputMappingSettings().bShowWindowCornerImage; }));
	
	CommandList->MapAction(
		Commands.ShowWindowNone, 
		FExecuteAction::CreateLambda([this]() { GetOutputMappingSettings().bShowWindowInfo = false; GetOutputMappingSettings().bShowWindowCornerImage = false; SaveSettings(); }),
		FCanExecuteAction(),
		FIsActionChecked::CreateLambda([this]() { return !GetOutputMappingSettings().bShowWindowInfo && !GetOutputMappingSettings().bShowWindowCornerImage; }));

	MAP_TOGGLE_COMMAND(Commands.ToggleOutsideViewports, GetOutputMappingSettings().bShowOutsideViewports);
	MAP_TOGGLE_COMMAND(Commands.ToggleClusterItemOverlap, GetOutputMappingSettings().bAllowClusterItemOverlap);
	MAP_TOGGLE_COMMAND(Commands.ToggleLockClusterNodesInHosts, GetOutputMappingSettings().bKeepClusterNodesInHosts);
	MAP_TOGGLE_COMMAND(Commands.ToggleTintViewports, GetOutputMappingSettings().bTintSelectedViewports);

	MAP_TOGGLE_COMMAND(Commands.ToggleAdjacentEdgeSnapping, GetNodeAlignmentSettings().bSnapAdjacentEdges);
	MAP_TOGGLE_COMMAND(Commands.ToggleSameEdgeSnapping, GetNodeAlignmentSettings().bSnapSameEdges);
}

void FDisplayClusterConfiguratorViewOutputMapping::SaveSettings()
{
	// The settings object holds the values (and script edits to them); this only writes them to the ini
	if (UObjectInitialized())
	{
		GetMutableDefault<UDisplayClusterConfiguratorOutputMappingSettings>()->SaveConfig();
	}
}

void FDisplayClusterConfiguratorViewOutputMapping::ToggleFlag(bool& bFlag)
{
	bFlag = !bFlag;
	SaveSettings();
}

ECheckBoxState FDisplayClusterConfiguratorViewOutputMapping::FlagToCheckBoxState(bool bFlag) const
{
	return bFlag ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
}

#undef LOCTEXT_NAMESPACE