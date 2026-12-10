// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigMapperDefinitionEditorToolkit.h"

#include "DetailCategoryBuilder.h"
#include "DetailLayoutBuilder.h"
#include "RigMapperEditorGraphUtils.h"
#include "RigMapperGraph/RigMapperDefinitionEditorGraph.h"
#include "RigMapperGraph/RigMapperDefinitionEditorGraphNode.h"
#include "RigMapperGraph/SRigMapperDefinitionGraphEditor.h"
#include "RigMapperGraph/SRigMapperValidationBanner.h"
#include "RigMapperAuthoringSubsystem.h"
#include "RigMapperEditorLog.h"
#include "RigMapperEditorModule.h"

#include "CrossRig/RigMapperGraphPatchService.h"
#include "CrossRig/RigMapperInjectionResolver.h"
#include "CrossRig/RigMapperPoseAuthoringViewModel.h"
#include "CrossRig/RigMapperPreviewScene.h"
#include "CrossRig/RigMapperPreviewViewModel.h"
#include "CrossRig/SRigMapperPosePairsPanel.h"
#include "CrossRig/SRigMapperPreviewPanel.h"

#include "DetailsViewObjectFilter.h"
#include "PropertyEditorModule.h"
#include "Modules/ModuleManager.h"
#include "RigMapperGraph/SRigMapperDefinitionStructureView.h"
#include "Misc/TransactionObjectEvent.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Editor.h"
#include "Framework/Application/SlateApplication.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/Text/STextBlock.h"
#include "Logging/MessageLog.h"

#define LOCTEXT_NAMESPACE "RigMapperDefinitionEditorToolkit"

const FName FRigMapperDefinitionEditorToolkit::DefinitionEditorGraphTabId("RigMapperEditor_DefinitionGraphView");
const FName FRigMapperDefinitionEditorToolkit::DefinitionEditorStructureTabId("RigMapperEditor_DefinitionStructureView");
const FName FRigMapperDefinitionEditorToolkit::DefinitionEditorDetailsTabId("RigMapperEditor_DefinitionDetailsView");
const FName FRigMapperDefinitionEditorToolkit::DefinitionEditorPreviewTabId("RigMapperEditor_DefinitionPreview");
const FName FRigMapperDefinitionEditorToolkit::DefinitionEditorPosePairsTabId("RigMapperEditor_DefinitionPosePairs");

const TMap<FName, ERigMapperFeatureType> FRigMapperDefinitionEditorToolkit::PropertyNameToNodeTypeMapping = {
	{ GET_MEMBER_NAME_CHECKED(URigMapperDefinition, Inputs), ERigMapperFeatureType::Input },
	{ GET_MEMBER_NAME_CHECKED(URigMapperDefinition, Features), ERigMapperFeatureType::Invalid },
	{ GET_MEMBER_NAME_CHECKED(FRigMapperFeatureDefinitions, Multiply), ERigMapperFeatureType::Multiply },
	{ GET_MEMBER_NAME_CHECKED(FRigMapperFeatureDefinitions, MathOps), ERigMapperFeatureType::MathOp },
	{ GET_MEMBER_NAME_CHECKED(FRigMapperFeatureDefinitions, WeightedSums), ERigMapperFeatureType::WeightedSum },
	{ GET_MEMBER_NAME_CHECKED(FRigMapperFeatureDefinitions, SDKs), ERigMapperFeatureType::SDK },
	{ GET_MEMBER_NAME_CHECKED(URigMapperDefinition, Outputs), ERigMapperFeatureType::Output },
	{ GET_MEMBER_NAME_CHECKED(URigMapperDefinition, NullOutputs), ERigMapperFeatureType::NullOutput },
};

