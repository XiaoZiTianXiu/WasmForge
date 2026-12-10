// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Workspace/AnimNextWorkspaceEditorMode.h"

#include "AnimNextEditorModule.h"
#include "AnimNextRigVMAsset.h"
#include "AnimNextRigVMAssetEditorData.h"
#include "UAFCompilationScope.h"
#include "Component/AnimNextComponent.h"
#include "Common/UAFBrowserTabSummoner.h"
#include "ContextObjectStore.h"
#include "EditorModeManager.h"
#include "Framework/Docking/TabManager.h"
#include "HAL/IConsoleManager.h"
#include "IAnimNextEditorModule.h"
#include "IAssetCompilationHandler.h"
#include "Workspace/UAFCompileResultsStatusBar.h"
#include "InteractiveToolManager.h"
#include "IWorkspaceEditor.h"
#include "IWorkspaceEditorModule.h"
#include "Modules/ModuleManager.h"
#include "RigVMCommands.h"
#include "Toolkits/AssetEditorToolkitMenuContext.h"
#include "Toolkits/BaseToolkit.h"
#include "ToolMenus.h"
#include "Tools/EdModeInteractiveToolsContext.h"
#include "UAF/Workspace/RewindDebuggerExtension.h"
#include "UAF/Workspace/SDebugObjectSelector.h"
#include "UObject/UObjectIterator.h"
#include "UncookedOnlyUtils.h"
#include "WidgetDrawerConfig.h"
#include "Widgets/Docking/SDockTab.h"
#include "IRewindDebugger.h"
#include "TraceServices/Model/AnalysisSession.h"
#include "IGameplayProvider.h"
#include "Common/ProviderLock.h"
#include "ObjectTrace.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AnimNextWorkspaceEditorMode)

#define LOCTEXT_NAMESPACE "AnimNextWorkspaceEditorMode"

const FEditorModeID UAnimNextWorkspaceEditorMode::EM_AnimNextWorkspace("AnimNextWorkspace");

namespace UE::UAF::Editor::Private
{
	static TWeakObjectPtr<UAnimNextWorkspaceEditorMode> GLastActiveWorkspaceMode;
	
	// This function is temporarily duplicated in Chooser.cpp
	static FString GetDebugTargetName(const UObject* Object)
	{
		FString DebugName = Object->GetName();
		if (UObject* Outer = Object->GetTypedOuter(AActor::StaticClass()))
		{
			DebugName += " in " + Outer->GetName();					
		}

		if (UWorld* World = Object->GetWorld())
		{
			if (World->IsPreviewWorld())
			{
				DebugName += " (Preview)";
			}
			else if (World->GetNetMode() == ENetMode::NM_DedicatedServer)
			{
				DebugName += " (Server)";
			}
			else if (World->GetNetMode() == ENetMode::NM_Client)
			{
				DebugName += FString(" (Client ") + FString::FromInt(World->GetOutermost()->GetPIEInstanceID()) + ")";
			}
		}
		
		return DebugName;
	}	
	
	// This function is temporarily duplicated in RewindDebuggerChooser.cpp
	FString GetDebugTargetName(uint64 ObjectId)
	{
		FString DebugName;
	
		if (IRewindDebugger* RewindDebugger = IRewindDebugger::Instance())
		{
			if (const TraceServices::IAnalysisSession* Session = RewindDebugger->GetAnalysisSession())
			{
				if (const IGameplayProvider* GameplayProvider = Session->ReadProvider<IGameplayProvider>("GameplayProvider"))
				{
					TraceServices::FProviderReadScopeLock ProviderReadScope(*GameplayProvider);
	
					const FObjectInfo& ContextObjectInfo = GameplayProvider->GetObjectInfo(ObjectId);
					DebugName = ContextObjectInfo.Name;

					if (const FObjectInfo* ActorInfo = RewindDebugger->FindTypedOuterInfo<AActor>(GameplayProvider, ObjectId))
					{
						DebugName += " in " + FString(ActorInfo->Name);
					}

					if (const FWorldInfo* WorldInfo = GameplayProvider->FindWorldInfoFromObject(ObjectId))
					{
						const FObjectInfo& WorldObjectInfo = GameplayProvider->GetObjectInfo(WorldInfo->Id);
						
						if (WorldInfo->Type == FWorldInfo::EType::EditorPreview)
						{
							DebugName += " (Preview)";
						}
						else if (WorldInfo->NetMode == FWorldInfo::ENetMode::DedicatedServer)
						{
							DebugName += " (Server)";
						}
						else if (WorldInfo->NetMode == FWorldInfo::ENetMode::Client)
						{
							DebugName += FString(" (Client ") + FString::FromInt(WorldInfo->PIEInstanceId) + ")";
						}
					}
				}
			}
		}
		return DebugName;
	}
}

