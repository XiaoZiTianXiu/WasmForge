// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Common/UAFCompilerResultsTabSummoner.h"

#include "AnimNextRigVMAsset.h"
#include "AnimNextRigVMAssetEditorData.h"
#include "UAFCompilationScope.h"
#include "UncookedOnlyUtils.h"
#include "Common/UAFCompilerMessageNavigation.h"
#include "IAnimNextEditorModule.h"
#include "IWorkspaceEditor.h"
#include "Logging/TokenizedMessage.h"
#include "MessageLogModule.h"
#include "Misc/UObjectToken.h"
#include "Modules/ModuleManager.h"

#define LOCTEXT_NAMESPACE "WorkspaceTabSummoner"

namespace UE::UAF::Editor
{

FName SUAFCompilerResultsWidget::GetCompilerResultsListingName(const UE::Workspace::IWorkspaceEditor* InEditor)
{
	return FName(*FString::Printf(TEXT("AnimNextCompilerResults_%016llx"), static_cast<uint64>(reinterpret_cast<UPTRINT>(InEditor))));
}

TSharedPtr<IMessageLogListing> SUAFCompilerResultsWidget::GetLogListingForWorkspaceEditor(const TWeakPtr<UE::Workspace::IWorkspaceEditor>& InWeakWorkspaceEditor)
{
	if (const TSharedPtr<UE::Workspace::IWorkspaceEditor> SharedWorkspaceEditor = InWeakWorkspaceEditor.Pin())
	{
		const FName CompilerListingName = GetCompilerResultsListingName(SharedWorkspaceEditor.Get());
		
		FMessageLogModule& MessageLogModule = FModuleManager::LoadModuleChecked<FMessageLogModule>("MessageLog");
		if (!MessageLogModule.IsRegisteredLogListing(CompilerListingName))
		{
			FMessageLogInitializationOptions LogInitOptions;
			LogInitOptions.bShowInLogWindow = false;
			LogInitOptions.MaxPageCount = 10;
			MessageLogModule.RegisterLogListing(CompilerListingName, LOCTEXT("CompilerResults", "UAF Compiler Results"), LogInitOptions);
		}

		return MessageLogModule.GetLogListing(CompilerListingName);
	}
	
	return {};
}

// ***************************************************************************

void SUAFCompilerResultsWidget::Construct(const FArguments& InArgs, const TWeakPtr<UE::Workspace::IWorkspaceEditor>& InWorkspaceEditorWeak)
{
	WorkspaceEditorWeak = InWorkspaceEditorWeak;
	CreateMessageLog(InWorkspaceEditorWeak);

	ChildSlot
	[
		SNew(SVerticalBox)

		+SVerticalBox::Slot()
		.FillHeight(1.0)
		.Padding(10.f, 10.f, 10.f, 10.f)
		[
			CompilerResults.ToSharedRef()
		]
	];
}

SUAFCompilerResultsWidget::~SUAFCompilerResultsWidget()
{
	UncookedOnly::Compilation::OnCompileJobBatchFinished().Remove(OnCompileJobFinishedHandle);

	if (CompilerResultsListing.IsValid())
	{
		if (FMessageLogModule* MessageLogModule = static_cast<FMessageLogModule*>(FModuleManager::Get().GetModule("MessageLog")))
		{
			MessageLogModule->UnregisterLogListing(CompilerResultsListing->GetName());
		}
	}
}

void SUAFCompilerResultsWidget::CreateMessageLog(const TWeakPtr<UE::Workspace::IWorkspaceEditor>& InWorkspaceEditorWeak)
{
	if (const TSharedPtr<UE::Workspace::IWorkspaceEditor> WorkspaceEditorShared = InWorkspaceEditorWeak.Pin())
	{
		FMessageLogModule& MessageLogModule = FModuleManager::LoadModuleChecked<FMessageLogModule>("MessageLog");


		CompilerResultsListing = GetLogListingForWorkspaceEditor(WorkspaceEditorShared);
		CompilerResults = MessageLogModule.CreateLogListingWidget(CompilerResultsListing.ToSharedRef());
		CompilerResultsListing->OnMessageTokenClicked().AddSP(this, &SUAFCompilerResultsWidget::HandleMessageTokenClicked);

		// Render this editor's own assets' results when a compile job finishes.
		OnCompileJobFinishedHandle = UncookedOnly::Compilation::OnCompileJobBatchFinished().AddSP(this, &SUAFCompilerResultsWidget::HandleCompileJobBatchFinished);

		// Assets compiled before this tab existed (e.g. the on-open recompile) fire the finished broadcast before this
		// widget subscribes, so render their durable results now from the store.
		TArray<UObject*> OpenedAssets;
		WorkspaceEditorShared->GetOpenedAssetsOfClass(UUAFRigVMAsset::StaticClass(), OpenedAssets);

		TArray<UUAFRigVMAsset*> CompiledAssets;
		for (UObject* OpenedAsset : OpenedAssets)
		{
			UUAFRigVMAsset* Asset = Cast<UUAFRigVMAsset>(OpenedAsset);
			if (Asset == nullptr)
			{
				continue;
			}

			const UUAFRigVMAssetEditorData* EditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData<UUAFRigVMAssetEditorData>(Asset);
			if (EditorData && EditorData->GetLastCompileMessages().Num() > 0)
			{
				CompiledAssets.Add(Asset);
			}
		}

		// No timings on the render-on-open path — the compile that produced these results predates this tab and its
		// (transient) timings are gone.
		RenderCompileResultsPage(CompiledAssets, {});
	}
}

void SUAFCompilerResultsWidget::HandleCompileJobBatchFinished(TConstArrayView<UncookedOnly::Compilation::FCompileJobResult> InResults)
{
	if (!CompilerResultsListing.IsValid())
	{
		return;
	}

	const TSharedPtr<UE::Workspace::IWorkspaceEditor> WorkspaceEditor = WorkspaceEditorWeak.Pin();
	if (!WorkspaceEditor.IsValid())
	{
		return;
	}

	// Restrict to the job's assets THIS editor edits, so each editor's listing holds only its own results. Compare
	// loaded objects by identity (cheap) rather than GetAssets (asset-registry lookups + path-string compares).
	TArray<UObject*> OpenedAssets;
	WorkspaceEditor->GetOpenedAssetsOfClass(UUAFRigVMAsset::StaticClass(), OpenedAssets);

	TArray<UUAFRigVMAsset*> OwnedAssets;
	TMap<const UUAFRigVMAsset*, double> OwnedCompileSeconds;
	for (const UncookedOnly::Compilation::FCompileJobResult& Result : InResults)
	{
		if (Result.Asset != nullptr && OpenedAssets.Contains(Result.Asset))
		{
			OwnedAssets.Add(Result.Asset);
			OwnedCompileSeconds.Add(Result.Asset, Result.CompileSeconds);
		}
	}

	if (OwnedAssets.Num() == 0)
	{
		return;
	}

	RenderCompileResultsPage(OwnedAssets, OwnedCompileSeconds);
}

void SUAFCompilerResultsWidget::RenderCompileResultsPage(TConstArrayView<UUAFRigVMAsset*> InAssets, const TMap<const UUAFRigVMAsset*, double>& InCompileSeconds)
{
	if (!CompilerResultsListing.IsValid() || InAssets.Num() == 0)
	{
		return;
	}

	FNumberFormattingOptions TimeFormat;
	TimeFormat.MaximumFractionalDigits = 2;
	TimeFormat.MinimumFractionalDigits = 0;
	TimeFormat.UseGrouping = false;

	// Reconstruct the job label from this editor's owned subset (mirrors the compile scope's job naming).
	const FText JobName = [&InAssets]() -> FText
	{
		if (InAssets.Num() == 1)
		{
			return FText::Format(LOCTEXT("CompileJobSingle", "Compiling {0}"), FText::FromName(InAssets[0]->GetFName()));
		}

		FString AssetsList;
		for (const UUAFRigVMAsset* Asset : InAssets)
		{
			if (!AssetsList.IsEmpty())
			{
				AssetsList.Append(TEXT(", "));
			}
			AssetsList.Append(Asset->GetName());
		}
		return FText::Format(LOCTEXT("CompileJobMulti", "Compiling ({0})"), FText::FromString(AssetsList));
	}();

	// One page per job (durable render from the per-asset store, so it survives the thread-local compile scope ending).
	CompilerResultsListing->NewPage(FText::Format(LOCTEXT("MessageLogPageFormat", "{0}: {1}"), JobName, FText::AsDateTime(FDateTime::UtcNow())));

	int32 NumErrors = 0;
	int32 NumWarnings = 0;
	for (const UUAFRigVMAsset* Asset : InAssets)
	{
		const UUAFRigVMAssetEditorData* EditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData<UUAFRigVMAssetEditorData>(Asset);
		if (EditorData == nullptr)
		{
			continue;
		}

		for (const TSharedRef<FTokenizedMessage>& Message : EditorData->GetLastCompileMessages())
		{
			const EMessageSeverity::Type Severity = Message->GetSeverity();
			if (Severity == EMessageSeverity::Error)
			{
				++NumErrors;
			}
			else if (Severity == EMessageSeverity::Warning)
			{
				++NumWarnings;
			}
		}
	}

	// Compile times are transient (carried on the finished-job broadcast, not stored), so they show for a live compile
	// but are omitted when re-rendering already-stored results on open.
	const bool bHasTimings = InCompileSeconds.Num() > 0;
	double TotalSeconds = 0.0;
	for (const TPair<const UUAFRigVMAsset*, double>& CompileSeconds : InCompileSeconds)
	{
		TotalSeconds += CompileSeconds.Value;
	}

	FFormatNamedArguments JobArgs;
	JobArgs.Add(TEXT("JobName"), JobName);
	JobArgs.Add(TEXT("NumErrors"), NumErrors);
	JobArgs.Add(TEXT("NumWarnings"), NumWarnings);
	JobArgs.Add(TEXT("NumAssets"), InAssets.Num());
	JobArgs.Add(TEXT("CompileTimeMs"), FText::AsNumber(TotalSeconds * 1000.0, &TimeFormat));

	FText StatusText;
	if (NumErrors > 0)
	{
		StatusText = FText::Format(LOCTEXT("CompileFailed", "[{JobName}] compilation has failed. {NumErrors} {NumErrors}|plural(one=Error,other=Errors), {NumWarnings} {NumWarnings}|plural(one=Warning,other=Warnings)"), JobArgs);
	}
	else if (NumWarnings > 0)
	{
		StatusText = FText::Format(LOCTEXT("CompileWarning", "[{JobName}] compilation was successful. {NumWarnings} {NumWarnings}|plural(one=Warning,other=Warnings)"), JobArgs);
	}
	else
	{
		StatusText = FText::Format(LOCTEXT("CompileSuccess", "[{JobName}] compilation was successful!"), JobArgs);
	}

	JobArgs.Add(TEXT("Status"), StatusText);
	const FText JobOverViewMessage = bHasTimings
		? FText::Format(LOCTEXT("JobOverviewTimed", "{Status} [{NumAssets} {NumAssets}|plural(one=asset,other=assets) in {CompileTimeMs} ms]"), JobArgs)
		: FText::Format(LOCTEXT("JobOverviewUntimed", "{Status} [{NumAssets} {NumAssets}|plural(one=asset,other=assets)]"), JobArgs);
	CompilerResultsListing->AddMessage(FTokenizedMessage::Create(EMessageSeverity::Info, JobOverViewMessage));

	const int32 AssetMessageIndentationLevel = InAssets.Num() == 1 ? 0 : 1;
	for (UUAFRigVMAsset* Asset : InAssets)
	{
		const UUAFRigVMAssetEditorData* EditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData<UUAFRigVMAssetEditorData>(Asset);
		if (EditorData == nullptr)
		{
			continue;
		}

		TSharedRef<FTokenizedMessage> AssetMessage = FTokenizedMessage::Create(EMessageSeverity::Info);
		AssetMessage->AddToken(FUObjectToken::Create(Asset));
		if (const double* CompileSeconds = InCompileSeconds.Find(Asset))
		{
			AssetMessage->AddText(FText::Format(LOCTEXT("AssetCompileTimeFormat", "in {0} ms."), FText::AsNumber(*CompileSeconds * 1000.0, &TimeFormat)));
		}
		AssetMessage->SetIndentationLevel(AssetMessageIndentationLevel);
		CompilerResultsListing->AddMessage(AssetMessage);

		for (const TSharedRef<FTokenizedMessage>& Message : EditorData->GetLastCompileMessages())
		{
			Message->SetIndentationLevel(AssetMessageIndentationLevel + 1);
			CompilerResultsListing->AddMessage(Message);
		}
	}
}

void SUAFCompilerResultsWidget::HandleMessageTokenClicked(const TSharedRef<IMessageToken>& InToken)
{
	if(const TSharedPtr<UE::Workspace::IWorkspaceEditor> WorkspaceEditor = WorkspaceEditorWeak.Pin())
	{
		NavigateToMessageToken(WorkspaceEditor.ToSharedRef(), InToken);
	}
}

// ***************************************************************************

FUAFCompilerResultsTabSummoner::FUAFCompilerResultsTabSummoner(TSharedPtr<UE::Workspace::IWorkspaceEditor> InHostingApp)
	: FWorkflowTabFactory(UE::UAF::Editor::CompilerResultsTabName, StaticCastSharedPtr<FAssetEditorToolkit>(InHostingApp))
{
	TabLabel = LOCTEXT("UAFCompilerResultsTabLabel", "Compiler Results");
	TabIcon = FSlateIcon("EditorStyle", "LevelEditor.Tabs.Outliner");
	ViewMenuDescription = LOCTEXT("UAFCompilerResultsTabMenuDescription", "Compiler Results");
	ViewMenuTooltip = LOCTEXT("UAFCompilerResultsTabToolTip", "Shows the Compiler Results tab.");
	bIsSingleton = true;

	UAFCompilerResultsWidget = SNew(SUAFCompilerResultsWidget, InHostingApp.ToWeakPtr());
}

TSharedRef<SWidget> FUAFCompilerResultsTabSummoner::CreateTabBody(const FWorkflowTabSpawnInfo& Info) const
{
	return UAFCompilerResultsWidget.ToSharedRef();
}

FText FUAFCompilerResultsTabSummoner::GetTabToolTipText(const FWorkflowTabSpawnInfo& Info) const
{
	return ViewMenuTooltip;
}

} // end namespace UE::UAF::Editor

#undef LOCTEXT_NAMESPACE