void FRigMapperDefinitionEditorToolkit::Initialize(URigMapperDefinition* InDefinition, EToolkitMode::Type InMode, TSharedPtr<IToolkitHost> InToolkitHost)
{
	Definition = InDefinition;
	if (Definition)
	{
		UE::RigMapper::EditorGraph::GetOrCreateInitializedGraph(Definition);

		// Bakes, JSON imports and details-panel edits mutate the definition without touching the graph.
		// HandleGraphStructureUpdated resyncs first (hash-gated) so a later save or close cannot write
		// a stale graph back over the external change.
		Definition->OnRigMapperDefinitionCreated.AddRaw(this, &FRigMapperDefinitionEditorToolkit::HandleGraphStructureUpdated);
		Definition->OnRigMapperDefinitionUpdated.AddRaw(this, &FRigMapperDefinitionEditorToolkit::HandleGraphStructureUpdated);

		// GraphPatchService edits write the definition without going through this editor. Resync from
		// the patch too, filtered to this asset, so a bake or JSON import updates the open editor
		// immediately rather than at the next editor restart.
		FRigMapperGraphPatchService::OnDefinitionPatched().AddRaw(this, &FRigMapperDefinitionEditorToolkit::HandleDefinitionPatched);
	}
	
	/**
	 * The live preview stands up its own preview world, so it is only built when the definition has a
	 * graph to compile from. Note the tab itself defaults to closed (see the layout below) but the scene
	 * is created regardless: FAdvancedPreviewScene ticks itself globally rather than off a viewport, so
	 * a preview that is set up and then hidden keeps evaluating and is correct the moment it is shown.
	 */
	if (Definition)
	{
		PreviewScene = MakeShared<FRigMapperPreviewScene>(
			FPreviewScene::ConstructionValues()
			.AllowAudioPlayback(false)
			.ShouldSimulatePhysics(false)
			// Nothing in this scene is undoable, and marking it transactional would put preview-only
			// component changes onto the same undo stack as the user's graph edits.
			.SetTransactional(false));

		PreviewViewModel = MakeShared<FRigMapperPreviewViewModel>();
		PreviewViewModel->Initialize(PreviewScene.ToSharedRef());
		PreviewScene->SetViewModel(PreviewViewModel);

		// Lets the view model query the selection when isolate turns on, rather than only being told about
		// changes. BindRaw, so OnClose must unbind it - the panel co-owns the view model and can outlive us.
		PreviewViewModel->OnRequestGraphSelection.BindRaw(this, &FRigMapperDefinitionEditorToolkit::HandleRequestGraphSelection);

		PreviewViewModel->SetGraph(Cast<URigMapperDefinitionEditorGraph>(Definition->EditorGraph));

	}

	// todo
	// GEditor->GetEditorSubsystem<UImportSubsystem>()->OnAssetPostImport.AddSP(this, &FSimpleAssetEditor::HandleAssetPostImport);
	// FCoreUObjectDelegates::OnObjectsReplaced.AddSP(this, &FSimpleAssetEditor::OnObjectsReplaced);
	
	const TSharedRef<FTabManager::FLayout> Layout = FTabManager::NewLayout("Standalone_RigMapperDefinitionEditor_Layout_v4")
	->AddArea
	(
		FTabManager::NewPrimaryArea()->SetOrientation(Orient_Vertical)
		->Split
		(
			FTabManager::NewSplitter()->SetOrientation(Orient_Horizontal)
			->Split
			(
				FTabManager::NewStack()
				->AddTab(DefinitionEditorStructureTabId, ETabState::OpenedTab)
				->SetSizeCoefficient(0.2f)
			)
			->Split
			(
				// Preview lives under the graph rather than beside the details panel: it is a viewport,
				// and the 20% side column is too narrow for one to be readable.
				FTabManager::NewSplitter()->SetOrientation(Orient_Vertical)
				->SetSizeCoefficient(0.6f)
				->Split
				(
					FTabManager::NewStack() 
					->AddTab(DefinitionEditorGraphTabId, ETabState::OpenedTab)
					->AddTab(DefinitionEditorPosePairsTabId, ETabState::ClosedTab)
					->SetSizeCoefficient(0.65f)
				)
				->Split
				(
					// Closed by default: opening a definition should not put a live preview world on
					// screen unasked. Window > Preview brings it up.
					FTabManager::NewStack()
					->AddTab(DefinitionEditorPreviewTabId, ETabState::ClosedTab)
					->SetSizeCoefficient(0.35f)
				)
			)
			->Split
			(
				FTabManager::NewStack() 
				->AddTab(DefinitionEditorDetailsTabId, ETabState::OpenedTab)
				->SetSizeCoefficient(0.2f)
			)
		)
	);

	InitAssetEditor(
		InMode,
		InToolkitHost,
		FRigMapperEditorModule::AppIdentifier,
		Layout,
		true /*bCreateDefaultStandaloneMenu*/,
		true /*bCreateDefaultToolbar*/,
		InDefinition
	);

	FRigMapperEditorModule::RegisterRigMapperDefinitionToolbarEntries();
}

bool FRigMapperDefinitionEditorToolkit::OnRequestClose(EAssetEditorCloseReason InCloseReason)
{
	// Only a user-driven close may be vetoed with a save prompt (host closed, close-all, close-others).
	// Force-delete, unload, refresh, and CloseAllEditorsForAsset must complete: the asset is going
	// away regardless, and a modal dialog here would strand an editor on a definition that no longer exists.
	const bool bUserInitiated = InCloseReason == EAssetEditorCloseReason::AssetEditorHostClosed
		|| InCloseReason == EAssetEditorCloseReason::CloseAllAssetEditors
		|| InCloseReason == EAssetEditorCloseReason::CloseOtherEditors;
	if (bUserInitiated && PosePairsPanel.IsValid() && !PosePairsPanel->ConfirmClose())
	{
		return false;
	}
	return FAssetEditorToolkit::OnRequestClose(InCloseReason);
}