UAnimNextWorkspaceEditorMode::UAnimNextWorkspaceEditorMode()
{
	Info = FEditorModeInfo(UAnimNextWorkspaceEditorMode::EM_AnimNextWorkspace,
		LOCTEXT("AnimNextWorkspaceEditorModeName", "AnimNextWorkspaceEditorMode"),
		FSlateIcon(),
		false);
}

void UAnimNextWorkspaceEditorMode::Enter()
{
	Super::Enter();
	
	TSharedPtr<UE::Workspace::IWorkspaceEditor> WorkspaceEditor = GetWorkspaceEditor();
	if(!WorkspaceEditor.IsValid())
	{
		return;
	}
	
	WorkspaceEditor->OnFocusedDocumentChanged().AddUObject(this, &UAnimNextWorkspaceEditorMode::HandleFocusedDocumentChanged);

	TArray<UObject*> Assets;
	WorkspaceEditor->GetOpenedAssets<UUAFRigVMAsset>(Assets);
	for(UObject* Asset : Assets)
	{
		UUAFRigVMAsset* AnimNextRigVMAsset = static_cast<UUAFRigVMAsset*>(Asset);
		UUAFRigVMAssetEditorData* EditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData<UUAFRigVMAssetEditorData>(AnimNextRigVMAsset);

		TWeakObjectPtr<UUAFRigVMAssetEditorData> WeakEditorData = EditorData;
		EditorData->RigVMCompiledEvent.RemoveAll(this);
		EditorData->RigVMCompiledEvent.AddUObject(this, &UAnimNextWorkspaceEditorMode::HandleRigVMCompiledEvent);
		EditorData->RigVMGraphModifiedEvent.RemoveAll(this);
		EditorData->RigVMGraphModifiedEvent.AddUObject(this, &UAnimNextWorkspaceEditorMode::HandleRigVMModifiedEvent, WeakEditorData);
		EditorData->RecompileRequiredChangedEvent.RemoveAll(this);
		EditorData->RecompileRequiredChangedEvent.AddUObject(this, &UAnimNextWorkspaceEditorMode::UpdateCompileStatus);

		WeakAssets.Add(Asset);
	}

	// Add UAF Browser Drawer
	IConsoleVariable* EnableUAFBrowserCVar = IConsoleManager::Get().FindConsoleVariable(TEXT("a.UAF.EnableUAFBrowser"));
	if (EnableUAFBrowserCVar && EnableUAFBrowserCVar->GetBool())
	{
		using namespace UE::UAF::Editor;

		FWidgetDrawerConfig UAFDrawer(FUAFBrowserTabSummoner::StatusBarSystemDrawerID);
		TWeakPtr<UE::Workspace::IWorkspaceEditor> WeakEditor = WorkspaceEditor;

		if (!UAFBrowserStatusbarWidget)
		{
			FUAFBrowserTabSummoner UAFBrowserTabSummoner(WorkspaceEditor, ETabState::StatusbarTab, FUAFBrowserTabSummoner::DrawerTabID, LOCTEXT("UAFBrowserDrawerLabel", "UAF Browser (Drawer)"));
			FWorkflowTabSpawnInfo SpawnInfo;
			UAFBrowserStatusbarWidget = UAFBrowserTabSummoner.CreateTabBody(SpawnInfo);
		}

		TWeakPtr<SWidget> WeakUAFBrowserStatusbarWidget = UAFBrowserStatusbarWidget;
		UAFDrawer.GetDrawerContentDelegate.BindLambda([WeakEditor, WeakUAFBrowserStatusbarWidget]()
		{
			if (TSharedPtr<UE::Workspace::IWorkspaceEditor> EditorPtr = WeakEditor.Pin())
			{
				if (TSharedPtr<SWidget> UAFBrowserStatusbarWidgetPinned = WeakUAFBrowserStatusbarWidget.Pin())
				{
					return UAFBrowserStatusbarWidgetPinned.ToSharedRef();
				}
			}

			return SNullWidget::NullWidget;
		});
		UAFDrawer.OnDrawerOpenedDelegate.BindLambda([WeakEditor](FName StatusBarWithDrawerName)
		{
			// @TODO: DarenC - Find best focus targets, these have issues dismissing via hotkey, but without these we have issues dismissing via click
			//if (TSharedPtr<UE::Workspace::IWorkspaceEditor> EditorPtr = WeakEditor.Pin())
			//{
			//	FSlateApplication::Get().SetUserFocus(FSlateApplication::Get().GetUserIndexForKeyboard(), EditorPtr->GetExternalEditorWidget(FUAFBrowserTabSummoner::StatusBarSystemDrawerID));
			//}
		});
		UAFDrawer.OnDrawerDismissedDelegate.BindLambda([WeakEditor](const TSharedPtr<SWidget>& NewlyFocusedWidget)
		{
			// @TODO: DarenC - Find best focus targets, these have issues dismissing via hotkey, but without these we have issues dismissing via click
			//if (TSharedPtr<UE::Workspace::IWorkspaceEditor> EditorPtr = WeakEditor.Pin())
			//{
			//	FSlateApplication::Get().SetUserFocus(FSlateApplication::Get().GetUserIndexForKeyboard(), EditorPtr->GetDetailsView());
			//}
		});
		UAFDrawer.ButtonText = LOCTEXT("StatusBar_UAFBrowser", "UAF Browser");
		UAFDrawer.ToolTipText = LOCTEXT("StatusBar_UAFBrowserToolTip", "Opens UAF Browser (Ctrl+Shift+Space).");
				
		// @TODO: DarenC - temp, see if we have real icon
		UAFDrawer.Icon = FAppStyle::Get().GetBrush("ContentBrowser.TabIcon");
		WorkspaceEditor->RegisterDrawer(MoveTemp(UAFDrawer), 1);
	}

	CompileResultsStatusBar = UE::UAF::Editor::FCompileResultsStatusBar::Create(WorkspaceEditor.ToSharedRef(), UE::UAF::Editor::FOnGetAssetCompilationHandler::CreateUObject(this, &UAnimNextWorkspaceEditorMode::GetAssetCompiler));

	UpdateCompileStatus();
	
	RewindDebuggerExtension = MakeShared<UE::UAF::Editor::FRewindDebuggerWorkspaceExtension>();
	IModularFeatures::Get().RegisterModularFeature(IRewindDebuggerExtension::ModularFeatureName, RewindDebuggerExtension.Get());
	
	DebugObjectSelector = SNew(UE::UAF::Editor::SDebugObjectSelector)
		.GetDebugObjects_UObject(this, &UAnimNextWorkspaceEditorMode::GetDebugObjects);

	// A workspace opened by clicking through from another one starts out debugging the same target
	UAnimNextWorkspaceEditorMode* LastActiveWorkspaceMode = UE::UAF::Editor::Private::GLastActiveWorkspaceMode.Get();
	if (LastActiveWorkspaceMode && LastActiveWorkspaceMode != this && LastActiveWorkspaceMode->DebugObjectSelector.IsValid())
	{
		DebugObjectSelector->SetDebugObject(LastActiveWorkspaceMode->DebugObjectSelector->GetDebugObject());
	}
	UE::UAF::Editor::Private::GLastActiveWorkspaceMode = this;

	ActiveTabChangedHandle = FGlobalTabmanager::Get()->OnActiveTabChanged_Subscribe(FOnActiveTabChanged::FDelegate::CreateUObject(this, &UAnimNextWorkspaceEditorMode::HandleActiveTabChanged));

	const FName ToolbarName = WorkspaceEditor->GetToolMenuToolbarName();
	if (UToolMenu* Menu = UToolMenus::Get()->ExtendMenu(ToolbarName))
	{
		// The toolbar menu is shared by every workspace editor, so the entry has to resolve the selector belonging to
		// the workspace generating it rather than holding a single widget
		if (Menu->FindSection("Debug") == nullptr)
		{
			FToolMenuSection& DebugSection = Menu->AddSection("Debug", FText::GetEmpty(), FToolMenuInsert("WorkspaceOperations", EToolMenuInsertType::After));
			DebugSection.AddDynamicEntry("DebugObjectSelector", FNewToolMenuSectionDelegate::CreateLambda([](FToolMenuSection& InSection)
			{
				const UAssetEditorToolkitMenuContext* Context = InSection.FindContext<UAssetEditorToolkitMenuContext>();
				const TSharedPtr<FAssetEditorToolkit> Toolkit = Context ? Context->Toolkit.Pin() : nullptr;
				if (!Toolkit.IsValid())
				{
					return;
				}

				const UAnimNextWorkspaceEditorMode* EditorMode = Cast<UAnimNextWorkspaceEditorMode>(Toolkit->GetEditorModeManager().GetActiveScriptableMode(UAnimNextWorkspaceEditorMode::EM_AnimNextWorkspace));
				if (EditorMode && EditorMode->DebugObjectSelector.IsValid())
				{
					InSection.AddEntry(FToolMenuEntry::InitWidget("DebugObjectSelector", EditorMode->DebugObjectSelector.ToSharedRef(), FText::GetEmpty(), true, false, true));
				}
			}));
		}
	}

	// This workspace's toolbar may have been generated before the mode was active
	UToolMenus::Get()->RefreshMenuWidget(ToolbarName);
}

