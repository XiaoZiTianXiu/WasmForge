// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "IAssetCompilationHandler.h"
#include "StatusBarSubsystem.h"
#include "UAFCompilationScope.h"

struct FSlateBrush;

namespace UE::Workspace
{
	class IWorkspaceEditor;
}

namespace UE::UAF::Editor
{

// Returns the compilation handler for an asset, or null if it has none
using FOnGetAssetCompilationHandler = TDelegate<TSharedPtr<IAssetCompilationHandler>(UObject*)>;

// Reports how many errors and warnings the last compile produced on the workspace editor's status bar, nothing at all
// for a clean one. Clicking opens the compiler results; an already-open one is brought to the front by any issue, and
// only a compile the user asked for opens it unprompted.
class FCompileResultsStatusBar : public TSharedFromThis<FCompileResultsStatusBar>
{
public:
	static TSharedRef<FCompileResultsStatusBar> Create(const TSharedRef<Workspace::IWorkspaceEditor>& InWorkspaceEditor, FOnGetAssetCompilationHandler InGetAssetCompilationHandler);

	~FCompileResultsStatusBar();

private:
	FCompileResultsStatusBar(const TSharedRef<Workspace::IWorkspaceEditor>& InWorkspaceEditor, FOnGetAssetCompilationHandler InGetAssetCompilationHandler);

	void HandleCompileJobBatchFinished(TConstArrayView<UncookedOnly::Compilation::FCompileJobResult> InResults);

	void RefreshMessage();
	void RemoveMessage();

	FText GetMessageText() const;
	const FSlateBrush* GetMessageIcon() const;
	void HandleMessageClicked();

	TWeakPtr<Workspace::IWorkspaceEditor> WeakWorkspaceEditor;
	FOnGetAssetCompilationHandler GetAssetCompilationHandler;

	// The pushed message and the bar it went to, cached so it can be popped without the toolkit host still being alive
	FStatusBarMessageHandle MessageHandle;
	FName StatusBarName;

	FDelegateHandle CompileJobBatchFinishedHandle;

	int32 NumErrors = 0;
	int32 NumWarnings = 0;

	// Names the asset the last compile job covered, or counts them when it covered several
	FText AssetName;
};

}