void FRigMapperDefinitionEditorToolkit::OnClose()
{
	if (Definition)
	{
		// Sync graph state back to Definition before closing
		if (URigMapperDefinitionEditorGraph* Graph = Cast<URigMapperDefinitionEditorGraph>(Definition->EditorGraph))
		{
			// Same rules as the save hook: never write unapplied graph work over an external definition change, and
			// leave a graph without unapplied edits alone. The graph cannot hold everything a definition can, such
			// as features sharing a name, so writing back an unedited graph could still change the definition.
			if (Graph->HasSyncConflictWithDefinition())
			{
				UE_LOGF(LogRigMapperEditor, Warning,
					"Skipped applying the unapplied RigMapper graph of %ls on close: the definition also changed outside the graph. Resolve the conflict before saving.",
					*Definition->GetPathName());
			}
			else if (Graph->IsDefinitionOutOfSync())
			{
				Graph->ApplyToDefinition();
			}
			Graph->OnGraphStructureUpdated.RemoveAll(this);
			Graph->OnDefinitionDirtyStateChanged.RemoveAll(this);
			Definition->OnRigMapperDefinitionCreated.RemoveAll(this);
			Definition->OnRigMapperDefinitionUpdated.RemoveAll(this);
			FRigMapperGraphPatchService::OnDefinitionPatched().RemoveAll(this);

			// Validate new definition
			FRigMapperValidationContext Context;
			const bool bValid = Definition->Validate(&Context);
			Definition->InvalidateCache();

			// Log to output log
			Definition->LogAll(Context);

			// Open MessageLog for errors, if any
			if (Context.HasErrors())
			{
				FMessageLog MessageLog("RigMapperEditor");
				for (const FRigMapperValidationMessage& Msg : Context.Messages)
				{
					if (Msg.Severity == ERigMapperValidationSeverity::Error)
					{
						MessageLog.Error(FText::FromString(Msg.Message));
					}
					else
					{
						MessageLog.Warning(FText::FromString(Msg.Message));
					}
				}
				FFormatNamedArguments Arguments;
				Arguments.Add(TEXT("ObjectName"), FText::FromString(Definition->GetName()));
				MessageLog.Error(FText::Format(LOCTEXT("RigMapperEditorActions_ValidateFailed", "Failed to validate definition \"{ObjectName}\". See output log for more details"), Arguments));
				MessageLog.Open(EMessageSeverity::Error);
			}
		}
	}
	if (DetailsView)
	{
		DetailsView->OnFinishedChangingProperties().Clear();
	}

	/**
	 * Torn down explicitly, and in this order: the view model deregisters its components from the scene's
	 * world, so it must go first. Leaving both to destructor order would let the scene - which is
	 * globally registered as a tickable object and can therefore be ticked once more between the editor
	 * closing and this toolkit being destroyed - call into a half-destroyed view model.
	 */
	if (PreviewScene.IsValid())
	{
		PreviewScene->SetViewModel(TWeakPtr<FRigMapperPreviewViewModel>());
	}

	// Unbind before dropping our reference: the panel co-owns the view model, so Reset() may not destroy
	// it, and a surviving view model would call back into a destroyed toolkit.
	if (PreviewViewModel.IsValid())
	{
		PreviewViewModel->OnRequestGraphSelection.Unbind();
	}

	PreviewPanel.Reset();
	PreviewViewModel.Reset();
	PreviewScene.Reset();

	// Slate tabs may outlive the toolkit; explicitly stop the authoring world and retire its rigs.
	// The session belongs to the authoring subsystem (scripts share it), so end it there.
	if (PosePairViewModel.IsValid())
	{
		URigMapperAuthoringSubsystem* AuthoringSubsystem = GEditor ? GEditor->GetEditorSubsystem<URigMapperAuthoringSubsystem>() : nullptr;
		if (AuthoringSubsystem && Definition)
		{
			AuthoringSubsystem->ShutdownSession(Definition);
		}
		PosePairViewModel->Shutdown();
	}
	PosePairsPanel.Reset();
	PosePairViewModel.Reset();
}

void FRigMapperDefinitionEditorToolkit::RegisterTabSpawners(const TSharedRef<FTabManager>& InTabManager)
{
	WorkspaceMenuCategory = InTabManager->AddLocalWorkspaceMenuCategory(LOCTEXT("RigMapperDefinitionEditorTabGroup", "Rig Mapper Definition Editor"));

	FAssetEditorToolkit::RegisterTabSpawners(InTabManager);
	
	InTabManager->RegisterTabSpawner(DefinitionEditorGraphTabId, FOnSpawnTab::CreateSP(this, &FRigMapperDefinitionEditorToolkit::SpawnGraphTab))
		.SetDisplayName(LOCTEXT("RigMapperDefinitionEditorGraphViewName","Graph"))
		.SetGroup(WorkspaceMenuCategory.ToSharedRef())
		.SetIcon(FSlateIcon(FAppStyle::GetAppStyleSetName(), "GraphEditor.EventGraph_16x"));

	InTabManager->RegisterTabSpawner(DefinitionEditorStructureTabId, FOnSpawnTab::CreateSP(this, &FRigMapperDefinitionEditorToolkit::SpawnStructureTab))
		.SetDisplayName(LOCTEXT("RigMapperDefinitionEditorStructureViewName", "Structure"))
		.SetGroup(WorkspaceMenuCategory.ToSharedRef())
		.SetIcon(FSlateIcon(FAppStyle::GetAppStyleSetName(), "Kismet.Tabs.Palette"));

	InTabManager->RegisterTabSpawner(DefinitionEditorDetailsTabId, FOnSpawnTab::CreateSP(this, &FRigMapperDefinitionEditorToolkit::SpawnDetailsTab))
		.SetDisplayName(LOCTEXT("RigMapperDefinitionEditorDetailsViewName", "Details"))
		.SetGroup(WorkspaceMenuCategory.ToSharedRef())
		.SetIcon(FSlateIcon(FAppStyle::GetAppStyleSetName(), "LevelEditor.Tabs.Details"));

	InTabManager->RegisterTabSpawner(DefinitionEditorPreviewTabId, FOnSpawnTab::CreateSP(this, &FRigMapperDefinitionEditorToolkit::SpawnPreviewTab))
		.SetDisplayName(LOCTEXT("RigMapperDefinitionEditorPreviewName", "Preview"))
		.SetGroup(WorkspaceMenuCategory.ToSharedRef())
		.SetIcon(FSlateIcon(FAppStyle::GetAppStyleSetName(), "LevelEditor.Tabs.Viewports"));
	InTabManager->RegisterTabSpawner(DefinitionEditorPosePairsTabId, FOnSpawnTab::CreateSP(this, &FRigMapperDefinitionEditorToolkit::SpawnPosePairsTab))
		.SetDisplayName(LOCTEXT("RigMapperDefinitionEditorPosePairsName", "Pose Pairs"))
		.SetGroup(WorkspaceMenuCategory.ToSharedRef())
		.SetIcon(FSlateIcon(FAppStyle::GetAppStyleSetName(), "Kismet.Tabs.Palette"));
}

void FRigMapperDefinitionEditorToolkit::UnregisterTabSpawners(const TSharedRef<FTabManager>& InTabManager)
{
	InTabManager->UnregisterTabSpawner(DefinitionEditorGraphTabId);
	InTabManager->UnregisterTabSpawner(DefinitionEditorStructureTabId);
	InTabManager->UnregisterTabSpawner(DefinitionEditorDetailsTabId);
	InTabManager->UnregisterTabSpawner(DefinitionEditorPreviewTabId);
	InTabManager->UnregisterTabSpawner(DefinitionEditorPosePairsTabId);
}