void UAnimNextWorkspaceEditorMode::Exit()
{
	TSharedPtr<UE::Workspace::IWorkspaceEditor> WorkspaceEditor = GetWorkspaceEditor();
	if(WorkspaceEditor.IsValid())
	{
		WorkspaceEditor->OnFocusedDocumentChanged().RemoveAll(this);

		const TSharedRef<FUICommandList>& CommandList = WorkspaceEditor->GetToolkitCommands();
		const UE::UAF::FRigVMCommands& RigVMCommands = UE::UAF::FRigVMCommands::Get();
		CommandList->UnmapAction(RigVMCommands.Compile);
		CommandList->UnmapAction(RigVMCommands.AutoCompile);

	}

	FGlobalTabmanager::Get()->OnActiveTabChanged_Unsubscribe(ActiveTabChangedHandle);
	ActiveTabChangedHandle.Reset();

	if (UE::UAF::Editor::Private::GLastActiveWorkspaceMode == this)
	{
		UE::UAF::Editor::Private::GLastActiveWorkspaceMode.Reset();
	}

	// The shared toolbar section stays registered for other workspaces; it skips any workspace without an active mode
	DebugObjectSelector.Reset();
	if (WorkspaceEditor.IsValid())
	{
		UToolMenus::Get()->RefreshMenuWidget(WorkspaceEditor->GetToolMenuToolbarName());
	}

	Super::Exit();

	CompileResultsStatusBar.Reset();

	for (TPair<FObjectKey, TSharedRef<UE::UAF::Editor::IAssetCompilationHandler>>& AssetCompiler : AssetCompilers)
	{
		TSharedRef<UE::UAF::Editor::IAssetCompilationHandler> AssetCompilerRef = AssetCompiler.Value;
		AssetCompilerRef->OnCompileStatusChanged().Unbind();
	}

	AssetCompilers.Reset();

	for(TObjectKey<UObject> Asset : WeakAssets)
	{
		UUAFRigVMAsset* AnimNextRigVMAsset = Cast<UUAFRigVMAsset>(Asset.ResolveObjectPtr());
		if(AnimNextRigVMAsset == nullptr)
		{
			continue;;
		}
		
		UUAFRigVMAssetEditorData* EditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData<UUAFRigVMAssetEditorData>(AnimNextRigVMAsset);

		EditorData->RigVMCompiledEvent.RemoveAll(this);
		EditorData->RigVMGraphModifiedEvent.RemoveAll(this);
		EditorData->RecompileRequiredChangedEvent.RemoveAll(this);
	}

	WeakAssets.Reset();

	IModularFeatures::Get().UnregisterModularFeature(IRewindDebuggerExtension::ModularFeatureName, RewindDebuggerExtension.Get());
}

