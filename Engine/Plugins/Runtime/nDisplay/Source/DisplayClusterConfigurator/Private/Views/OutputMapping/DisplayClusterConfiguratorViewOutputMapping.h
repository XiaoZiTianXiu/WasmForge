// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Views/OutputMapping/IDisplayClusterConfiguratorViewOutputMapping.h"

#include "UObject/StrongObjectPtr.h"
#include "Styling/SlateTypes.h"

class FUICommandList;
class FDisplayClusterConfiguratorBlueprintEditor;
class SDisplayClusterConfiguratorGraphEditor;
class SDisplayClusterConfiguratorViewOutputMapping;
class UDisplayClusterConfiguratorGraph;

class FDisplayClusterConfiguratorViewOutputMapping
	: public IDisplayClusterConfiguratorViewOutputMapping
{
public:
	FDisplayClusterConfiguratorViewOutputMapping(const TSharedRef<FDisplayClusterConfiguratorBlueprintEditor>& InToolkit);
	~FDisplayClusterConfiguratorViewOutputMapping();

	//~ Begin IDisplayClusterConfiguratorView Interface
	virtual TSharedRef<SWidget> CreateWidget() override;
	virtual TSharedRef<SWidget> GetWidget() override;
	virtual void SetEnabled(bool bInEnabled) override;
	//~ End IDisplayClusterConfiguratorView Interface

	//~ Begin IDisplayClusterConfiguratorView Interface
	virtual void Cleanup() override;

	virtual FOnOutputMappingBuilt& GetOnOutputMappingBuiltDelegate() override { return OnOutputMappingBuilt; }
	virtual FDelegateHandle RegisterOnOutputMappingBuilt(const FOnOutputMappingBuiltDelegate& Delegate) override;
	virtual void UnregisterOnOutputMappingBuilt(FDelegateHandle DelegateHandle) override;

	virtual const FOutputMappingSettings& GetOutputMappingSettings() const override;
	virtual FOutputMappingSettings& GetOutputMappingSettings() override;

	virtual const FHostNodeArrangementSettings& GetHostArrangementSettings() const override;
	virtual FHostNodeArrangementSettings& GetHostArrangementSettings() override;

	virtual const FNodeAlignmentSettings& GetNodeAlignmentSettings() const override;
	virtual FNodeAlignmentSettings& GetNodeAlignmentSettings() override;

	virtual void FindAndSelectObjects(const TArray<UObject*>& ObjectsToSelect) override;

	virtual void JumpToObject(UObject* InObject) override;

	//~ End IDisplayClusterConfiguratorView Interface

	void RefreshNodePositions();

private:
	void BindCommands();

	/** Saves the settings the toolbar edited through the Get*Settings references. */
	void SaveSettings();

	void ToggleFlag(bool& bFlag);
	ECheckBoxState FlagToCheckBoxState(bool bFlag) const;

private:
	TSharedPtr<SDisplayClusterConfiguratorViewOutputMapping> ViewOutputMapping;
	TWeakPtr<FDisplayClusterConfiguratorBlueprintEditor> ToolkitPtr;
	TSharedPtr<SDisplayClusterConfiguratorGraphEditor> GraphEditor;
	TStrongObjectPtr<UDisplayClusterConfiguratorGraph> GraphObj;

	TSharedPtr<FUICommandList> CommandList;

	FOnOutputMappingBuilt OnOutputMappingBuilt;
};