FName FRigMapperDefinitionEditorToolkit::GetToolkitFName() const
{
	return FName("RigMapperDefinitionEditor");
}

FText FRigMapperDefinitionEditorToolkit::GetBaseToolkitName() const
{
	return LOCTEXT("RigMapperDefinitionEditorToolkitBaseToolkitName", "Rig Mapper Definition Editor");
}

FString FRigMapperDefinitionEditorToolkit::GetWorldCentricTabPrefix() const
{
	return "Rig Mapper Definition ";
}

FLinearColor FRigMapperDefinitionEditorToolkit::GetWorldCentricTabColorScale() const
{
	return FLinearColor( 0.0f, 0.1f, 0.2f, 0.5f );
}

void FRigMapperDefinitionEditorToolkit::ShowValidationResult(const FRigMapperValidationContext& InContext)
{
	if (!GraphEditor.IsValid())
	{
		return;
	}
	if (TSharedPtr<SRigMapperValidationBanner> Banner = GraphEditor->GetValidationBanner())
	{
		Banner->SetValidationResult(InContext);
		BannerValidatedContentHash = Definition ? Definition->ComputeContentHash() : TOptional<uint32>();
	}
}

void FRigMapperDefinitionEditorToolkit::SaveAsset_Execute()
{
	if (GraphEditor)
	{
		if (URigMapperDefinitionEditorGraph* Graph =
			Cast<URigMapperDefinitionEditorGraph>(GraphEditor->GetEditorGraphObject()))
		{
			// Same rules as OnClose. A conflict is logged by the save hook, which the standard save below reaches.
			if (Graph->IsDefinitionOutOfSync() && !Graph->HasSyncConflictWithDefinition())
			{
				Graph->ApplyToDefinition();
			}

			if (Definition)
			{
				FRigMapperValidationContext Context;
				const bool bValid = Definition->Validate(&Context);
				Definition->InvalidateCache();

				// Log to output log
				Definition->LogAll(Context);
				ShowValidationResult(Context);
			}
		}
	}

	// Standard save
	FAssetEditorToolkit::SaveAsset_Execute();
}

TSharedRef<SDockTab> FRigMapperDefinitionEditorToolkit::SpawnGraphTab(const FSpawnTabArgs& SpawnTabArgs)
{
	check(Definition);
	// todo: search and replace (easy rename inputs, outputs and features)
	// todo: error log
	GraphEditor = SNew(SRigMapperDefinitionGraphEditor, Definition);

	GraphEditor->OnSelectionChanged.BindRaw(this, &FRigMapperDefinitionEditorToolkit::HandleGraphSelectionChanged);
	if (URigMapperDefinitionEditorGraph* Graph =
		Cast<URigMapperDefinitionEditorGraph>(Definition->EditorGraph))
	{
		Graph->OnGraphStructureUpdated.AddRaw(this, &FRigMapperDefinitionEditorToolkit::HandleGraphStructureUpdated);
		Graph->OnDefinitionDirtyStateChanged.AddRaw(this, &FRigMapperDefinitionEditorToolkit::HandleDefinitionDirtyStateChanged);
		HandleDefinitionDirtyStateChanged();
	}
	GraphTab = SNew(SDockTab)
	.TabColorScale(GetTabColorScale())
	.Label(LOCTEXT("RigMapperDefinitionEditorToolkitGraphTab", "Graph"))
	.OnTabClosed_Lambda([WeakToolkit = SharedThis(this).ToWeakPtr()](TSharedRef<SDockTab>)
	{
		if (const TSharedPtr<FRigMapperDefinitionEditorToolkit> Toolkit = WeakToolkit.Pin())
		{
			Toolkit->bGraphTabOpen = false;
			Toolkit->ClearSelection();
		}
	})
	[
		GraphEditor.ToSharedRef()
	];
	bGraphTabOpen = true;

	return GraphTab.ToSharedRef();
}


void FRigMapperDefinitionEditorToolkit::HandleDefinitionPatched(URigMapperDefinition* InPatchedDefinition)
{
	// The delegate is global, so every open definition editor hears every patch. Ignore other assets'.
	if (!InPatchedDefinition || InPatchedDefinition != Definition)
	{
		return;
	}

	/**
	 * Rebuild the graph FROM the definition, discarding the in-memory graph.
	 *
	 * Safe because the patch service is the authority here: it just wrote the definition, so any graph
	 * state that disagrees is stale by construction. Node positions survive - they live on the persisted
	 * UEdGraph and are re-read by ConstructNodes. Hash-gated via SyncGraphFromDefinition: a duplicate
	 * broadcast for a patch already handled by HandleGraphStructureUpdated is a no-op because the
	 * content hash now matches.
	 */
	if (URigMapperDefinitionEditorGraph* Graph = Cast<URigMapperDefinitionEditorGraph>(Definition->EditorGraph))
	{
		Graph->SyncGraphFromDefinition();
	}

	if (StructureView)
	{
		StructureView->RebuildTree();
	}

	// Recompiles the preview's scratch definition from the rebuilt graph, so a patched mapping is visible
	// on the target rig immediately rather than after the next manual Refresh.
	if (PreviewViewModel.IsValid())
	{
		PreviewViewModel->RefreshFromGraph();
	}
	if (PosePairViewModel.IsValid())
	{
		PosePairViewModel->NotifyGraphEdited();
	}
}

