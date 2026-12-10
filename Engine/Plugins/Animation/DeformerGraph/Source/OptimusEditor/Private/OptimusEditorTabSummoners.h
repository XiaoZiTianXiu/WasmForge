// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "WorkflowOrientedApp/WorkflowTabFactory.h"

class FOptimusEditor;

struct FOptimusEditorNodePaletteTabSummoner :
	public FWorkflowTabFactory
{
	static const FName TabId;
	
	explicit FOptimusEditorNodePaletteTabSummoner(TSharedRef<FOptimusEditor> InEditorApp);
	
	TSharedRef<SWidget> CreateTabBody(const FWorkflowTabSpawnInfo& Info) const override;

protected:
	TWeakPtr<FOptimusEditor> EditorPtr;
};


struct FOptimusEditorExplorerTabSummoner :
	public FWorkflowTabFactory
{
	static const FName TabId;
	
	explicit FOptimusEditorExplorerTabSummoner(TSharedRef<FOptimusEditor> InEditorApp);
	
	TSharedRef<SWidget> CreateTabBody(const FWorkflowTabSpawnInfo& Info) const override;

protected:
	TWeakPtr<FOptimusEditor> EditorPtr;
};


struct FOptimusEditorGraphTabSummoner :
	public FWorkflowTabFactory
{
	static const FName TabId;
	
	explicit FOptimusEditorGraphTabSummoner(TSharedRef<FOptimusEditor> InEditorApp);
	
	TSharedRef<SWidget> CreateTabBody(const FWorkflowTabSpawnInfo& Info) const override;

protected:
	TWeakPtr<FOptimusEditor> EditorPtr;
};


struct FOptimusEditorFindTabSummoner :
	public FWorkflowTabFactory
{
	static const FName TabId;

	explicit FOptimusEditorFindTabSummoner(TSharedRef<FOptimusEditor> InEditorApp);

	TSharedRef<SWidget> CreateTabBody(const FWorkflowTabSpawnInfo& Info) const override;

protected:
	TWeakPtr<FOptimusEditor> EditorPtr;
};



struct FOptimusEditorCompilerOutputTabSummoner :
	public FWorkflowTabFactory
{
	static const FName TabId;
	
	explicit FOptimusEditorCompilerOutputTabSummoner(TSharedRef<FOptimusEditor> InEditorApp);
	
	TSharedRef<SWidget> CreateTabBody(const FWorkflowTabSpawnInfo& Info) const override;

protected:
	TWeakPtr<FOptimusEditor> EditorPtr;
};



struct FOptimusEditorShaderTextEditorTabSummoner :
	public FWorkflowTabFactory
{
	static const FName TabId;
	
	explicit FOptimusEditorShaderTextEditorTabSummoner(TSharedRef<FOptimusEditor> InEditorApp);

	/** Callback function for spawning the tab */
	virtual TSharedRef<SDockTab> OnSpawnTab(const FSpawnTabArgs& SpawnArgs, TWeakPtr<FTabManager> WeakTabManager) const override;
	
protected:
	TWeakPtr<FOptimusEditor> EditorPtr;
};