void UAnimNextWorkspaceEditorMode::BindCommands()
{
	Super::BindCommands();

	TSharedPtr<UE::Workspace::IWorkspaceEditor> WorkspaceEditor = GetWorkspaceEditor();
	if(!WorkspaceEditor.IsValid())
	{
		return;
	}

	TSharedRef<FUICommandList> ToolkitCommands = WorkspaceEditor->GetToolkitCommands();

	const UE::UAF::FRigVMCommands& RigVMCommands = UE::UAF::FRigVMCommands::Get();
	ToolkitCommands->MapAction(RigVMCommands.Compile,
		FExecuteAction::CreateUObject(this, &UAnimNextWorkspaceEditorMode::HandleCompile),
		FCanExecuteAction::CreateUObject(this, &UAnimNextWorkspaceEditorMode::CanCompile));

	ToolkitCommands->MapAction(RigVMCommands.AutoCompile,
		FExecuteAction::CreateUObject(this, &UAnimNextWorkspaceEditorMode::HandleAutoCompile),
		FCanExecuteAction::CreateUObject(this, &UAnimNextWorkspaceEditorMode::CanCompile),
		FIsActionChecked::CreateUObject(this, &UAnimNextWorkspaceEditorMode::IsAutoCompileChecked));
}

void UAnimNextWorkspaceEditorMode::HandleCompile()
{
	TSharedPtr<UE::Workspace::IWorkspaceEditor> WorkspaceEditor = GetWorkspaceEditor();
	if(!WorkspaceEditor.IsValid())
	{
		return;
	}

	TArray<UObject*> AssetsToCompile;

	FText JobName = LOCTEXT("DefaultJobName", "Job");
	if(UObject* FocusedDocument = WorkspaceEditor->GetFocusedWorkspaceDocument().GetObject())
	{
		// Find the outer asset for this document
		UObject* FocussedObject = FocusedDocument;
		while(FocussedObject && (!FocussedObject->IsAsset() || FocussedObject->IsPackageExternal()))
		{
			FocussedObject = FocussedObject->GetOuter();
		}

		if(FocussedObject != nullptr)
		{
			JobName = FText::FromName(FocussedObject->GetFName());
			AssetsToCompile.Add(FocussedObject);
		}
	}

	if(AssetsToCompile.Num() == 0)
	{
		return;
	}

	// Only RigVM assets take part in the batch, as the scope exists to defer RigVM reallocation
	TArray<UUAFRigVMAsset*> RigVMAssetsToCompile;
	RigVMAssetsToCompile.Reserve(AssetsToCompile.Num());
	for(UObject* AssetToCompile : AssetsToCompile)
	{
		if(UUAFRigVMAsset* RigVMAsset = Cast<UUAFRigVMAsset>(AssetToCompile))
		{
			RigVMAssetsToCompile.Add(RigVMAsset);
		}
	}

	{
		// Open a batch compile scope
		UE::UAF::UncookedOnly::FCompilationScope CompileScope(JobName, RigVMAssetsToCompile);

		for(UObject* AssetToCompile : AssetsToCompile)
		{
			if(TSharedPtr<UE::UAF::Editor::IAssetCompilationHandler> FoundCompiler = GetAssetCompiler(AssetToCompile))
			{
				FoundCompiler->Compile(WorkspaceEditor.ToSharedRef(), AssetToCompile);
			}
		}
	}

	// Status is ordered by severity, so anything from a warning up means the compile reported something
	const bool bCompileHadIssues = [this, &WorkspaceEditor, &AssetsToCompile]() -> bool
	{
		for(UObject* CompiledAsset : AssetsToCompile)
		{
			TSharedPtr<UE::UAF::Editor::IAssetCompilationHandler> FoundCompiler = GetAssetCompiler(CompiledAsset);
			if(FoundCompiler.IsValid() && FoundCompiler->GetCompilationResult(WorkspaceEditor.ToSharedRef(), CompiledAsset).Status >= UE::UAF::Editor::ECompileStatus::Warning)
			{
				return true;
			}
		}
		return false;
	}();

	// A compile the user asked for is worth opening the results for, where a background one only brings an open tab forward
	if(bCompileHadIssues)
	{
		WorkspaceEditor->GetTabManager()->TryInvokeTab(FTabId(UE::UAF::Editor::CompilerResultsTabName));
	}
}