void FRigMapperDefinitionEditorToolkit::HandleGraphStructureUpdated()
{
	if (Definition)
	{
		if (URigMapperDefinitionEditorGraph* Graph = Cast<URigMapperDefinitionEditorGraph>(Definition->EditorGraph))
		{
			// Hash-gated: user graph edits do not change the definition, so this is a no-op for those.
			// External mutations (bake, JSON import, details panel) actually resync. Recursion from the
			// resync's own OnGraphStructureUpdated broadcast is also a no-op because the hash now matches.
			Graph->SyncGraphFromDefinition();
		}
	}
	// A conflict resolution can end the conflict without changing the out-of-sync flag, so no dirty-state change is
	// broadcast; recheck the banner, which may describe content the resolution replaced.
	HandleDefinitionDirtyStateChanged();

	if (StructureView)
	{
		StructureView->RebuildTree();
	}

	// A structural change means the compiled mapping is stale; recompile so the preview shows the graph
	// the user is actually looking at rather than the one from before the edit.
	if (PreviewViewModel.IsValid())
	{
		PreviewViewModel->RefreshFromGraph();
	}
	// A proposal reviewed against an older graph must not be silently committed.
	if (PosePairViewModel.IsValid())
	{
		PosePairViewModel->NotifyGraphEdited();
	}
}

bool FRigMapperDefinitionEditorToolkit::HasUnappliedChanges() const
{
	const URigMapperDefinitionEditorGraph* Graph = Definition
		? Cast<URigMapperDefinitionEditorGraph>(Definition->EditorGraph)
		: nullptr;
	return Graph && Graph->IsDefinitionOutOfSync();
}

void FRigMapperDefinitionEditorToolkit::HandleDefinitionDirtyStateChanged()
{
	if (!GraphEditor.IsValid())
	{
		return;
	}

	if (TSharedPtr<SRigMapperValidationBanner> Banner = GraphEditor->GetValidationBanner())
	{
		const URigMapperDefinitionEditorGraph* Graph = Definition
			? Cast<URigMapperDefinitionEditorGraph>(Definition->EditorGraph)
			: nullptr;
		if (BannerValidatedContentHash.IsSet() && (!Definition || Definition->ComputeContentHash() != *BannerValidatedContentHash))
		{
			// Applying the graph or resolving a conflict replaced the content that result describes.
			Banner->Clear();
			BannerValidatedContentHash.Reset();
		}
		if (Graph && Graph->IsDefinitionOutOfSync())
		{
			Banner->SetUnapplied();
		}
		else
		{
			Banner->ClearUnapplied();
		}
	}
}

TSharedRef<IDetailCustomization> FRigMapperDefinitionEditorToolkit::FDetailsViewCustomization::MakeInstance()
{
	return MakeShared<FDetailsViewCustomization>();
}

void FRigMapperDefinitionEditorToolkit::FDetailsViewCustomization::CustomizeDetails(IDetailLayoutBuilder& DetailLayout)
{
	TArray<TWeakObjectPtr<UObject>> Objects;
	DetailLayout.GetObjectsBeingCustomized(Objects);
	
	DetailLayout.EditCategory("Animation|Rig Mapper", LOCTEXT("RigMapperDefinitionElements", "Elements"));
	DetailLayout.HideCategory("Animation");
	DetailLayout.HideCategory("Rig Mapper");
}

TSharedRef<SDockTab> FRigMapperDefinitionEditorToolkit::SpawnDetailsTab(const FSpawnTabArgs& SpawnTabArgs)
{
	FPropertyEditorModule& PropertyModule = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");

	FDetailsViewArgs DetailsViewArgs;
	DetailsViewArgs.bAllowSearch = false;
	DetailsViewArgs.NameAreaSettings = FDetailsViewArgs::HideNameArea;
	DetailsViewArgs.bHideSelectionTip = true;
	DetailsViewArgs.bShowOptions = false;
	DetailsViewArgs.bAllowMultipleTopLevelObjects = false;

	DetailsView = PropertyModule.CreateDetailView(DetailsViewArgs);

	if (Definition)
	{
		Definition->SetFlags(RF_Transactional);
	}

	TSharedRef<SDockTab> DockTab = SNew(SDockTab)
		.TabColorScale(GetTabColorScale())
		.Label(LOCTEXT("ToolkitDetailsTab", "Details"))
		[
			DetailsView.ToSharedRef()
		];

	return DockTab;
}

TSharedRef<SDockTab> FRigMapperDefinitionEditorToolkit::SpawnStructureTab(const FSpawnTabArgs& SpawnTabArgs)
{
	check(Definition);
	URigMapperDefinitionEditorGraph* Graph = Cast<URigMapperDefinitionEditorGraph>(Definition->EditorGraph);
	StructureView = SNew(SRigMapperDefinitionStructureView, Graph);
	StructureView->OnSelectionChanged.BindRaw(this, &FRigMapperDefinitionEditorToolkit::HandleStructureSelectionChanged);
		
	TSharedRef<SDockTab> DockTab = SNew(SDockTab)
	.TabColorScale(GetTabColorScale())
	.Label(LOCTEXT("RigMapperDefinitionEditorToolkitStructureTab", "Structure"))
	[
		StructureView.ToSharedRef()
	];

	return DockTab;
}


TSharedRef<SDockTab> FRigMapperDefinitionEditorToolkit::SpawnPreviewTab(const FSpawnTabArgs& SpawnTabArgs)
{
	TSharedRef<SDockTab> DockTab = SNew(SDockTab)
	.TabColorScale(GetTabColorScale())
	.Label(LOCTEXT("RigMapperDefinitionEditorToolkitPreviewTab", "Preview"));

	if (PreviewScene.IsValid() && PreviewViewModel.IsValid())
	{
		DockTab->SetContent(SAssignNew(PreviewPanel, SRigMapperPreviewPanel, PreviewViewModel.ToSharedRef(), PreviewScene.ToSharedRef()));
	}
	else
	{
		// Reachable only for a definition with no editor graph, which Initialize() otherwise always
		// creates. Say so rather than presenting an empty viewport that looks broken.
		DockTab->SetContent(
			SNew(STextBlock)
			.Text(LOCTEXT("PreviewUnavailable", "Live preview is unavailable for this definition."))
			.AutoWrapText(true));
	}

	return DockTab;
}

