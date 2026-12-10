// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Workspace/UAFCompileResultsStatusBar.h"

#include "AnimNextRigVMAsset.h"
#include "Editor.h"
#include "Framework/Docking/TabManager.h"
#include "IAnimNextEditorModule.h"
#include "IWorkspaceEditor.h"
#include "Styling/AppStyle.h"
#include "Toolkits/IToolkitHost.h"
#include "Widgets/Docking/SDockTab.h"

#define LOCTEXT_NAMESPACE "UAFCompileResultsStatusBar"

namespace UE::UAF::Editor
{

TSharedRef<FCompileResultsStatusBar> FCompileResultsStatusBar::Create(const TSharedRef<Workspace::IWorkspaceEditor>& InWorkspaceEditor, FOnGetAssetCompilationHandler InGetAssetCompilationHandler)
{
	// Wiring happens outside the constructor because both the delegates and the message attributes bind through AsShared()
	TSharedRef<FCompileResultsStatusBar> CompileResultsStatusBar = MakeShareable(new FCompileResultsStatusBar(InWorkspaceEditor, MoveTemp(InGetAssetCompilationHandler)));

	CompileResultsStatusBar->CompileJobBatchFinishedHandle = UncookedOnly::Compilation::OnCompileJobBatchFinished().AddSP(CompileResultsStatusBar, &FCompileResultsStatusBar::HandleCompileJobBatchFinished);

	return CompileResultsStatusBar;
}

FCompileResultsStatusBar::FCompileResultsStatusBar(const TSharedRef<Workspace::IWorkspaceEditor>& InWorkspaceEditor, FOnGetAssetCompilationHandler InGetAssetCompilationHandler)
	: WeakWorkspaceEditor(InWorkspaceEditor)
	, GetAssetCompilationHandler(MoveTemp(InGetAssetCompilationHandler))
{
}

FCompileResultsStatusBar::~FCompileResultsStatusBar()
{
	UncookedOnly::Compilation::OnCompileJobBatchFinished().Remove(CompileJobBatchFinishedHandle);

	RemoveMessage();
}

void FCompileResultsStatusBar::HandleCompileJobBatchFinished(TConstArrayView<UncookedOnly::Compilation::FCompileJobResult> InResults)
{
	TSharedPtr<Workspace::IWorkspaceEditor> WorkspaceEditor = WeakWorkspaceEditor.Pin();
	if(!WorkspaceEditor.IsValid())
	{
		return;
	}

	if(!GetAssetCompilationHandler.IsBound())
	{
		return;
	}

	TArray<UObject*> OpenedAssets;
	WorkspaceEditor->GetOpenedAssets(OpenedAssets);

	// A job holding none of this workspace's assets belongs to another editor, so leave what we already report alone.
	// Assets are compared by identity rather than by asset path.
	const bool bJobTouchedThisWorkspace = [&InResults, &OpenedAssets]() -> bool
	{
		for(const UncookedOnly::Compilation::FCompileJobResult& Result : InResults)
		{
			if(Result.Asset != nullptr && OpenedAssets.Contains(Result.Asset))
			{
				return true;
			}
		}
		return false;
	}();

	if(!bJobTouchedThisWorkspace)
	{
		return;
	}

	// Each asset reports its own result through its compilation handler, so how a given type compiles stays out of here
	const TMap<const UObject*, FCompilationResult> ResultsByAsset = [this, &WorkspaceEditor, &OpenedAssets]()
	{
		TMap<const UObject*, FCompilationResult> Found;
		for(UObject* Asset : OpenedAssets)
		{
			TSharedPtr<IAssetCompilationHandler> Handler = GetAssetCompilationHandler.Execute(Asset);
			if(!Handler.IsValid())
			{
				continue;
			}

			FCompilationResult Result = Handler->GetCompilationResult(WorkspaceEditor.ToSharedRef(), Asset);

			// A severity with no message behind it counts as one of its kind. Checked per severity rather than against
			// the total, or an asset reporting an error without messages would be reported as whatever it did count.
			if(Result.NumErrors == 0 && Result.Status == ECompileStatus::Error)
			{
				Result.NumErrors = 1;
			}
			else if(Result.NumWarnings == 0 && Result.Status == ECompileStatus::Warning)
			{
				Result.NumWarnings = 1;
			}

			if(Result.TotalIssues() > 0)
			{
				Found.Add(Asset, Result);
			}
		}
		return Found;
	}();

	NumErrors = 0;
	NumWarnings = 0;
	for(const TPair<const UObject*, FCompilationResult>& AssetResult : ResultsByAsset)
	{
		NumErrors += AssetResult.Value.NumErrors;
		NumWarnings += AssetResult.Value.NumWarnings;
	}

	// One asset carrying the issues is worth naming, several are only worth counting
	AssetName = ResultsByAsset.Num() == 1 ? FText::FromName(ResultsByAsset.CreateConstIterator()->Key->GetFName()) : FText::Format(LOCTEXT("MultipleAssets", "{0} assets"), ResultsByAsset.Num());

	RefreshMessage();

	// Show compiler results tab in case the user has it open but backgrounded
	if(NumErrors + NumWarnings > 0)
	{
		TSharedPtr<FTabManager> TabManager = WorkspaceEditor->GetTabManager();
		TSharedPtr<SDockTab> OwnerTab = TabManager->GetOwnerTab();

		// Drawing attention activates the owning major tab, so only do it while this editor is the one being looked at
		if(OwnerTab.IsValid() && OwnerTab->IsForeground())
		{
			if(TSharedPtr<SDockTab> CompilerResultsTab = TabManager->FindExistingLiveTab(FTabId(CompilerResultsTabName)))
			{
				TabManager->DrawAttention(CompilerResultsTab.ToSharedRef());
			}
		}
	}
}

void FCompileResultsStatusBar::RefreshMessage()
{
	// The status bar only ever shows the top of its message stack, so an empty message of ours would mask whatever
	// else is on there. Nothing to report means nothing pushed.
	if(NumErrors + NumWarnings == 0)
	{
		RemoveMessage();
		return;
	}

	// Already pushed messages report through attributes, so they stay current without being replaced
	if(MessageHandle.IsValid())
	{
		return;
	}

	TSharedPtr<Workspace::IWorkspaceEditor> WorkspaceEditor = WeakWorkspaceEditor.Pin();
	if(!WorkspaceEditor.IsValid() || !WorkspaceEditor->IsHosted())
	{
		return;
	}

	// The message reports through attributes, so this single push keeps reporting every subsequent compile
	const FName BarName = WorkspaceEditor->GetToolkitHost()->GetStatusBarName();
	FStatusBarMessageHandle NewHandle = GEditor->GetEditorSubsystem<UStatusBarSubsystem>()->PushStatusBarMessage(BarName,
		MakeAttributeSP(this, &FCompileResultsStatusBar::GetMessageText),
		TAttribute<FText>(),
		MakeAttributeSP(this, &FCompileResultsStatusBar::GetMessageIcon),
		FSlateColor(FLinearColor::White),
		FSimpleDelegate::CreateSP(this, &FCompileResultsStatusBar::HandleMessageClicked));

	// An editor still building its layout has no status bar to push to yet, so this is retried on the next compile
	if(NewHandle.IsValid())
	{
		MessageHandle = NewHandle;
		StatusBarName = BarName;
	}
}

void FCompileResultsStatusBar::RemoveMessage()
{
	if(MessageHandle.IsValid() && GEditor)
	{
		GEditor->GetEditorSubsystem<UStatusBarSubsystem>()->PopStatusBarMessage(StatusBarName, MessageHandle);
	}

	MessageHandle.Reset();
	StatusBarName = NAME_None;
}

FText FCompileResultsStatusBar::GetMessageText() const
{
	if(NumErrors == 0 && NumWarnings == 0)
	{
		return FText::GetEmpty();
	}

	FFormatNamedArguments CountArgs;
	CountArgs.Add(TEXT("NumWarnings"), NumWarnings);
	CountArgs.Add(TEXT("NumErrors"), NumErrors);

	const FText Counts = [this, &CountArgs]()
	{
		if(NumWarnings > 0 && NumErrors > 0)
		{
			return FText::Format(LOCTEXT("WarningsAndErrors", "{NumWarnings} {NumWarnings}|plural(one=warning,other=warnings) and {NumErrors} {NumErrors}|plural(one=error,other=errors)"), CountArgs);
		}

		if(NumWarnings > 0)
		{
			return FText::Format(LOCTEXT("WarningsOnly", "{NumWarnings} {NumWarnings}|plural(one=warning,other=warnings)"), CountArgs);
		}

		return FText::Format(LOCTEXT("ErrorsOnly", "{NumErrors} {NumErrors}|plural(one=error,other=errors)"), CountArgs);
	}();

	return FText::Format(LOCTEXT("Compilation", "Compilation of {0} had {1}"), AssetName, Counts);
}

const FSlateBrush* FCompileResultsStatusBar::GetMessageIcon() const
{
	static const FName ErrorIcon("Icons.ErrorWithColor");
	static const FName WarningIcon("Icons.WarningWithColor");
	return FAppStyle::Get().GetBrush(NumErrors > 0 ? ErrorIcon : WarningIcon);
}

void FCompileResultsStatusBar::HandleMessageClicked()
{
	if(TSharedPtr<Workspace::IWorkspaceEditor> WorkspaceEditor = WeakWorkspaceEditor.Pin())
	{
		WorkspaceEditor->GetTabManager()->TryInvokeTab(FTabId(CompilerResultsTabName));
	}
}

}

#undef LOCTEXT_NAMESPACE
