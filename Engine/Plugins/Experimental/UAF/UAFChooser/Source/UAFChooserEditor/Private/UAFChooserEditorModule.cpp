// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAFChooserEditorModule.h"

#include <IChooserTableView.h>

#include "Modules/ModuleManager.h"
#include "IAnimNextEditorModule.h"
#include "IWorkspaceEditorModule.h"
#include "UAF/Viewport/UAFViewportControllerBase.h"
#include "IWorkspaceEditor.h"
#include "UAFGraphChooserWidget.h"
#include "AnimNode/UAFAnimNodeWidget.h"
#include "UAFVariableMenus.h"
#include "UAFAnimChooser.h"
#include "Toolkits/AssetEditorModeUILayer.h"
#include "ChooserEditorStyle.h"
#include "ChooserPropertyAccess.h"
#include "ContextObjectStore.h"
#include "EditorModeManager.h"
#include "IChooserEditorModule.h"
#include "UAFChooserEditorMode.h"
#include "AnimNode/UAFChooserPlayerNode.h"

#include "ChooserOutlinerItemDetails.h"
#include "UAFAnimChooserCompilationHandler.h"
#include "ProxyAsset.h"
#include "ToolMenus.h"
#include "AnimNode/UAFProxyPlayerNode.h"
#include "UAFAnimNodeEditor/Public/UAFAnimNodeDescFactory.h"
#include "UAF/Workspace/IDebugObjectSelector.h"
#include "Workspace/AnimNextWorkspaceEditorMode.h"

#define LOCTEXT_NAMESPACE "UAFChooserEditorModule"

namespace UE::UAF::Chooser
{
	struct FUAFProxyPlayerNodeDesc;
}