TSharedRef<SDockTab> FRigMapperDefinitionEditorToolkit::SpawnPosePairsTab(const FSpawnTabArgs& SpawnTabArgs)
{
	TSharedRef<SDockTab> DockTab = SNew(SDockTab)
	.TabColorScale(GetTabColorScale())
	.Label(LOCTEXT("RigMapperDefinitionEditorToolkitPosePairsTab", "Pose Pairs"));

	if (!PosePairViewModel.IsValid() && Definition)
	{
		// One session per definition, shared with Python and AI toolset callers.
		if (URigMapperAuthoringSubsystem* AuthoringSubsystem = GEditor ? GEditor->GetEditorSubsystem<URigMapperAuthoringSubsystem>() : nullptr)
		{
			PosePairViewModel = AuthoringSubsystem->GetOrCreateSession(Definition);
		}
	}
	if (PosePairViewModel.IsValid())
	{
		if (!PosePairsPanel.IsValid())
		{
			SAssignNew(PosePairsPanel, SRigMapperPosePairsPanel, PosePairViewModel.ToSharedRef());
		}
		DockTab->SetContent(PosePairsPanel.ToSharedRef());
		PosePairViewModel->SetActive(true);
		const TWeakPtr<FRigMapperPoseAuthoringViewModel> WeakSession = PosePairViewModel;
		DockTab->SetOnTabClosed(SDockTab::FOnTabClosedCallback::CreateLambda([WeakSession](TSharedRef<SDockTab>)
		{
			if (const TSharedPtr<FRigMapperPoseAuthoringViewModel> Session = WeakSession.Pin())
			{
				Session->SetActive(false);
			}
		}));
	}
	else
	{
		// Same guard as the Preview tab: reachable only for a definition with no editor graph.
		DockTab->SetContent(
			SNew(STextBlock)
			.Text(LOCTEXT("PosePairsUnavailable", "Pose-pair capture is unavailable for this definition."))
			.AutoWrapText(true));
	}

	return DockTab;
}

TArray<FRigMapperInjectionNode> FRigMapperDefinitionEditorToolkit::MakeInjectionNodes(const TSet<UObject*>& InNodes)
{
	TArray<FRigMapperInjectionNode> InjectionNodes;
	InjectionNodes.Reserve(InNodes.Num());

	for (const UObject* ObjectNode : InNodes)
	{
		// Comment nodes are not URigMapperDefinitionEditorGraphNode and carry no feature type, so they fall
		// out here rather than being reported as a problem - having one in the selection is unremarkable.
		if (const URigMapperDefinitionEditorGraphNode* Node = Cast<URigMapperDefinitionEditorGraphNode>(ObjectNode))
		{
			InjectionNodes.Emplace(Node->NodeName, Node->GetNodeType());
		}
	}

	return InjectionNodes;
}

TArray<FRigMapperInjectionNode> FRigMapperDefinitionEditorToolkit::HandleRequestGraphSelection() const
{
	// Not gated on the graph tab: closing it clears the selection, and the Structure panel, which can stay
	// open, selects through the retained graph editor.
	if (!GraphEditor.IsValid())
	{
		return TArray<FRigMapperInjectionNode>();
	}

	return MakeInjectionNodes(GraphEditor->GetSelectedNodes());
}

void FRigMapperDefinitionEditorToolkit::InvokePreviewTab()
{
	if (const TSharedPtr<FTabManager> Manager = GetTabManager())
	{
		// TryInvokeTab both opens a closed tab and focuses an already-open one, which is exactly the
		// behaviour wanted from a toolbar button that may be pressed either way.
		Manager->TryInvokeTab(FTabId(DefinitionEditorPreviewTabId));
	}
}

void FRigMapperDefinitionEditorToolkit::InvokePosePairsTab()
{
	if (const TSharedPtr<FTabManager> Manager = GetTabManager())
	{
		Manager->TryInvokeTab(FTabId(DefinitionEditorPosePairsTabId));
	}
}

SRigMapperDefinitionGraphEditor* FRigMapperDefinitionEditorToolkit::GetOpenGraphEditor(FString& OutError) const
{
	if (!bGraphTabOpen || !GraphEditor.IsValid() || !Definition)
	{
		OutError = TEXT("The definition graph tab is not open.");
		return nullptr;
	}
	return GraphEditor.Get();
}