bool UAnimNextWorkspaceEditorMode::CanCompile() const
{
	TSharedPtr<UE::Workspace::IWorkspaceEditor> WorkspaceEditor = GetWorkspaceEditor();
	return WorkspaceEditor.IsValid();
}

void UAnimNextWorkspaceEditorMode::HandleAutoCompile()
{
	TSharedPtr<UE::Workspace::IWorkspaceEditor> WorkspaceEditor = GetWorkspaceEditor();
	if (WorkspaceEditor.IsValid())
	{
		if (UUAFRigVMAsset* FocusedAsset = Cast<UUAFRigVMAsset>(WorkspaceEditor->GetFocusedAsset()))
		{
			UUAFRigVMAssetEditorData* FocusedAssetEditorData = CastChecked<UUAFRigVMAssetEditorData>(FocusedAsset->EditorData);
			FocusedAssetEditorData->SetAutoVMRecompile(!FocusedAssetEditorData->GetAutoVMRecompile());
		}
	}
}

bool UAnimNextWorkspaceEditorMode::IsAutoCompileChecked() const
{
	TSharedPtr<UE::Workspace::IWorkspaceEditor> WorkspaceEditor = GetWorkspaceEditor();
	if (WorkspaceEditor.IsValid())
	{
		if (UUAFRigVMAsset* FocusedAsset = Cast<UUAFRigVMAsset>(WorkspaceEditor->GetFocusedAsset()))
		{
			UUAFRigVMAssetEditorData* FocusedAssetEditorData = CastChecked<UUAFRigVMAssetEditorData>(FocusedAsset->EditorData);
			return FocusedAssetEditorData->GetAutoVMRecompile();
		}
	}

	return false;
}