namespace UE::UAF::ChooserEditor
{
	
void MakeParentExport(UObject* Object, FWorkspaceOutlinerItemExport& RootExport, FWorkspaceOutlinerItemExport& Export)
{
	if (RootExport.GetTopLevelAssetPath() == Object)
	{
		Export = RootExport;
	}
	else
	{
		FWorkspaceOutlinerItemExport ParentExport;
		MakeParentExport(Object->GetOuter(), RootExport, ParentExport);
		
		Export = FWorkspaceOutlinerItemExport(FName(Object->GetPathName()), ParentExport);
	}
}

// create a WorkspaceOutlinerItemExport for a chooser or nested chooser for use with FWorkspaceEditor::OpenExports
void MakeChooserExport(UChooserTable* Chooser, FWorkspaceOutlinerItemExport &OutExport)
{
	FWorkspaceOutlinerItemExport RootChooserAssetExport(FWorkspaceOutlinerItemExport(Chooser->GetRootChooser()->GetFName(), Chooser->GetRootChooser()));

	if (Chooser == Chooser->GetRootChooser())
	{
		OutExport = RootChooserAssetExport;
	}
	else
	{
		FWorkspaceOutlinerItemExport ParentExport;
		MakeParentExport(Chooser->GetOuter(), RootChooserAssetExport, ParentExport);

		OutExport = FWorkspaceOutlinerItemExport(FName(Chooser->GetPathName()), ParentExport);
	}
}

void FModule::StartupModule()
{
	RegisterChooserWidgets();
	RegisterChooserAnimNodeWidgets();
	RegisterVariableMenus();
	
	ChooserClassPath = FUAFAnimNodeDataFactory::RegisterAsset<Chooser::FUAFChooserPlayerNodeDesc, UUAFAnimChooserTable>(
		[](UUAFAnimChooserTable* Chooser)
			{
				Chooser::FUAFChooserPlayerNodeDesc ChooserPlayer;
				ChooserPlayer.Chooser = Chooser;
				return ChooserPlayer;
			});
	
	ProxyClassPath = FUAFAnimNodeDataFactory::RegisterAsset<Chooser::FUAFProxyPlayerNodeDesc, UProxyAsset>(
	[](UProxyAsset* ProxyAsset)
		{
			Chooser::FUAFProxyPlayerNodeDesc ProxyPlayer;
			ProxyPlayer.ProxyAsset = ProxyAsset; 
			return ProxyPlayer;
		});

	AnimChooserTableClassPath = UUAFAnimChooserTable::StaticClass()->GetClassPathName();

	Editor::IAnimNextEditorModule& AnimNextEditorModule = FModuleManager::Get().LoadModuleChecked<Editor::IAnimNextEditorModule>("UAFEditor");
	AnimNextEditorModule.AddWorkspaceSupportedAssetClass(AnimChooserTableClassPath);

	AnimNextEditorModule.RegisterAssetCompilationHandler(AnimChooserTableClassPath,
		Editor::FAssetCompilationHandlerFactoryDelegate::CreateLambda([](UObject* InAsset)
		{
			return MakeShared<FUAFAnimChooserCompilationHandler>(InAsset);
		}));

	Workspace::IWorkspaceEditorModule& WorkspaceEditorModule = FModuleManager::Get().LoadModuleChecked<Workspace::IWorkspaceEditorModule>("WorkspaceEditor");
	
	Workspace::FObjectDocumentArgs ChooserDocumentArgs(
    		Workspace::FOnMakeDocumentWidget::CreateLambda([this](const Workspace::FWorkspaceEditorContext& InContext)-> TSharedRef<SWidget>
    		{
    			UObject* Object = InContext.Document.Object;
    			if(const FUAFChooserOutlinerItemData* ItemData = InContext.Document.Export.GetData().GetPtr<FUAFChooserOutlinerItemData>())
    			{
					if(UObject* LoadedObject = ItemData->ObjectPath.TryLoad())
					{
						Object = LoadedObject;
					}
    				
    			}
    				
    			if (UChooserTable* Chooser = Cast<UChooserTable>(Object))
    			{
					TWeakPtr<Workspace::IWorkspaceEditor> WeakWorkspaceEditor = InContext.WorkspaceEditor;
					UE::ChooserEditor::IChooserEditorModule& ChooserEditorModule = FModuleManager::Get().LoadModuleChecked<UE::ChooserEditor::IChooserEditorModule>("ChooserEditor");
					TSharedPtr<UE::ChooserEditor::IChooserTableViewModel> Model = ChooserEditorModule.CreateChooserTableViewModel(Chooser);
    				Model->SetOpenObjectDelegate(UE::ChooserEditor::FOpenObject::CreateLambda([WeakWorkspaceEditor](UObject* Object)
    					{
							if (const TSharedPtr<Workspace::IWorkspaceEditor> SharedWorkspaceEditor = WeakWorkspaceEditor.Pin())
							{
								if (UChooserTable* Chooser = Cast<UChooserTable>(Object))
								{
									FWorkspaceOutlinerItemExport ChooserAssetExport;
									MakeChooserExport(Chooser, ChooserAssetExport);
									SharedWorkspaceEditor->OpenExports({ChooserAssetExport});
								}
							}
    					}
    					));
    				
    				if(!InContext.WorkspaceEditor->GetEditorModeManager().IsModeActive(UUAFChooserEditorMode::EM_UAFChooser))
					{
						InContext.WorkspaceEditor->GetEditorModeManager().ActivateMode(UUAFChooserEditorMode::EM_UAFChooser);
					}
    				
					FEdMode* EditorMode = InContext.WorkspaceEditor->GetEditorModeManager().GetActiveMode(UUAFChooserEditorMode::EM_UAFChooser);

					TSharedPtr<SWidget> ChooserTableView = ChooserEditorModule.CreateChooserTableView(Model, InContext.WorkspaceEditor->GetToolkitCommands());

					if (UAnimNextWorkspaceEditorMode* WorkspaceEditorMode = Cast<UAnimNextWorkspaceEditorMode>(InContext.WorkspaceEditor->GetEditorModeManager().GetActiveScriptableMode(UAnimNextWorkspaceEditorMode::EM_AnimNextWorkspace)))
					{
						if (TSharedPtr<UE::UAF::Editor::IDebugObjectSelector> DebugObjectSelector = WorkspaceEditorMode->GetDebugObjectSelector())
						{
							// The chooser reads its debug target from the root table, so nested choosers follow too
							UChooserTable* RootChooser = Chooser->GetRootChooser();
							RootChooser->SetDebugTarget(DebugObjectSelector->GetDebugObject().Label);

							UnregisterDebugObjectChangedBindings(false);

							// Bound to the view so the binding goes stale when the document tab closes
							FDelegateHandle Handle = DebugObjectSelector->RegisterOnDebugObjectChanged(UE::UAF::Editor::IDebugObjectSelector::FOnDebugObjectChanged::FDelegate::CreateSPLambda(ChooserTableView.ToSharedRef(),
								[WeakRootChooser = TWeakObjectPtr<UChooserTable>(RootChooser), WeakDebugObjectSelector = DebugObjectSelector.ToWeakPtr()]()
								{
									UChooserTable* PinnedRootChooser = WeakRootChooser.Get();
									TSharedPtr<UE::UAF::Editor::IDebugObjectSelector> PinnedDebugObjectSelector = WeakDebugObjectSelector.Pin();
									if (PinnedRootChooser && PinnedDebugObjectSelector)
									{
										PinnedRootChooser->SetDebugTarget(PinnedDebugObjectSelector->GetDebugObject().Label);
									}
								}));

							DebugObjectChangedBindings.Add({ DebugObjectSelector, ChooserTableView, Handle });
						}
					}

    				Model->RegisterMenus(InContext.WorkspaceEditor->GetToolkitCommands());
    				
    				TSharedPtr<IDetailsView> DetailsView = InContext.WorkspaceEditor->GetDetailsView();
    				
					Model->SetShowDetailsDelegate(UE::ChooserEditor::FShowDetails::CreateLambda([DetailsViewWeakPtr = DetailsView.ToWeakPtr()](const TArray<UObject*>& Objects)
					{
						if (TSharedPtr<IDetailsView> Details = DetailsViewWeakPtr.Pin())
						{
							Details->SetObjects(Objects, true);
						}
					}));
    				
    				Model->RefreshAll();

    				FToolMenuContext MenuContext;
    				// FAssetEditorToolkit::InitToolMenuContext(MenuContext);
                    UChooserEditorToolMenuContext* Context = NewObject<UChooserEditorToolMenuContext>();
                    Context->ViewModel = Model;
                    MenuContext.AddObject(Context);
                    
					MenuContext.AppendCommandList(InContext.WorkspaceEditor->GetToolkitCommands());

    				return ChooserTableView.ToSharedRef();
    			}	
    				
    			return SNullWidget::NullWidget;
    		}
    	), Workspace::WorkspaceTabs::TopMiddleDocumentArea );
    	
    	ChooserDocumentArgs.OnGetTabName = Workspace::FOnGetTabName::CreateLambda([](const Workspace::FWorkspaceEditorContext& InContext)
    	{
			if (UChooserTable* Chooser = InContext.Document.GetTypedObject<UChooserTable>())
			{
				return FText::FromName(Chooser->GetFName());
			}
			else
			{
				return LOCTEXT("ChooserTable", "ChooserTable");
			}
    	});
    
    	ChooserDocumentArgs.DocumentEditorMode = UUAFChooserEditorMode::EM_UAFChooser;
    
    	ChooserDocumentArgs.OnGetDocumentBreadcrumbTrail = Workspace::FOnGetDocumentBreadcrumbTrail::CreateLambda([](const Workspace::FWorkspaceEditorContext& InContext, TArray<TSharedPtr<Workspace::FWorkspaceBreadcrumb>>& OutBreadcrumbs)
    	{
    		if (UChooserTable* Chooser = InContext.Document.GetTypedObject<UChooserTable>())
    		{
    			while (Chooser)
    			{
    				const TSharedPtr<Workspace::FWorkspaceBreadcrumb>& GraphCrumb = OutBreadcrumbs.Add_GetRef(MakeShared<Workspace::FWorkspaceBreadcrumb>());
					GraphCrumb->OnGetLabel = Workspace::FWorkspaceBreadcrumb::FOnGetBreadcrumbLabel::CreateLambda([ChooserName = Chooser->GetFName()]{ return FText::FromName(ChooserName); });
    
					GraphCrumb->CanSave = Workspace::FWorkspaceBreadcrumb::FCanSaveBreadcrumb::CreateLambda(
						[Chooser]
						{
							return Chooser->GetPackage()->IsDirty();
						}
					);
    
					TWeakPtr<Workspace::IWorkspaceEditor> WeakWorkspaceEditor = InContext.WorkspaceEditor;
					GraphCrumb->OnClicked = Workspace::FWorkspaceBreadcrumb::FOnBreadcrumbClicked::CreateLambda(
						[WeakWorkspaceEditor, Chooser]
						{
							if (const TSharedPtr<Workspace::IWorkspaceEditor> SharedWorkspaceEditor = WeakWorkspaceEditor.Pin())
							{
								FWorkspaceOutlinerItemExport ChooserAssetExport;
								MakeChooserExport(Chooser, ChooserAssetExport);
								SharedWorkspaceEditor->OpenExports({ChooserAssetExport});
							}
						}
					);
					Chooser = Cast<UChooserTable>(Chooser->GetOuter());
    			}
    		}
    	});
    
    	ChooserDocumentArgs.OnGetTabIcon = Workspace::FOnGetTabIcon::CreateLambda([](const Workspace::FWorkspaceEditorContext& InContext)
    	{
			return UE::ChooserEditor::FChooserEditorStyle::Get().GetBrush("ChooserEditor.ChooserTableIconSmall");
    	});
    	
	WorkspaceEditorModule.RegisterObjectDocumentType(UChooserTable::StaticClass()->GetClassPathName(), ChooserDocumentArgs);
	WorkspaceEditorModule.RegisterObjectDocumentType(UUAFAnimChooserTable::StaticClass()->GetClassPathName(), ChooserDocumentArgs);

	WorkspaceEditorModule.RegisterViewportControllerFactory(UUAFAnimChooserTable::StaticClass(), []()
		{
			return MakeUnique<Editor::FUAFViewportControllerBase>();
		});
	
	TSharedPtr<FChooserOutlinerItemDetails> ChooserItemDetails = MakeShareable<FChooserOutlinerItemDetails>(new FChooserOutlinerItemDetails());
	WorkspaceEditorModule.RegisterWorkspaceItemDetails(Workspace::FOutlinerItemDetailsId(FUAFChooserOutlinerItemData::StaticStruct()->GetFName()), StaticCastSharedPtr<UE::Workspace::IWorkspaceOutlinerItemDetails>(ChooserItemDetails));	
}

void FModule::UnregisterDebugObjectChangedBindings(bool bRemoveAll)
{
	DebugObjectChangedBindings.RemoveAllSwap([bRemoveAll](const FDebugObjectChangedBinding& Binding)
	{
		TSharedPtr<Editor::IDebugObjectSelector> DebugObjectSelector = Binding.DebugObjectSelector.Pin();
		if (!DebugObjectSelector.IsValid())
		{
			return true;
		}

		if (bRemoveAll || !Binding.ChooserTableView.IsValid())
		{
			DebugObjectSelector->UnregisterOnDebugObjectChanged(Binding.Handle);
			return true;
		}

		return false;
	});
}

void FModule::ShutdownModule()
{
	UnregisterDebugObjectChangedBindings(true);

	FUAFAnimNodeDataFactory::UnregisterAsset(ChooserClassPath);
	FUAFAnimNodeDataFactory::UnregisterAsset(ProxyClassPath);

	if (UObjectInitialized())
	{
		if(Workspace::IWorkspaceEditorModule* WorkspaceEditorModule = FModuleManager::Get().GetModulePtr<Workspace::IWorkspaceEditorModule>("WorkspaceEditor"))
		{
			WorkspaceEditorModule->UnregisterObjectDocumentType(UChooserTable::StaticClass()->GetClassPathName());
			WorkspaceEditorModule->UnregisterObjectDocumentType(UUAFAnimChooserTable::StaticClass()->GetClassPathName());
			WorkspaceEditorModule->UnregisterWorkspaceItemDetails(Workspace::FOutlinerItemDetailsId(FUAFChooserOutlinerItemData::StaticStruct()->GetFName()));
			WorkspaceEditorModule->UnregisterViewportControllerFactory(UUAFAnimChooserTable::StaticClass());
		}
	
		if( Editor::IAnimNextEditorModule* AnimNextEditorModule = FModuleManager::Get().GetModulePtr<Editor::IAnimNextEditorModule>("UAFEditor"))
		{
			AnimNextEditorModule->RemoveWorkspaceSupportedAssetClass(AnimChooserTableClassPath);
			AnimNextEditorModule->UnregisterAssetCompilationHandler(AnimChooserTableClassPath);
		}
	}
}
	
}

IMPLEMENT_MODULE(UE::UAF::ChooserEditor::FModule, UAFChooserEditor);

#undef LOCTEXT_NAMESPACE
