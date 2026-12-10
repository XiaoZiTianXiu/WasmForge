// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MovieGraphEditorTestUtilities.h"

#include "Graph/MovieEdGraph.h"
#include "Graph/MovieEdGraphNode.h"
#include "Graph/MovieGraphConfig.h"
#include "Graph/MovieGraphConfigFactory.h"
#include "Graph/MovieGraphNode.h"
#include "Graph/Nodes/MovieGraphCollectionNode.h"

#include "AssetToolsModule.h"
#include "Editor.h"
#include "GraphEditor.h"
#include "IAssetTools.h"
#include "Misc/AutomationTest.h"
#include "Misc/PackageName.h"
#include "Misc/ScopeExit.h"
#include "ObjectTools.h"
#include "ScopedTransaction.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "UObject/Package.h"

namespace UE::MovieGraph::Private::Tests
{
	/**
	* Tests that a node's position, comment, comment bubble state, and enabled state stay in sync between the runtime node and an editor node
	* that already exists:
	* 1) Changes made through the runtime node's setters appear on the editor node, and can be undone
	* 2) Changes made on the editor node still reach the runtime node
	* 3) Setting a value the node already has doesn't notify
	* 4) Opening the graph brings an out-of-sync editor node back in sync, without dirtying the package
	* 5) The bool comment bubble setters raise an error, and change nothing, if the graph's folder can't be written to
	* 6) An editor node replaced by a new editor graph is no longer synced
	*/
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieGraphNodePresentationTest, "VirtualProduction.MovieGraph.NodePresentation", (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter));
	bool FMovieGraphNodePresentationTest::RunTest(const FString& Parameters)
	{
		SetupTest(this);

		UMovieGraphConfig* GraphConfig = CreateNewMovieGraphConfig("MovieGraphNodePresentationTest");
		if (!GraphConfig)
		{
			AddError(TEXT("Unable to create the graph config."));
			return false;
		}

		UMovieGraphCollectionNode* RuntimeNode = GraphConfig->ConstructRuntimeNode<UMovieGraphCollectionNode>();
		UMoviePipelineEdGraph::GetOrCreateEditorGraph(GraphConfig);
		UMoviePipelineEdGraphNodeBase* EditorNode = RuntimeNode ? Cast<UMoviePipelineEdGraphNodeBase>(RuntimeNode->GraphNode) : nullptr;
		if (!EditorNode)
		{
			AddError(TEXT("Unable to create the node and its editor node."));
			return false;
		}

		int32 NumPresentationChanges = 0;
		const FDelegateHandle PresentationChangedHandle = RuntimeNode->OnNodePresentationChangedDelegate.AddLambda(
			[&NumPresentationChanges](const UMovieGraphNode*) { ++NumPresentationChanges; });

		// The node outlives this test (eg, via the undo history), so the binding must not outlive the counter it writes to
		ON_SCOPE_EXIT
		{
			RuntimeNode->OnNodePresentationChangedDelegate.Remove(PresentationChangedHandle);
		};

		// Runtime -> editor
		{
			const FScopedTransaction Transaction(FText::FromString(TEXT("Scripted Presentation Change")));
			RuntimeNode->SetNodePosX(1000);
			RuntimeNode->SetNodePosY(500);
			RuntimeNode->SetNodeComment(TEXT("Lighting"));
			RuntimeNode->SetCommentBubbleVisible(true);
			RuntimeNode->SetCommentBubblePinned(true);
			RuntimeNode->SetDisabled(true);
		}
		TestEqual(TEXT("Each change notifies"), NumPresentationChanges, 6);
		TestEqual(TEXT("Editor node has the runtime node's X position"), EditorNode->NodePosX, 1000);
		TestEqual(TEXT("Editor node has the runtime node's Y position"), EditorNode->NodePosY, 500);
		TestEqual(TEXT("Editor node has the runtime node's comment"), EditorNode->NodeComment, FString(TEXT("Lighting")));
		TestTrue(TEXT("Editor node's comment bubble is visible"), EditorNode->bCommentBubbleVisible);
		TestTrue(TEXT("Editor node's comment bubble is pinned"), EditorNode->bCommentBubblePinned);
		TestEqual(TEXT("Editor node is disabled"), EditorNode->GetDesiredEnabledState(), ENodeEnabledState::Disabled);

		TestTrue(TEXT("Scripted change can be undone"), GEditor && GEditor->UndoTransaction());
		TestEqual(TEXT("Undoing the scripted change restores the runtime node's position"), RuntimeNode->GetNodePosX(), 0);
		TestFalse(TEXT("Undoing the scripted change re-enables the runtime node"), RuntimeNode->IsDisabled());
		TestTrue(TEXT("Undoing the scripted change keeps the editor node in sync"), EditorNode->IsPresentationInSyncWithRuntimeNode());

		TestTrue(TEXT("Scripted change can be redone"), GEditor && GEditor->RedoTransaction());
		TestEqual(TEXT("Redoing the scripted change restores the runtime node's position"), RuntimeNode->GetNodePosX(), 1000);
		TestTrue(TEXT("Redoing the scripted change keeps the editor node in sync"), EditorNode->IsPresentationInSyncWithRuntimeNode());

		RuntimeNode->SetNodeComment(TEXT("lighting"));
		TestTrue(TEXT("A change in case alone is synced"), EditorNode->NodeComment.Equals(TEXT("lighting"), ESearchCase::CaseSensitive));

		RuntimeNode->SetIsCommentBubbleVisible(0);
		RuntimeNode->SetIsCommentBubbleVisible(2);
		TestTrue(TEXT("Any non-zero value shows the comment bubble"), RuntimeNode->IsCommentBubbleVisible() && EditorNode->bCommentBubbleVisible);

		NumPresentationChanges = 0;
		RuntimeNode->SetNodePosX(1000);
		RuntimeNode->SetNodePosY(500);
		RuntimeNode->SetNodeComment(TEXT("lighting"));
		RuntimeNode->SetCommentBubbleVisible(true);
		RuntimeNode->SetCommentBubblePinned(true);
		RuntimeNode->SetDisabled(true);
		TestEqual(TEXT("Setting values the node already has doesn't notify"), NumPresentationChanges, 0);

		// Editor -> runtime. Position is pushed one axis at a time, which must not revert the other axis.
		{
			const FScopedTransaction Transaction(FText::FromString(TEXT("Move Node")));
			EditorNode->Modify();
			EditorNode->NodePosX = 7;
			EditorNode->NodePosY = 9;
		}
		TestEqual(TEXT("Moving the editor node moves the runtime node (X)"), RuntimeNode->GetNodePosX(), 7);
		TestEqual(TEXT("Moving the editor node moves the runtime node (Y)"), RuntimeNode->GetNodePosY(), 9);
		TestTrue(TEXT("Moving the editor node keeps it in sync"), EditorNode->IsPresentationInSyncWithRuntimeNode());

		TestTrue(TEXT("Move can be undone"), GEditor && GEditor->UndoTransaction());
		TestEqual(TEXT("Undoing the move restores the runtime node's position"), RuntimeNode->GetNodePosX(), 1000);
		TestTrue(TEXT("Undoing the move keeps the editor node in sync"), EditorNode->IsPresentationInSyncWithRuntimeNode());

		EditorNode->OnUpdateCommentText(TEXT("Edited in the graph"));
		TestEqual(TEXT("Editing the editor node's comment updates the runtime node"), RuntimeNode->GetNodeComment(), FString(TEXT("Edited in the graph")));
		EditorNode->OnCommentBubbleToggled(false);
		TestFalse(TEXT("Hiding the editor node's comment bubble updates the runtime node"), RuntimeNode->IsCommentBubbleVisible());

		// Opening the graph brings an out-of-sync editor node back in sync
		RuntimeNode->SetNodePosX(300);
		RuntimeNode->SetNodeComment(TEXT("Saved before syncing"));
		EditorNode->NodePosX = -1;
		EditorNode->NodeComment = TEXT("Stale");
		GraphConfig->GetPackage()->SetDirtyFlag(false);
		UMoviePipelineEdGraph::GetOrCreateEditorGraph(GraphConfig);
		TestTrue(TEXT("Opening the graph brings the editor node back in sync"), EditorNode->IsPresentationInSyncWithRuntimeNode());
		TestFalse(TEXT("Opening the graph doesn't dirty the package"), GraphConfig->GetPackage()->IsDirty());

		// A graph in a folder that can't be written to can't be changed through the bool setters
		RuntimeNode->SetCommentBubbleVisible(false);
		RuntimeNode->SetCommentBubblePinned(false);
		{
			static const FName PermissionOwner("MovieGraphNodePresentationTest");
			IAssetTools& AssetTools = FModuleManager::GetModuleChecked<FAssetToolsModule>("AssetTools").Get();
			AssetTools.GetWritableFolderPermissionList()->AddDenyListItem(PermissionOwner, GraphConfig->GetPackage()->GetName());
			ON_SCOPE_EXIT
			{
				AssetTools.GetWritableFolderPermissionList()->UnregisterOwner(PermissionOwner);
			};

			RuntimeNode->SetCommentBubbleVisible(true);
			RuntimeNode->SetCommentBubblePinned(true);
			TestFalse(TEXT("Read-only folder: comment bubble isn't shown"), RuntimeNode->IsCommentBubbleVisible());
			TestFalse(TEXT("Read-only folder: comment bubble isn't pinned"), RuntimeNode->IsCommentBubblePinned());
		}

		// An editor node replaced by a new editor graph is no longer synced
		GraphConfig->PipelineEdGraph = nullptr;
		UMoviePipelineEdGraph::GetOrCreateEditorGraph(GraphConfig);
		UMoviePipelineEdGraphNodeBase* NewEditorNode = Cast<UMoviePipelineEdGraphNodeBase>(RuntimeNode->GraphNode);
		TestTrue(TEXT("A new editor graph creates a new editor node"), NewEditorNode && (NewEditorNode != EditorNode));

		const int32 ReplacedNodePosX = EditorNode->NodePosX;
		RuntimeNode->SetNodePosX(ReplacedNodePosX + 100);
		TestEqual(TEXT("The replaced editor node isn't synced"), EditorNode->NodePosX, ReplacedNodePosX);
		TestTrue(TEXT("The new editor node is synced"), NewEditorNode && NewEditorNode->IsPresentationInSyncWithRuntimeNode());

		return true;
	}

	/** Tests that a scripted change to a node's presentation appears in the graph the editor is showing. */
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieGraphNodePresentationOpenEditorTest, "VirtualProduction.MovieGraph.NodePresentationWithEditorOpen", (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter));
	bool FMovieGraphNodePresentationOpenEditorTest::RunTest(const FString& Parameters)
	{
		SetupTest(this);

		// A uniquely named asset, so the test doesn't depend on what other tests have created
		IAssetTools& AssetTools = FModuleManager::GetModuleChecked<FAssetToolsModule>("AssetTools").Get();
		FString PackageName;
		FString AssetName;
		AssetTools.CreateUniqueAssetName(TEXT("/Game/MovieGraphNodePresentationTest"), FString(), PackageName, AssetName);
		UMovieGraphConfig* GraphConfig = Cast<UMovieGraphConfig>(AssetTools.CreateAsset(
			AssetName, FPackageName::GetLongPackagePath(PackageName), UMovieGraphConfig::StaticClass(), NewObject<UMovieGraphConfigFactory>()));
		UAssetEditorSubsystem* AssetEditorSubsystem = GEditor ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr;
		if (!GraphConfig || !AssetEditorSubsystem)
		{
			AddError(TEXT("Unable to create the graph config or get the asset editor subsystem."));
			return false;
		}

		// Delete the asset afterward so its dirty package doesn't affect later tests or prompt to be saved
		ON_SCOPE_EXIT
		{
			AssetEditorSubsystem->CloseAllEditorsForAsset(GraphConfig);
			constexpr bool bShowConfirmation = false;
			ObjectTools::ForceDeleteObjects({ GraphConfig }, bShowConfirmation);
		};

		UMovieGraphCollectionNode* RuntimeNode = GraphConfig->ConstructRuntimeNode<UMovieGraphCollectionNode>();
		OpenGraphConfigInEditor(GraphConfig);

		UEdGraph* OpenEdGraph = GraphConfig->PipelineEdGraph;
		UMoviePipelineEdGraphNodeBase* EditorNode = RuntimeNode ? Cast<UMoviePipelineEdGraphNodeBase>(RuntimeNode->GraphNode) : nullptr;
		if (!OpenEdGraph || !SGraphEditor::FindGraphEditorForGraph(OpenEdGraph) || !EditorNode)
		{
			AddError(TEXT("The graph isn't open in a graph editor, or the node has no editor node."));
			return false;
		}

		RuntimeNode->SetNodePosX(1000);
		RuntimeNode->SetNodePosY(500);
		RuntimeNode->SetNodeComment(TEXT("Changed while open"));
		RuntimeNode->SetCommentBubbleVisible(true);
		RuntimeNode->SetCommentBubblePinned(true);
		TestTrue(TEXT("The node shown in the editor has the scripted changes"), (EditorNode->GetGraph() == OpenEdGraph) && EditorNode->IsPresentationInSyncWithRuntimeNode());

		return true;
	}
}
