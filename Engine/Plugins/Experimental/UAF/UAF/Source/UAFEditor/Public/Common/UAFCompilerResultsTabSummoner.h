// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "WorkflowOrientedApp/WorkflowTabFactory.h"
#include "IMessageLogListing.h"
#include "UAFCompilationScope.h"


#define UE_API UAFEDITOR_API

class UUAFRigVMAsset;

namespace UE::Workspace
{
	class IWorkspaceEditor;
}

namespace UE::UAF::Editor
{

class SUAFCompilerResultsWidget : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SUAFCompilerResultsWidget) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, const TWeakPtr<UE::Workspace::IWorkspaceEditor>& InWorkspaceEditorWeak);
	virtual ~SUAFCompilerResultsWidget() override;
	
	
	static UE_API TSharedPtr<IMessageLogListing> GetLogListingForWorkspaceEditor(const TWeakPtr<UE::Workspace::IWorkspaceEditor>& InWeakWorkspaceEditor);
	
private:
	static FName GetCompilerResultsListingName(const Workspace::IWorkspaceEditor* InEditor);

	void CreateMessageLog(const TWeakPtr<UE::Workspace::IWorkspaceEditor>& InWorkspaceEditorWeak);

	void HandleMessageTokenClicked(const TSharedRef<IMessageToken>& InToken);

	// Filters a finished compile job to this editor's own assets and renders them.
	void HandleCompileJobBatchFinished(TConstArrayView<UncookedOnly::Compilation::FCompileJobResult> InResults);

	// Renders one results page for the given assets from their durable per-asset store: a job overview line, then per
	// asset a clickable token (with its compile time when known) followed by that asset's messages.
	void RenderCompileResultsPage(TConstArrayView<UUAFRigVMAsset*> InAssets, const TMap<const UUAFRigVMAsset*, double>& InCompileSeconds);

	// This editor's compiler-results listing, scoped per editor (and shared with its StateTree mode) so results and
	// clicks don't fan out across every open editor.
	FName CompilerResultsListingName;
	TSharedPtr<class IMessageLogListing> CompilerResultsListing;
	TSharedPtr<class SWidget> CompilerResults;
	TWeakPtr<UE::Workspace::IWorkspaceEditor> WorkspaceEditorWeak;
	FDelegateHandle OnCompileJobFinishedHandle;
};

struct FUAFCompilerResultsTabSummoner : public FWorkflowTabFactory
{
public:
	FUAFCompilerResultsTabSummoner(TSharedPtr<UE::Workspace::IWorkspaceEditor> InHostingApp);

private:
	// FWorkflowTabFactory interface
	virtual TSharedRef<SWidget> CreateTabBody(const FWorkflowTabSpawnInfo& Info) const override;
	virtual FText GetTabToolTipText(const FWorkflowTabSpawnInfo& Info) const override;

	// The widget this tab spawner wraps
	TSharedPtr<class SUAFCompilerResultsWidget> UAFCompilerResultsWidget;
};

} // end namespace UE::UAF::Editor


#undef UE_API