void UAnimNextWorkspaceEditorMode::HandleFocusedDocumentChanged(const UE::Workspace::FWorkspaceDocument& InDocument)
{
	if (GetModeManager() == nullptr)
	{
		return;
	}

	UObject* InObject = InDocument.GetObject();
	
	if(InObject == nullptr)
	{
		return;
	}

	UUAFRigVMAsset* AnimNextRigVMAsset = Cast<UUAFRigVMAsset>(InObject);
	if(AnimNextRigVMAsset == nullptr)
	{
		AnimNextRigVMAsset = InObject->GetTypedOuter<UUAFRigVMAsset>();
	}
	
	if(AnimNextRigVMAsset != nullptr)
	{
		// Subscribe to asset compilation/modification
		UUAFRigVMAssetEditorData* EditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData<UUAFRigVMAssetEditorData>(AnimNextRigVMAsset);
		TWeakObjectPtr<UUAFRigVMAssetEditorData> WeakEditorData = EditorData;
		EditorData->RigVMCompiledEvent.RemoveAll(this);
		EditorData->RigVMCompiledEvent.AddUObject(this, &UAnimNextWorkspaceEditorMode::HandleRigVMCompiledEvent);
		EditorData->RigVMGraphModifiedEvent.RemoveAll(this);
		EditorData->RigVMGraphModifiedEvent.AddUObject(this, &UAnimNextWorkspaceEditorMode::HandleRigVMModifiedEvent, WeakEditorData);
		EditorData->RecompileRequiredChangedEvent.RemoveAll(this);
		EditorData->RecompileRequiredChangedEvent.AddUObject(this, &UAnimNextWorkspaceEditorMode::UpdateCompileStatus);

		WeakAssets.Add(AnimNextRigVMAsset);
	}

	// Assets with no RigVM editor data notify status changes through their own compilation handler instead
	UpdateCompileStatus();
}

void UAnimNextWorkspaceEditorMode::UpdateCompileStatus()
{
	TSharedPtr<UE::Workspace::IWorkspaceEditor> WorkspaceEditor = GetWorkspaceEditor();
	if(!WorkspaceEditor.IsValid())
	{
		return;
	}

	UObject* Asset = WorkspaceEditor->GetFocusedAsset();

	CompileStatus = UE::UAF::Editor::ECompileStatus::Unknown;

	if (Asset)
	{
		if (TSharedPtr<UE::UAF::Editor::IAssetCompilationHandler> FoundCompiler = GetAssetCompiler(Asset))
		{
			CompileStatus = FoundCompiler->GetCompilationResult(WorkspaceEditor.ToSharedRef(), Asset).Status;
		}
	}
}