bool FRigMapperDefinitionEditorToolkit::SelectNodesByName(const TArray<FString>& InNames, FString& OutError)
{
	SRigMapperDefinitionGraphEditor* OpenGraphEditor = GetOpenGraphEditor(OutError);
	if (!OpenGraphEditor)
	{
		return false;
	}
	URigMapperDefinitionEditorGraph* Graph = Cast<URigMapperDefinitionEditorGraph>(Definition->EditorGraph);
	if (!Graph)
	{
		OutError = TEXT("The definition has no editor graph.");
		return false;
	}

	TArray<FString> Inputs;
	TArray<FString> Features;
	TArray<FString> Outputs;
	TArray<FString> NullOutputs;
	for (const FString& Name : InNames)
	{
		URigMapperDefinitionEditorGraphNode* Feature = Graph->FindFeatureNodeByName(Name);
		URigMapperDefinitionEditorGraphNode* Output = Graph->FindOutputNodeByName(Name);
		if (Feature && Output && Feature->GetNodeType() != ERigMapperFeatureType::Input)
		{
			OutError = FString::Printf(
				TEXT("Node name '%s' is used by both a feature and an output node; rename one first."), *Name);
			return false;
		}
		if (!Feature && !Output)
		{
			OutError = FString::Printf(TEXT("No node named '%s'."), *Name);
			return false;
		}
		URigMapperDefinitionEditorGraphNode* NodesToSelect[2] = { Feature, Output };
		for (int32 Index = 0; Index < 2; ++Index)
		{
			if (!NodesToSelect[Index])
			{
				continue;
			}
			switch (NodesToSelect[Index]->GetNodeType())
			{
			case ERigMapperFeatureType::Input:
				Inputs.Add(Name);
				break;
			case ERigMapperFeatureType::Output:
				Outputs.Add(Name);
				break;
			case ERigMapperFeatureType::NullOutput:
				NullOutputs.Add(Name);
				break;
			default:
				Features.Add(Name);
				break;
			}
		}
	}

	OpenGraphEditor->SelectNodes(Inputs, Features, Outputs, NullOutputs);
	return true;
}

bool FRigMapperDefinitionEditorToolkit::FocusNodeByName(const FString& InName, FString& OutError)
{
	SRigMapperDefinitionGraphEditor* OpenGraphEditor = GetOpenGraphEditor(OutError);
	if (!OpenGraphEditor)
	{
		return false;
	}
	URigMapperDefinitionEditorGraph* Graph = Cast<URigMapperDefinitionEditorGraph>(Definition->EditorGraph);
	if (!Graph)
	{
		OutError = TEXT("The definition has no editor graph.");
		return false;
	}
	URigMapperDefinitionEditorGraphNode* Feature = Graph->FindFeatureNodeByName(InName);
	URigMapperDefinitionEditorGraphNode* Output = Graph->FindOutputNodeByName(InName);
	if (Feature && Output && Feature->GetNodeType() != ERigMapperFeatureType::Input)
	{
		OutError = FString::Printf(
			TEXT("Node name '%s' is used by both a feature and an output node; rename one first."), *InName);
		return false;
	}
	URigMapperDefinitionEditorGraphNode* Node = Output ? Output : Feature;
	if (!Node)
	{
		OutError = FString::Printf(TEXT("No node named '%s'."), *InName);
		return false;
	}
	OpenGraphEditor->FocusNode(Node);
	return true;
}

TArray<FString> FRigMapperDefinitionEditorToolkit::GetSelectedNodeNames() const
{
	// Read from the retained graph editor even while its tab is closed: the Structure panel still selects through
	// it, and closing the tab clears it (see ClearSelection), so it never holds a selection no panel shows.
	TArray<FString> Names;
	if (!GraphEditor.IsValid())
	{
		return Names;
	}
	const TSet<UObject*> Selected = GraphEditor->GetSelectedNodes();
	for (UObject* Object : Selected)
	{
		if (const URigMapperDefinitionEditorGraphNode* Node = Cast<URigMapperDefinitionEditorGraphNode>(Object))
		{
			Names.Add(Node->NodeName);
		}
	}
	return Names;
}

bool FRigMapperDefinitionEditorToolkit::GetFocusState(bool& bOutFocusMode, TArray<FString>& OutFocusedNames, FString& OutError) const
{
	const SRigMapperDefinitionGraphEditor* OpenGraphEditor = GetOpenGraphEditor(OutError);
	if (!OpenGraphEditor)
	{
		return false;
	}
	bOutFocusMode = OpenGraphEditor->IsFocusModeActive();
	OutFocusedNames = OpenGraphEditor->GetFocusedNodeNames();
	return true;
}

bool FRigMapperDefinitionEditorToolkit::ClearFocus(FString& OutError)
{
	SRigMapperDefinitionGraphEditor* OpenGraphEditor = GetOpenGraphEditor(OutError);
	if (!OpenGraphEditor)
	{
		return false;
	}
	OpenGraphEditor->ClearFocus();
	return true;
}

bool FRigMapperDefinitionEditorToolkit::HandleIsPropertyVisible(const FPropertyAndParent& PropertyAndParent)
{
	const int32 ArrayIndex = PropertyAndParent.ArrayIndex;
	const FName PropertyName = PropertyAndParent.Property.GetFName();
	
	if (StructureView->IsSelectionEmpty())
	{
		return true;
	}
	
	if (PropertyAndParent.ParentProperties.Num() > 2)
	{
		return true;
	}
	
	// TODO: turn off visibility logic in the Details Panel for now (MH-13360) as considered confusing to users; we may revisit this
	//if (PropertyNameToNodeTypeMapping.Contains(PropertyName))
	//{
	//	return StructureView->IsNodeOrChildSelected(PropertyNameToNodeTypeMapping[PropertyName], ArrayIndex);
	//}
	return true;
}

