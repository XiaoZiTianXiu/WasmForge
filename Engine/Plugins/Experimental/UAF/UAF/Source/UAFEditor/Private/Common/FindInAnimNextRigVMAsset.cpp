// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "FindInAnimNextRigVMAsset.h"
#include "AnimNextRigVMAsset.h"
#include "AnimNextRigVMAssetEditorData.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "EdGraph/RigVMEdGraph.h"
#include "Editor.h"
#include "EditorUtils.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "GraphEditor.h"
#include "IWorkspaceEditor.h"
#include "IWorkspaceEditorModule.h"
#include "Misc/ScopedSlowTask.h"
#include "RigVMModel/Nodes/RigVMFunctionReferenceNode.h"
#include "RigVMModel/RigVMFunctionLibrary.h"
#include "RigVMModel/RigVMGraph.h"
#include "Settings/UAFEditorUserSettings.h"
#include "Styling/AppStyle.h"
#include "Styling/SlateIconFinder.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Toolkits/ToolkitManager.h"
#include "UncookedOnlyUtils.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Views/STreeView.h"
#include "WorkflowOrientedApp/WorkflowTabManager.h"

#define LOCTEXT_NAMESPACE "FindInAnimNextRigVMAsset"

namespace UE::UAF::Editor
{

//////////////////////////////////////////////////////////////////////////
// FFindInAnimNextRigVMAssetResult

FFindInAnimNextRigVMAssetResult::FFindInAnimNextRigVMAssetResult(const FFindInGraphResult::FCreateParams& InCreateParams)
	: FFindInGraphResult(InCreateParams)
{
}

namespace
{
	/** True if the asset is in the workspace's document set (directly or as a reference). */
	bool WorkspaceContainsAsset(const TSharedPtr<UE::Workspace::IWorkspaceEditor>& WorkspaceEditor, const UUAFRigVMAsset* Asset)
	{
		if (!WorkspaceEditor || !Asset)
		{
			return false;
		}
		TArray<FAssetData> KnownAssets;
		constexpr bool bIncludeReferences = true;
		WorkspaceEditor->GetAssets(KnownAssets, bIncludeReferences);
		const FSoftObjectPath AssetPath(Asset);
		for (const FAssetData& Known : KnownAssets)
		{
			if (Known.GetSoftObjectPath() == AssetPath)
			{
				return true;
			}
		}
		return false;
	}

	// Mirrors the UBlueprintGeneratedClass branch in FBlueprintEditor::JumpToHyperlink.
	TSharedPtr<UE::Workspace::IWorkspaceEditor> OpenForeignAssetEditor(UUAFRigVMAsset* ForeignAsset)
	{
		if (!ForeignAsset || !GEditor)
		{
			return nullptr;
		}
		UAssetEditorSubsystem* AssetEditorSubsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
		if (!AssetEditorSubsystem)
		{
			return nullptr;
		}
		if (!AssetEditorSubsystem->OpenEditorForAsset(ForeignAsset))
		{
			return nullptr;
		}
		const TSharedPtr<IToolkit> ForeignToolkit = FToolkitManager::Get().FindEditorForAsset(ForeignAsset);
		return StaticCastSharedPtr<UE::Workspace::IWorkspaceEditor>(ForeignToolkit);
	}

