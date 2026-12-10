// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IStateTreeEditorHost.h"

class FStateTreeEditor;

class FStandaloneStateTreeEditorHost : public IStateTreeEditorHost
{	
public:
	void Init(const TWeakPtr<FStateTreeEditor>& InWeakStateTreeEditor);
	
	//~ IStateTreeEditorHost overrides
	virtual UStateTree* GetStateTree() const override;
	virtual FSimpleMulticastDelegate& OnStateTreeChanged() override;
	virtual TSharedPtr<IDetailsView> GetAssetDetailsView() override;
	virtual TSharedPtr<IDetailsView> GetDetailsView() override;
	virtual TSharedPtr<UE::StateTreeEditor::FWorkspaceTabHost> GetTabHost() const override;
	virtual bool ShouldShowCompileButton() const override;
	virtual bool CanToolkitSpawnWorkspaceTab() const override;
	virtual bool ShouldCreateDefaultToolkitTab() const override;
	virtual FName GetCompilerLogName() const override;
	virtual FName GetCompilerTabName() const override;

protected:
	TWeakPtr<FStateTreeEditor> WeakStateTreeEditor;
	FSimpleMulticastDelegate OnStateTreeChangedDelegate;
	TSharedPtr<UE::StateTreeEditor::FWorkspaceTabHost> TabHost;
};