void UAnimNextWorkspaceEditorMode::HandleRigVMCompiledEvent(UObject* InAsset, URigVM* InVM, FRigVMExtendedExecuteContext& InExtendedExecuteContext)
{
	UpdateCompileStatus();
}

void UAnimNextWorkspaceEditorMode::HandleRigVMModifiedEvent(ERigVMGraphNotifType InType, URigVMGraph* InGraph, UObject* InSubject, TWeakObjectPtr<UUAFRigVMAssetEditorData> WeakEditorData)
{
	if(InGraph == nullptr)
	{
		return;
	}

	UUAFRigVMAssetEditorData* EditorData = InGraph->GetTypedOuter<UUAFRigVMAssetEditorData>();

	// Some notifies will not produce a valid outer editor data e.g. deleting or changing a RigVM function - so try to retrieve it from the weak-object ptr (set when registering delegate)
	if (!EditorData)
	{
		EditorData = WeakEditorData.Get();
	}
	
	if (!ensureMsgf(EditorData, TEXT("Failed to find UAF asset for RigVM modification, asset may not update correctly. It also may fail to propagate dirty status to other assets.")))
	{
		return;
	}

	if(EditorData->IsDirtyForRecompilation())
	{
		CompileStatus = UE::UAF::Editor::ECompileStatus::Dirty;
	}
}

void UAnimNextWorkspaceEditorMode::HandleActiveTabChanged(TSharedPtr<SDockTab> InNewlyActiveTab, TSharedPtr<SDockTab> InPreviouslyActiveTab)
{
	if (!InNewlyActiveTab.IsValid())
	{
		return;
	}

	TSharedPtr<UE::Workspace::IWorkspaceEditor> WorkspaceEditor = GetWorkspaceEditor();
	TSharedPtr<FTabManager> TabManager = WorkspaceEditor.IsValid() ? WorkspaceEditor->GetTabManager() : nullptr;
	if (!TabManager.IsValid())
	{
		return;
	}

	// Document and panel tabs live in the workspace's own tab manager, the workspace's major tab is its owner tab
	if (InNewlyActiveTab->GetTabManagerPtr() == TabManager || InNewlyActiveTab == TabManager->GetOwnerTab())
	{
		UE::UAF::Editor::Private::GLastActiveWorkspaceMode = this;
	}
}

TSharedPtr<UE::Workspace::IWorkspaceEditor> UAnimNextWorkspaceEditorMode::GetWorkspaceEditor() const
{
	const FEditorModeTools* ModeManager = GetModeManager();
	const UModeManagerInteractiveToolsContext* ToolsContext = ModeManager ? ModeManager->GetInteractiveToolsContext() : nullptr;
	if (const UContextObjectStore* ContextObjectStore = ToolsContext ? ToolsContext->ContextObjectStore.Get() : nullptr)
	{
		if (UAssetEditorToolkitMenuContext* Context = ContextObjectStore->FindContext<UAssetEditorToolkitMenuContext>())
		{
			if (TSharedPtr<FAssetEditorToolkit> ToolkitShared = Context->Toolkit.Pin())
			{
				return StaticCastSharedPtr<UE::Workspace::IWorkspaceEditor>(ToolkitShared);
			}
		}
	}

	return nullptr;
}

TSharedPtr<UE::UAF::Editor::IAssetCompilationHandler> UAnimNextWorkspaceEditorMode::GetAssetCompiler(UObject* InAsset)
{
	if(TSharedRef<UE::UAF::Editor::IAssetCompilationHandler>* FoundCompiler = AssetCompilers.Find(InAsset))
	{
		return *FoundCompiler;
	}

	UE::UAF::Editor::FAnimNextEditorModule& AnimNextEditorModule = FModuleManager::LoadModuleChecked<UE::UAF::Editor::FAnimNextEditorModule>("UAFEditor");
	if(const UE::UAF::Editor::FAssetCompilationHandlerFactoryDelegate* FoundFactory = AnimNextEditorModule.FindAssetCompilationHandlerFactory(InAsset->GetClass()))
	{
		TSharedRef<UE::UAF::Editor::IAssetCompilationHandler> NewCompiler = AssetCompilers.Add(InAsset, FoundFactory->Execute(InAsset));
		NewCompiler->OnCompileStatusChanged().BindUObject(this, &UAnimNextWorkspaceEditorMode::UpdateCompileStatus);
		return NewCompiler;
	}

	return nullptr;
}

