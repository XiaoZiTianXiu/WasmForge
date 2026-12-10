// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimNextWorkspaceState.h"
#include "EdMode.h"
#include "IAssetCompilationHandler.h"
#include "Component/AnimNextComponent.h"

#include "AnimNextWorkspaceEditorMode.generated.h"

class UAnimNextWorkspaceSchema;
class UUAFRigVMAssetEditorData;
class URigVM;
class URigVMGraph;
class SDockTab;
struct FRigVMExtendedExecuteContext;
enum class ERigVMGraphNotifType : uint8;

namespace UE::Workspace
{
struct FWorkspaceDocument;
class IWorkspaceEditor;
}

namespace UE::UAF::Editor
{
	struct FDebugObjectIdentifier;
	class FAssetWizard;
	class FCompileResultsStatusBar;
	class FRewindDebuggerWorkspaceExtension;
	class IDebugObjectSelector;
	class SDebugObjectSelector;
}

UCLASS(MinimalAPI, Transient)
class UAnimNextWorkspaceEditorMode : public UEdMode
{
	GENERATED_BODY()

public:
	const static UAFEDITOR_API FEditorModeID EM_AnimNextWorkspace;

	UAnimNextWorkspaceEditorMode();

	// Get the current compilation status
	UE::UAF::Editor::ECompileStatus GetLatestCompileStatus() const { return CompileStatus; }

	// Get the currently stored workspace state
	const FAnimNextWorkspaceState& GetState() const { return State; } 

	TSharedPtr<UE::UAF::Editor::FRewindDebuggerWorkspaceExtension> GetRewindDebuggerExtension();

	UAFEDITOR_API TSharedPtr<UE::UAF::Editor::IDebugObjectSelector> GetDebugObjectSelector();

	// Selects the debug object with the supplied trace id, if it is one of the selectable candidates.
	// Returns whether it was found.
	bool SetDebugObjectByTraceId(uint64 InTraceId);

	bool IsAutoCompileChecked() const;

private:
	// UEdMode interface
	virtual bool IsCompatibleWith(FEditorModeID OtherModeID) const override { return true; }
	virtual void Enter() override;
	virtual void Exit() override;
	virtual void BindCommands() override;
	virtual bool UsesToolkits() const override { return false; }
	void HandleCompile();
	bool CanCompile() const;
	void HandleAutoCompile();

	// Updates the compile status. Scans all opened assets in the workspace.
	void UpdateCompileStatus();

	// Handle an asset in the workspace getting compiled 
	void HandleRigVMCompiledEvent(UObject* InAsset, URigVM* InVM, FRigVMExtendedExecuteContext& InExtendedExecuteContext);

	// Handle an asset getting modified
	void HandleRigVMModifiedEvent(ERigVMGraphNotifType InType, URigVMGraph* InGraph, UObject* InSubject, TWeakObjectPtr<UUAFRigVMAssetEditorData> WeakEditorData);

	// Handle the document focus changing
	void HandleFocusedDocumentChanged(const UE::Workspace::FWorkspaceDocument& InDocument);

	TSharedPtr<UE::Workspace::IWorkspaceEditor> GetWorkspaceEditor() const;

	// Lazily construct an asset compiler for the supplied asset
	TSharedPtr<UE::UAF::Editor::IAssetCompilationHandler> GetAssetCompiler(UObject* InAsset);

	void GetDebugObjects(TArray<UE::UAF::Editor::FDebugObjectIdentifier>& OutObjects);

	// Tracks which workspace the user last interacted with, so workspaces opened from it can inherit its debug target
	void HandleActiveTabChanged(TSharedPtr<SDockTab> InNewlyActiveTab, TSharedPtr<SDockTab> InPreviouslyActiveTab);

	friend UAnimNextWorkspaceSchema;
	friend UE::UAF::Editor::FAssetWizard;

	FAnimNextWorkspaceState State;

	// Asset compilers for all current assets 
	TMap<FObjectKey, TSharedRef<UE::UAF::Editor::IAssetCompilationHandler>> AssetCompilers;

	// All assets that we are currently tracking for compilation status
	TSet<TObjectKey<UObject>> WeakAssets;

	// Current compilation status
	UE::UAF::Editor::ECompileStatus CompileStatus = UE::UAF::Editor::ECompileStatus::Unknown;

	// Reports compile errors and warnings on the workspace editor's status bar
	TSharedPtr<UE::UAF::Editor::FCompileResultsStatusBar> CompileResultsStatusBar;

	TSharedPtr<UE::UAF::Editor::FRewindDebuggerWorkspaceExtension> RewindDebuggerExtension;

	TSharedPtr<UE::UAF::Editor::SDebugObjectSelector> DebugObjectSelector;

	FDelegateHandle ActiveTabChangedHandle;

	// UAF browser status bar widget, used to store a custom drawer next to the content browser
	TSharedPtr<SWidget> UAFBrowserStatusbarWidget = nullptr;
};