	FDocumentTracker::EOpenDocumentCause GetFindResultOpenCause()
	{
		if (const UUAFEditorUserSettings* Settings = GetDefault<UUAFEditorUserSettings>())
		{
			if (!Settings->bAutoOpenFindResultsInSeparateTabs)
			{
				return FDocumentTracker::NavigatingCurrentDocument;
			}
		}
		return FDocumentTracker::OpenNewDocument;
	}
}

void FFindInAnimNextRigVMAssetResult::JumpToNode(TWeakPtr<FAssetEditorToolkit> AssetEditorToolkit, const UEdGraphNode* InNode) const
{
	if (!InNode)
	{
		return;
	}

	const UEdGraph* NodeGraph = InNode->GetGraph();
	if (!NodeGraph)
	{
		return;
	}

	auto TryJumpInOpenEditor = [InNode, NodeGraph]() -> bool
	{
		if (TSharedPtr<SGraphEditor> GraphEditor = SGraphEditor::FindGraphEditorForGraph(NodeGraph))
		{
			GraphEditor->JumpToNode(InNode, false);
			return true;
		}
		return false;
	};

	const FDocumentTracker::EOpenDocumentCause OpenCause = GetFindResultOpenCause();

	// Have the parent group open the right graph with full UAF context, then retry.
	if (TSharedPtr<FFindInGraphGroupResult> ParentGroup = GetFirstParentGroup())
	{
		ParentGroup->SelectGroup(AssetEditorToolkit);
		if (TryJumpInOpenEditor())
		{
			return;
		}
	}

	// Fallback: no group ancestor or the group didn't surface this graph, open it directly.
	UEdGraph* EdGraph = const_cast<UEdGraph*>(NodeGraph);
	UUAFRigVMAsset* OwningAsset = EdGraph->GetTypedOuter<UUAFRigVMAsset>();
	if (!OwningAsset)
	{
		return;
	}

	TSharedPtr<UE::Workspace::IWorkspaceEditor> WorkspaceEditor = StaticCastSharedPtr<UE::Workspace::IWorkspaceEditor>(AssetEditorToolkit.Pin());
	if (WorkspaceEditor && WorkspaceContainsAsset(WorkspaceEditor, OwningAsset))
	{
		// Same-workspace asset: OpenObjects can surface the graph here.
		WorkspaceEditor->OpenObjects({ EdGraph }, OpenCause);
		TryJumpInOpenEditor();
		return;
	}

	// Foreign asset (or current toolkit isn't a workspace editor): spawn the asset's own editor.
	if (TSharedPtr<UE::Workspace::IWorkspaceEditor> ForeignWorkspaceEditor = OpenForeignAssetEditor(OwningAsset))
	{
		ForeignWorkspaceEditor->OpenObjects({ EdGraph }, OpenCause);
	}
	// The foreign editor registered its graph widget during construction, so the global lookup in
	// TryJumpInOpenEditor now resolves it.
	TryJumpInOpenEditor();
}


//////////////////////////////////////////////////////////////////////////
// FFindInAnimNextRigVMAssetGroupResult

FFindInAnimNextRigVMAssetGroupResult::FFindInAnimNextRigVMAssetGroupResult(const FFindInGraphResult::FCreateParams& InBaseParams, const FFindInGraphGroupResult::FGroupCreateParams& InGroupParams)
	: FFindInGraphGroupResult(InBaseParams, InGroupParams)
{
}

void FFindInAnimNextRigVMAssetGroupResult::SelectGroup(TWeakPtr<FAssetEditorToolkit> AssetEditorToolkit)
{
	const UObject* Target = TargetObject.Get();
	if (!Target)
	{
		return;
	}

	if (TSharedPtr<UE::Workspace::IWorkspaceEditor> WorkspaceEditor = StaticCastSharedPtr<UE::Workspace::IWorkspaceEditor>(AssetEditorToolkit.Pin()))
	{
		const FDocumentTracker::EOpenDocumentCause OpenCause = GetFindResultOpenCause();

		// Function-graph row: route through the shared UAF open path so the tab keeps full outliner context.
		if (const URigVMFunctionReferenceNode* FunctionReferenceNode = Cast<URigVMFunctionReferenceNode>(Target))
		{
			if (FunctionReferenceNode->IsReferencedNodeLoaded())
			{
				if (URigVMLibraryNode* FunctionDefinition = FunctionReferenceNode->LoadReferencedNode())
				{
					if (FUtils::OpenFunctionInWorkspace(WorkspaceEditor.ToSharedRef(), FunctionDefinition, OpenCause))
					{
						return;
					}
				}
			}
		}

		// Double-clicking a function reference will open the Shared Variable instead of the function unless we explicitly open the function.
		if (const URigVMLibraryNode* FunctionDefinition = Cast<URigVMLibraryNode>(Target))
		{
			if (FUtils::OpenFunctionInWorkspace(WorkspaceEditor.ToSharedRef(), FunctionDefinition, OpenCause))
			{
				return;
			}
		}

		if (const UUAFRigVMAsset* TargetAsset = Cast<UUAFRigVMAsset>(Target))
		{
			if (!WorkspaceContainsAsset(WorkspaceEditor, TargetAsset))
			{
				OpenForeignAssetEditor(const_cast<UUAFRigVMAsset*>(TargetAsset));
				return;
			}
		}

		// @TODO: Make `OpenObjects` const, requires some wide but reasonable workspace refactors
		WorkspaceEditor->OpenObjects({ const_cast<UObject*>(Target) }, OpenCause);
		return;
	}

	// Toolkit isn't a workspace editor, fall through to the engine-wide AssetEditorSubsystem path.
	FFindInGraphGroupResult::SelectGroup(AssetEditorToolkit);
}


//////////////////////////////////////////////////////////////////////////
// SFindInAnimNextRigVMAsset

void SFindInAnimNextRigVMAsset::Construct(const FArguments& InArgs, TSharedPtr<FAssetEditorToolkit> InAssetEditorToolkit)
{
	SFindInGraph::Construct(InArgs, InAssetEditorToolkit);
}

void SFindInAnimNextRigVMAsset::OnExtendSearchBarRow(TSharedRef<SHorizontalBox> InExtensionBox)
{
	// Add a scope-picker combo to the right of the search box.
	InExtensionBox->AddSlot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(4.f, 0.f, 0.f, 0.f)
		[
			SNew(SComboButton)
			.ToolTipText(LOCTEXT("ScopeButtonToolTip", "Choose the search scope: Asset, Workspace, or Project"))
			.OnGetMenuContent(this, &SFindInAnimNextRigVMAsset::BuildScopeMenu)
			.ButtonContent()
			[
				SNew(SImage)
				.Image_Lambda([this]() -> const FSlateBrush*
				{
					return UE::UAF::Editor::GetIconFromSearchScope(CurrentSearchScope).GetIcon();
				})
			]
		];
}

TSharedRef<SWidget> SFindInAnimNextRigVMAsset::BuildScopeMenu()
{
	FMenuBuilder MenuBuilder(/*bShouldCloseWindowAfterMenuSelection=*/true, /*InCommandList=*/nullptr);

	if (UEnum* ScopeEnum = StaticEnum<ESearchScope>())
	{
		for (int32 Index = 0; Index < ScopeEnum->NumEnums(); ++Index)
		{
			const uint64 Value = ScopeEnum->GetValueByIndex(Index);
			if (Value == ScopeEnum->GetMaxEnumValue())
			{
				continue;
			}
			const ESearchScope TypedValue = static_cast<ESearchScope>(Value);

			MenuBuilder.AddMenuEntry(
				ScopeEnum->GetDisplayNameTextByIndex(Index),
				ScopeEnum->GetToolTipTextByIndex(Index),
				UE::UAF::Editor::GetIconFromSearchScope(TypedValue),
				FUIAction(
					FExecuteAction::CreateSP(this, &SFindInAnimNextRigVMAsset::SetSearchScope, TypedValue),
					FCanExecuteAction::CreateSP(this, &SFindInAnimNextRigVMAsset::IsSearchScopeEnabled, TypedValue),
					FGetActionCheckState::CreateSP(this, &SFindInAnimNextRigVMAsset::IsCurrentSearchScope, TypedValue)),
				NAME_None,
				EUserInterfaceActionType::RadioButton);
		}
	}

	return MenuBuilder.MakeWidget();
}

void SFindInAnimNextRigVMAsset::SetSearchScope(ESearchScope InSearchScope)
{
	if (CurrentSearchScope == InSearchScope)
	{
		return;
	}
	
	CurrentSearchScope = InSearchScope;

	// Re-run the current search against the new scope.
	InitiateSearch();
}

bool SFindInAnimNextRigVMAsset::IsSearchScopeEnabled(ESearchScope InSearchScope) const
{
	if (InSearchScope == ESearchScope::Workspace || InSearchScope == ESearchScope::Asset)
	{
		return AssetEditorToolkitPtr.IsValid();
	}

	// @TODO: Purposely disable ESearchScope::Project until I can figure out SlowTask. It currently crashes in existing content too.
	return false;
}

ECheckBoxState SFindInAnimNextRigVMAsset::IsCurrentSearchScope(ESearchScope InSearchScope) const
{
	return CurrentSearchScope == InSearchScope ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
}

TSharedPtr<FFindInGraphResult> SFindInAnimNextRigVMAsset::MakeSearchResult(const FFindInGraphResult::FCreateParams& InParams)
{
	return MakeShared<FFindInAnimNextRigVMAssetResult>(InParams);
}

TSharedPtr<FFindInGraphGroupResult> SFindInAnimNextRigVMAsset::MakeGroupSearchResult(const FFindInGraphResult::FCreateParams& InBaseParams, const FFindInGraphGroupResult::FGroupCreateParams& InGroupParams)
{
	return MakeShared<FFindInAnimNextRigVMAssetGroupResult>(InBaseParams, InGroupParams);
}

void SFindInAnimNextRigVMAsset::GetGroupHierarchyForGraph(const UEdGraph* Graph, TArray<FFindInGraphGroupResult::FGroupCreateParams>& OutGroups) const
{
	if (!Graph)
	{
		return;
	}

	// Find owning assets, ex: SharedVariables
	UUAFRigVMAsset* OwningAsset = Graph->GetTypedOuter<UUAFRigVMAsset>();
	if (OwningAsset)
	{
		FFindInGraphGroupResult::FGroupCreateParams AssetGroup;
		AssetGroup.GroupKey = FName(*OwningAsset->GetPathName());
		AssetGroup.DisplayText = OwningAsset->GetFName().ToString();
		AssetGroup.CategoryText = LOCTEXT("AssetCategory", "Asset");
		AssetGroup.TargetObject = OwningAsset;
		AssetGroup.IconBrush = FSlateIconFinder::FindIconBrushForClass(OwningAsset->GetClass());
		OutGroups.Add(MoveTemp(AssetGroup));
	}

	// RigVM appends _SubGraph for graph names, remove that
	FString GraphName = Graph->GetFName().ToString();
	GraphName.RemoveFromEnd("_SubGraph");

	// Detect the owning function node so a function-graph hit opens the function rather than the host asset.
	const URigVMLibraryNode* OwningFunctionLibraryNode = nullptr;
	if (const URigVMEdGraph* RigVMEdGraph = Cast<URigVMEdGraph>(Graph))
	{
		if (const URigVMGraph* Model = RigVMEdGraph->GetModel())
		{
			OwningFunctionLibraryNode = Model->GetTypedOuter<URigVMLibraryNode>();
		}
	}

	FFindInGraphGroupResult::FGroupCreateParams GraphGroup;
	GraphGroup.GroupKey = Graph->GetFName();
	GraphGroup.DisplayText = GraphName;
	GraphGroup.CategoryText = LOCTEXT("GraphCategory", "Graph");
	GraphGroup.IconBrush = FAppStyle::GetBrush(TEXT("GraphEditor.Function_16x"));

	// Pick the most specific target so SelectGroup can open the right thing:
	// 1. OwningFunctionLibraryNode: graph belongs to a function definition; opens via FUtils::OpenFunctionInWorkspace.
	// 2. OwningAsset: regular event/anim graphs; opens the host asset.
	// 3. Graph: fallback.
	if (OwningFunctionLibraryNode)
	{
		GraphGroup.TargetObject = OwningFunctionLibraryNode;
	}
	else if (OwningAsset)
	{
		GraphGroup.TargetObject = OwningAsset;
	}
	else
	{
		GraphGroup.TargetObject = Graph;
	}

	OutGroups.Add(MoveTemp(GraphGroup));
}

void SFindInAnimNextRigVMAsset::MatchTokens(const TArray<FString>& Tokens)
{
	UUAFRigVMAsset* FocusedAsset = nullptr;
	TSharedPtr<UE::Workspace::IWorkspaceEditor> WorkspaceEditor = StaticCastSharedPtr<UE::Workspace::IWorkspaceEditor>(AssetEditorToolkitPtr.Pin());
	if (WorkspaceEditor)
	{
		const UE::Workspace::FWorkspaceDocument& FocusedDocument = WorkspaceEditor->GetFocusedWorkspaceDocument();
		if (UUAFRigVMAsset* DirectAsset = FocusedDocument.GetTypedObject<UUAFRigVMAsset>())
		{
			FocusedAsset = DirectAsset;
		}
		else if (UEdGraph* Graph = FocusedDocument.GetTypedObject<UEdGraph>())
		{
			FocusedAsset = Graph->GetTypedOuter<UUAFRigVMAsset>();
		}
		else if (const UObject* FocusedObject = FocusedDocument.Object)
		{
			FocusedAsset = FocusedObject->GetTypedOuter<UUAFRigVMAsset>();
		}
	}

	// Resolve the current scope into the set of assets to search.
	TArray<UUAFRigVMAsset*> AssetsToSearch;
	switch (CurrentSearchScope)
	{
	case ESearchScope::Asset:
		if (FocusedAsset)
		{
			AssetsToSearch.AddUnique(FocusedAsset);
		}
		break;

	case ESearchScope::Workspace:
		if (WorkspaceEditor.IsValid())
		{
			TArray<FAssetData> Assets;
			constexpr bool bIncludeAssetReferences = true;
			WorkspaceEditor->GetAssets(Assets, bIncludeAssetReferences);
			for (const FAssetData& AssetData : Assets)
			{
				// @TODO: This will skip assets that aren't UUAFRigVMAssets. Need a better way that doesn't imply checking every single type manually that doesn't load the asset.
				if (!AssetData.IsInstanceOf(UUAFRigVMAsset::StaticClass()))
				{
					continue;
				}
				if (UUAFRigVMAsset* Asset = Cast<UUAFRigVMAsset>(AssetData.GetAsset()))
				{
					AssetsToSearch.AddUnique(Asset);
				}
			}
		}
		else if (FocusedAsset)
		{
			// No workspace context — fall back to the focused asset rather than searching nothing.
			AssetsToSearch.AddUnique(FocusedAsset);
		}
		break;

	case ESearchScope::Global:
	{
		IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
		TArray<FAssetData> Assets;
		AssetRegistry.GetAssetsByClass(UUAFRigVMAsset::StaticClass()->GetClassPathName(), Assets, /*bSearchSubClasses=*/true);
		for (const FAssetData& AssetData : Assets)
		{
			if (UUAFRigVMAsset* Asset = Cast<UUAFRigVMAsset>(AssetData.GetAsset()))
			{
				AssetsToSearch.AddUnique(Asset);
			}
		}
		break;
	}
	}

	// @TODO: This is not actually behaving like a slow task, and is still a blocking function.
	const bool bShowSlowTask = (CurrentSearchScope == ESearchScope::Global) && (AssetsToSearch.Num() > 8);
	FScopedSlowTask SlowTask(bShowSlowTask ? static_cast<float>(AssetsToSearch.Num()) : 0.f, LOCTEXT("FindInProject", "Searching UAF assets..."));
	if (bShowSlowTask)
	{
		SlowTask.MakeDialog();
	}

	for (UUAFRigVMAsset* Asset : AssetsToSearch)
	{
		if (bShowSlowTask)
		{
			SlowTask.EnterProgressFrame(1.f);
		}
		UUAFRigVMAssetEditorData* EditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData<UUAFRigVMAssetEditorData>(Asset);
		if (!EditorData)
		{
			continue;
		}
		// GetAllEdGraphs() returns parents and their subgraphs flat; SFindInGraph::MatchTokensInGraph already
		// recurses into subgraphs, so walk only top-level graphs (whose outer isn't another graph in the set)
		// to avoid visiting a subgraph twice.
		const TArray<UEdGraph*> AllGraphs = EditorData->GetAllEdGraphs();
		const TSet<UEdGraph*> AllGraphsSet(AllGraphs);
		for (UEdGraph* Graph : AllGraphs)
		{
			if (Graph && !AllGraphsSet.Contains(Cast<UEdGraph>(Graph->GetOuter())))
			{
				MatchTokensInGraph(Graph, Tokens);
			}
		}
	}
}

bool SFindInAnimNextRigVMAsset::MatchTokensInNode(const UEdGraphNode* Node, const TArray<FString>& Tokens)
{
	// No need to match tokens in node since we're searching assets by workspace now.
	// Extend this if we plan to support searching assets not represented in the workspace outliner.
	return false;
}


/////////////////////////////////////////////////////

} // namespace UE::UAF::Editor

#undef LOCTEXT_NAMESPACE