void UAnimNextWorkspaceEditorMode::GetDebugObjects(TArray<UE::UAF::Editor::FDebugObjectIdentifier>& OutObjects)
{
	if (IRewindDebugger* RewindDebugger = IRewindDebugger::Instance())
	{
		if (const TraceServices::IAnalysisSession* AnalysisSession = RewindDebugger->GetAnalysisSession())
		{
			if (const IGameplayProvider* GameplayProvider = AnalysisSession->ReadProvider<IGameplayProvider>("GameplayProvider"))
			{
				TraceServices::FProviderReadScopeLock Lock(*GameplayProvider);
				if (const FClassInfo* UAFComponentClassInfo = GameplayProvider->FindClassInfo(*UUAFComponent::StaticClass()->GetPathName()))
				{
					GameplayProvider->EnumerateObjects([&OutObjects, UAFComponentClassInfo, GameplayProvider](const FObjectInfo& ObjectInfo)
						{
							if (GameplayProvider->IsSubClassOf(ObjectInfo.ClassId, UAFComponentClassInfo->Id))
							{
								// FObjectInfo::Id is the deprecated field and is never written by the provider,
								// so the traced id has to come from GetUObjectId().
								const uint64 TraceId = ObjectInfo.GetUObjectId();
								FString ObjectName = UE::UAF::Editor::Private::GetDebugTargetName(TraceId);
								OutObjects.Add({ FObjectTrace::GetObjectFromId(TraceId), TraceId, ObjectName, ObjectInfo.PathName });
							}
						});

					return;
				}
			}
		}
	}
	
	// Fall through, when rewind debugger codepath fails, look for objects in a live PIE session
	for (TObjectIterator<UUAFComponent> It; It; ++It)
	{
		UUAFComponent* Object = *It;

		UWorld* World = Object->GetWorld();
		if (!World || Object->HasAnyFlags(RF_ClassDefaultObject))
		{
			continue;
		}

		bool bPendingKill = false;
		UObject* Outer = Object;
		do
		{
			bPendingKill = !IsValid(Outer);
			Outer = Outer->GetOuter();
		} while (!bPendingKill && Outer != nullptr);

		if (bPendingKill)
		{
			continue;
		}

		if (World->WorldType != EWorldType::PIE)
		{
			continue;
		}

		UE::UAF::Editor::FDebugObjectIdentifier Id;
		Id.Object = Object;
#if OBJECT_TRACE_ENABLED
		Id.TraceId = FObjectTrace::GetObjectId(Object);
#endif
		Id.Label = UE::UAF::Editor::Private::GetDebugTargetName(Object);
		Id.FullPath = Object->GetFullName();

		OutObjects.Add(Id);
	}
}

TSharedPtr<UE::UAF::Editor::FRewindDebuggerWorkspaceExtension> UAnimNextWorkspaceEditorMode::GetRewindDebuggerExtension()
{
	return RewindDebuggerExtension;
}

TSharedPtr<UE::UAF::Editor::IDebugObjectSelector> UAnimNextWorkspaceEditorMode::GetDebugObjectSelector()
{
	return DebugObjectSelector;
}

bool UAnimNextWorkspaceEditorMode::SetDebugObjectByTraceId(uint64 InTraceId)
{
	if (!DebugObjectSelector.IsValid() || InTraceId == 0)
	{
		return false;
	}

	// Resolved through the selector's own candidate list so the selection carries the same label and path it would
	// have if picked from the combo
	TArray<UE::UAF::Editor::FDebugObjectIdentifier> Candidates;
	GetDebugObjects(Candidates);

	const UE::UAF::Editor::FDebugObjectIdentifier* Match = Candidates.FindByPredicate([InTraceId](const UE::UAF::Editor::FDebugObjectIdentifier& InCandidate)
	{
		return InCandidate.TraceId == InTraceId;
	});

	if (Match == nullptr)
	{
		return false;
	}

	DebugObjectSelector->SetDebugObject(*Match);
	return true;
}

#undef LOCTEXT_NAMESPACE