void FRigMapperDefinitionEditorToolkit::HandleGraphSelectionChanged(const TSet<UObject*>& Nodes)
{
	// Forwarded unconditionally, ahead of the StructureView/DetailsView guard below: the preview's isolate
	// mode has nothing to do with either of those widgets and must keep working even if this toolkit is
	// ever used without them.
	if (PreviewViewModel.IsValid())
	{
		PreviewViewModel->SetInjectionSelection(MakeInjectionNodes(Nodes));
	}

	if (!StructureView || !DetailsView)
	{
		return;
	}

	StructureView->ClearSelection();
	DetailsView->SetObject(nullptr);
	SelectedGraphNode = nullptr;
	for (const UObject* ObjectNode : Nodes)
	{
		if (const URigMapperDefinitionEditorGraphNode* Node = Cast<URigMapperDefinitionEditorGraphNode>(ObjectNode))
		{
			StructureView->SelectNode(Node->NodeName, Node->GetNodeType(), true);
			if (Nodes.Num() == 1)
			{
				SelectedGraphNode = const_cast<URigMapperDefinitionEditorGraphNode*>(Node);
				DetailsView->SetObject(SelectedGraphNode.Get());
				DetailsView->OnFinishedChangingProperties().Clear();
				DetailsView->OnFinishedChangingProperties().AddRaw(
					this, &FRigMapperDefinitionEditorToolkit::HandleNodePropertyChanged);
			}
		}
		else if (const URigMapperCommentNode* CommentNode = Cast<URigMapperCommentNode>(ObjectNode))
		{
			if (Nodes.Num() == 1)
			{
				DetailsView->SetObject(const_cast<URigMapperCommentNode*>(CommentNode));
				DetailsView->OnFinishedChangingProperties().Clear();
				DetailsView->OnFinishedChangingProperties().AddRaw(
					this, &FRigMapperDefinitionEditorToolkit::HandleNodePropertyChanged);
			}
		}
	}

	if (GraphTab.IsValid())
	{
		FGlobalTabmanager::Get()->SetActiveTab(GraphTab);
	}

	FSlateApplication::Get().ClearKeyboardFocus(EFocusCause::SetDirectly);
	if (GraphEditor)
	{
		GraphEditor->CaptureKeyboard();		
	}
}

void FRigMapperDefinitionEditorToolkit::ClearSelection()
{
	// SelectNodes does not raise the graph's selection callback, so every view it would update is cleared here:
	// the Structure panel and Details view would otherwise keep showing nodes that are no longer selected, and an
	// isolating preview does not poll.
	if (GraphEditor.IsValid())
	{
		GraphEditor->SelectNodes({}, {}, {}, {});
	}
	if (StructureView)
	{
		StructureView->ClearSelection();
	}
	if (DetailsView)
	{
		DetailsView->SetObject(nullptr);
	}
	SelectedGraphNode = nullptr;
	if (PreviewViewModel.IsValid())
	{
		PreviewViewModel->SetInjectionSelection(TArray<FRigMapperInjectionNode>());
	}
}

void FRigMapperDefinitionEditorToolkit::HandleStructureSelectionChanged(ESelectInfo::Type SelectInfo, TArray<FString> SelectedInputs, TArray<FString> SelectedFeatures, TArray<FString> SelectedOutputs, TArray<FString> SelectedNullOutputs)
{
	if (GraphEditor && SelectInfo != ESelectInfo::Direct)
	{
		GraphEditor->SelectNodes(SelectedInputs, SelectedFeatures, SelectedOutputs, SelectedNullOutputs);
		// Push the resulting selection to the preview, because the graph will not update it automatically.
		if (PreviewViewModel.IsValid())
		{
			PreviewViewModel->SetInjectionSelection(HandleRequestGraphSelection());
		}
	}
}

void FRigMapperDefinitionEditorToolkit::HandleNodePropertyChanged(
	const FPropertyChangedEvent& PropertyChangedEvent)
{
	// Refresh the visual appearance of the selected node
	if (GraphEditor.IsValid() && SelectedGraphNode.IsValid())
	{
		// Get selected node and refresh its visual
		GraphEditor->RefreshGraphNode(SelectedGraphNode.Get());
		if (StructureView)
		{
			StructureView->RebuildTree();
		}
	}

	// Retuning a weight or an SDK key changes no structure but changes every value the preview produces,
	// so this needs its own refresh - HandleGraphStructureUpdated does not fire for property edits.
	if (PreviewViewModel.IsValid())
	{
		PreviewViewModel->RefreshFromGraph();
	}
	if (PosePairViewModel.IsValid())
	{
		PosePairViewModel->NotifyGraphEdited();
	}
}

bool FRigMapperDefinitionEditorToolkit::MatchesContext(
	const FTransactionContext& InContext,
	const TArray<TPair<UObject*, FTransactionObjectEvent>>& TransactionObjectContexts) const
{
	for (const TPair<UObject*, FTransactionObjectEvent>& Pair : TransactionObjectContexts)
	{
		for (UObject* Object = Pair.Key; Object != nullptr; Object = Object->GetOuter())
		{
			if (Object == Definition)
			{
				return true;
			}
		}
	}
	return false;
}

void FRigMapperDefinitionEditorToolkit::PostUndo(bool bSuccess)
{
	if (bSuccess && GraphEditor.IsValid())
	{
		if (URigMapperDefinitionEditorGraph* Graph =
			Cast<URigMapperDefinitionEditorGraph>(GraphEditor->GetEditorGraphObject()))
		{
			Graph->RebuildNodeMaps();
			Graph->NotifyGraphChanged();
			Graph->RecomputeDefinitionOutOfSync();
			// Every restored node has run PostEditUndo by now, so the recompute a node deferred would repeat this one.
			URigMapperDefinitionEditorGraphNode::CancelPendingUndoRecompute(Graph);
		}
		SelectedGraphNode = nullptr;
		if (DetailsView)
		{
			DetailsView->SetObject(nullptr);
		}
		if (StructureView) 
		{ 
			StructureView->RebuildTree(); 
		}

		if (PreviewViewModel.IsValid())
		{
			PreviewViewModel->RefreshFromGraph();
		}
		if (PosePairViewModel.IsValid())
		{
			PosePairViewModel->NotifyGraphEdited();
		}
	}
}

void FRigMapperDefinitionEditorToolkit::PostRedo(bool bSuccess)
{
	PostUndo(bSuccess);
}
#undef LOCTEXT_NAMESPACE