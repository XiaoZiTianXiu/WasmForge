// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MovieGraphEditorTestUtilities.h"

#include "Graph/MovieEdGraph.h"
#include "Graph/MovieGraphConfig.h"
#include "Graph/MovieGraphConfigFactory.h"
#include "Graph/MovieGraphNode.h"
#include "Graph/Nodes/MovieGraphCollectionNode.h"

#include "AssetToolsModule.h"
#include "EdGraphNode_Comment.h"
#include "Editor.h"
#include "GraphEditor.h"
#include "IAssetTools.h"
#include "Misc/AutomationTest.h"
#include "Misc/PackageName.h"
#include "Misc/ScopeExit.h"
#include "ObjectTools.h"
#include "Subsystems/AssetEditorSubsystem.h"

#include <limits>

namespace UE::MovieGraph::Private::Tests
{
	bool AreCommentBoxesEqual(const FMovieGraphCommentBox& InA, const FMovieGraphCommentBox& InB)
	{
		return InA.Id == InB.Id
			&& InA.Text == InB.Text
			&& InA.Position == InB.Position
			&& InA.Size == InB.Size
			&& InA.Color == InB.Color
			&& InA.FontSize == InB.FontSize;
	}

	/**
	* Tests the comment box API on a graph that has never been opened in the editor:
	* 1) Reading comment boxes doesn't create the editor graph
	* 2) Adding a comment box creates and initializes the editor graph, and applies the exact (unsnapped) values
	* 3) Comment boxes can be listed, updated and removed, and removal can be undone
	* 4) Nodes inside a comment box are found by position
	* 5) Invalid input raises an error and changes nothing
	*/
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieGraphCommentBoxTest, "VirtualProduction.MovieGraph.CommentBoxes", (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter));
	bool FMovieGraphCommentBoxTest::RunTest(const FString& Parameters)
	{
		SetupTest(this);

		UMovieGraphConfig* GraphConfig = CreateNewMovieGraphConfig("MovieGraphCommentBoxTest");
		if (!GraphConfig)
		{
			AddError(TEXT("Unable to create the graph config."));
			return false;
		}

		UMovieGraphCollectionNode* InsideNode = GraphConfig->ConstructRuntimeNode<UMovieGraphCollectionNode>();
		UMovieGraphCollectionNode* OnEdgeNode = GraphConfig->ConstructRuntimeNode<UMovieGraphCollectionNode>();
		UMovieGraphCollectionNode* OutsideNode = GraphConfig->ConstructRuntimeNode<UMovieGraphCollectionNode>();
		InsideNode->SetNodePosX(500);
		InsideNode->SetNodePosY(400);
		OnEdgeNode->SetNodePosX(745);
		OnEdgeNode->SetNodePosY(358);
		OutsideNode->SetNodePosX(1000);
		OutsideNode->SetNodePosY(1000);

		TestTrue(TEXT("A new graph has no comment boxes"), GraphConfig->GetCommentBoxes().IsEmpty());
		TestNull(TEXT("Reading comment boxes doesn't create the editor graph"), GraphConfig->PipelineEdGraph.Get());

		// Add
		FMovieGraphCommentBox Requested;
		Requested.Text = TEXT("Lighting");
		Requested.Position = FVector2D(105.0, 37.0);
		Requested.Size = FVector2D(640.4, 320.6);
		Requested.Color = FLinearColor(1.0f, 0.25f, 0.1f);
		Requested.FontSize = 24;

		const FMovieGraphCommentBox Added = GraphConfig->AddCommentBox(Requested);
		TestTrue(TEXT("Added comment box has an Id"), Added.Id.IsValid());
		TestEqual(TEXT("Added comment box has the requested text"), Added.Text, Requested.Text);
		TestEqual(TEXT("Added comment box has the requested position, not snapped to the grid"), Added.Position, FVector2D(105.0, 37.0));
		TestEqual(TEXT("Added comment box size is rounded to whole units"), Added.Size, FVector2D(640.0, 321.0));
		TestEqual(TEXT("Added comment box has the requested color"), Added.Color, Requested.Color);
		TestEqual(TEXT("Added comment box has the requested font size"), Added.FontSize, 24);

		UMoviePipelineEdGraph* EdGraph = Cast<UMoviePipelineEdGraph>(GraphConfig->PipelineEdGraph);
		if (!EdGraph)
		{
			AddError(TEXT("Adding a comment box didn't create the editor graph."));
			return false;
		}
		TestTrue(TEXT("Editor graph has editor nodes for existing runtime nodes"), InsideNode->GraphNode && InsideNode->GraphNode->GetGraph() == EdGraph);
		TestTrue(TEXT("Comment box is a comment node in the editor graph"),
			EdGraph->Nodes.ContainsByPredicate([&Added](const UEdGraphNode* InNode)
			{
				return InNode && InNode->IsA<UEdGraphNode_Comment>() && InNode->NodeGuid == Added.Id;
			}));

		// List
		TArray<FMovieGraphCommentBox> CommentBoxes = GraphConfig->GetCommentBoxes();
		TestTrue(TEXT("Added comment box is listed"), CommentBoxes.Num() == 1 && AreCommentBoxesEqual(CommentBoxes[0], Added));

		FMovieGraphCommentBox SecondRequested;
		SecondRequested.Text = TEXT("Outputs");
		const FMovieGraphCommentBox SecondAdded = GraphConfig->AddCommentBox(SecondRequested);
		TestTrue(TEXT("Second comment box has its own Id"), SecondAdded.Id.IsValid() && SecondAdded.Id != Added.Id);
		TestEqual(TEXT("Both comment boxes are listed"), GraphConfig->GetCommentBoxes().Num(), 2);

		// Update
		FMovieGraphCommentBox Updated = Added;
		Updated.Text = TEXT("Lighting (updated)");
		Updated.Position = FVector2D(400.0, 300.0);
		Updated.Size = FVector2D(345.0, 200.0);
		Updated.Color = FLinearColor::Green;
		Updated.FontSize = 30;
		GraphConfig->UpdateCommentBox(Updated);

		CommentBoxes = GraphConfig->GetCommentBoxes();
		const FMovieGraphCommentBox* ListedUpdated = CommentBoxes.FindByPredicate([&Added](const FMovieGraphCommentBox& InCommentBox) { return InCommentBox.Id == Added.Id; });
		const FMovieGraphCommentBox* ListedSecond = CommentBoxes.FindByPredicate([&SecondAdded](const FMovieGraphCommentBox& InCommentBox) { return InCommentBox.Id == SecondAdded.Id; });
		TestTrue(TEXT("Updated comment box has the new values"), ListedUpdated && AreCommentBoxesEqual(*ListedUpdated, Updated));
		TestTrue(TEXT("Updating one comment box leaves the other alone"), ListedSecond && AreCommentBoxesEqual(*ListedSecond, SecondAdded));

		// Containment (the box spans 400-745 x 300-500)
		const TArray<UMovieGraphNode*> NodesInCommentBox = GraphConfig->GetNodesInCommentBox(Updated.Id);
		TestTrue(TEXT("Node inside the comment box is found"), NodesInCommentBox.Contains(InsideNode));
		TestTrue(TEXT("Node on the comment box's edge is found"), NodesInCommentBox.Contains(OnEdgeNode));
		TestFalse(TEXT("Node outside the comment box is not found"), NodesInCommentBox.Contains(OutsideNode));

		// Remove, then undo
		GraphConfig->RemoveCommentBox(Added.Id);
		CommentBoxes = GraphConfig->GetCommentBoxes();
		TestTrue(TEXT("Removed comment box is gone and the other remains"), CommentBoxes.Num() == 1 && CommentBoxes[0].Id == SecondAdded.Id);
		TestEqual(TEXT("Removing a comment box leaves its nodes in the graph"), GraphConfig->GetNodes().Num(), 3);

		TestTrue(TEXT("Removal can be undone"), GEditor && GEditor->UndoTransaction());
		TestEqual(TEXT("Undoing the removal restores the comment box"), GraphConfig->GetCommentBoxes().Num(), 2);
		GraphConfig->RemoveCommentBox(Added.Id);

		// Invalid input changes nothing. Outside of a script call RaiseScriptError is a no-op, so only the outcome is checked here.
		auto TestNothingAdded = [this, GraphConfig](const TCHAR* InWhat, const FMovieGraphCommentBox& InCommentBox)
		{
			const FMovieGraphCommentBox Result = GraphConfig->AddCommentBox(InCommentBox);
			TestTrue(FString::Printf(TEXT("%s: nothing is added"), InWhat), !Result.Id.IsValid() && GraphConfig->GetCommentBoxes().Num() == 1);
		};
		auto WithSize = [](const FVector2D& InSize)
		{
			FMovieGraphCommentBox CommentBox;
			CommentBox.Size = InSize;
			return CommentBox;
		};
		auto WithFontSize = [](const int32 InFontSize)
		{
			FMovieGraphCommentBox CommentBox;
			CommentBox.FontSize = InFontSize;
			return CommentBox;
		};
		auto WithPosition = [](const FVector2D& InPosition)
		{
			FMovieGraphCommentBox CommentBox;
			CommentBox.Position = InPosition;
			return CommentBox;
		};

		TestNothingAdded(TEXT("Zero width"), WithSize(FVector2D(0.0, 100.0)));
		TestNothingAdded(TEXT("Negative height"), WithSize(FVector2D(100.0, -5.0)));
		TestNothingAdded(TEXT("NaN size"), WithSize(FVector2D(std::numeric_limits<double>::quiet_NaN(), 100.0)));
		TestNothingAdded(TEXT("Infinite size"), WithSize(FVector2D(100.0, std::numeric_limits<double>::infinity())));
		TestNothingAdded(TEXT("Font size 0"), WithFontSize(0));
		TestNothingAdded(TEXT("Font size 1001"), WithFontSize(1001));
		TestNothingAdded(TEXT("Size beyond int32"), WithSize(FVector2D(3.0e9, 100.0)));
		TestNothingAdded(TEXT("Infinite position"), WithPosition(FVector2D(std::numeric_limits<double>::infinity(), 0.0)));
		TestNothingAdded(TEXT("Huge position"), WithPosition(FVector2D(0.0, 1.0e300)));
		TestNothingAdded(TEXT("Position that rounds past int32"), WithPosition(FVector2D(2147483647.6, 0.0)));

		FMovieGraphCommentBox InvalidUpdate = SecondAdded;
		InvalidUpdate.Text = TEXT("Should not be applied");
		InvalidUpdate.Size = FVector2D(0.0, 0.0);
		GraphConfig->UpdateCommentBox(InvalidUpdate);
		CommentBoxes = GraphConfig->GetCommentBoxes();
		TestTrue(TEXT("Invalid update changes nothing"), CommentBoxes.Num() == 1 && AreCommentBoxesEqual(CommentBoxes[0], SecondAdded));

		FMovieGraphCommentBox UnknownCommentBox = SecondAdded;
		UnknownCommentBox.Id = FGuid::NewGuid();
		UnknownCommentBox.Text = TEXT("Should not be applied");
		GraphConfig->UpdateCommentBox(UnknownCommentBox);
		CommentBoxes = GraphConfig->GetCommentBoxes();
		TestTrue(TEXT("Updating an unknown comment box changes nothing"), CommentBoxes.Num() == 1 && AreCommentBoxesEqual(CommentBoxes[0], SecondAdded));

		GraphConfig->RemoveCommentBox(UnknownCommentBox.Id);
		TestEqual(TEXT("Removing an unknown comment box removes nothing"), GraphConfig->GetCommentBoxes().Num(), 1);
		TestTrue(TEXT("Unknown comment box contains no nodes"), GraphConfig->GetNodesInCommentBox(UnknownCommentBox.Id).IsEmpty());

		// A graph in a folder that can't be written to can't be changed
		{
			static const FName PermissionOwner("MovieGraphCommentBoxTest");
			IAssetTools& AssetTools = FModuleManager::GetModuleChecked<FAssetToolsModule>("AssetTools").Get();
			AssetTools.GetWritableFolderPermissionList()->AddDenyListItem(PermissionOwner, GraphConfig->GetPackage()->GetName());
			ON_SCOPE_EXIT
			{
				AssetTools.GetWritableFolderPermissionList()->UnregisterOwner(PermissionOwner);
			};

			TestNothingAdded(TEXT("Read-only folder"), FMovieGraphCommentBox());

			FMovieGraphCommentBox ReadOnlyUpdate = SecondAdded;
			ReadOnlyUpdate.Text = TEXT("Should not be applied");
			GraphConfig->UpdateCommentBox(ReadOnlyUpdate);
			GraphConfig->RemoveCommentBox(SecondAdded.Id);
			CommentBoxes = GraphConfig->GetCommentBoxes();
			TestTrue(TEXT("Read-only folder: update and remove change nothing"), CommentBoxes.Num() == 1 && AreCommentBoxesEqual(CommentBoxes[0], SecondAdded));
		}

		return true;
	}

	/**
	* Tests adding a comment box while the graph is open in the editor:
	* 1) The comment box is added to the graph the editor is showing
	* 2) The comment box survives the editor closing (which persists editor-only nodes)
	*/
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieGraphCommentBoxOpenEditorTest, "VirtualProduction.MovieGraph.CommentBoxesWithEditorOpen", (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter));
	bool FMovieGraphCommentBoxOpenEditorTest::RunTest(const FString& Parameters)
	{
		SetupTest(this);

		// A uniquely named asset, so the test doesn't depend on what other tests have created
		IAssetTools& AssetTools = FModuleManager::GetModuleChecked<FAssetToolsModule>("AssetTools").Get();
		FString PackageName;
		FString AssetName;
		AssetTools.CreateUniqueAssetName(TEXT("/Game/MovieGraphCommentBoxTest"), FString(), PackageName, AssetName);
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

		OpenGraphConfigInEditor(GraphConfig);

		UEdGraph* OpenEdGraph = GraphConfig->PipelineEdGraph;
		if (!OpenEdGraph || !SGraphEditor::FindGraphEditorForGraph(OpenEdGraph))
		{
			AddError(TEXT("The graph isn't open in a graph editor."));
			return false;
		}

		FMovieGraphCommentBox Requested;
		Requested.Text = TEXT("Added while open");
		const FMovieGraphCommentBox Added = GraphConfig->AddCommentBox(Requested);
		TestTrue(TEXT("Comment box is added"), Added.Id.IsValid());
		TestTrue(TEXT("Comment box is added to the graph shown in the editor"), GraphConfig->PipelineEdGraph == OpenEdGraph
			&& OpenEdGraph->Nodes.ContainsByPredicate([&Added](const UEdGraphNode* InNode) { return InNode && InNode->NodeGuid == Added.Id; }));

		AssetEditorSubsystem->CloseAllEditorsForAsset(GraphConfig);

		const TArray<FMovieGraphCommentBox> CommentBoxes = GraphConfig->GetCommentBoxes();
		TestTrue(TEXT("Comment box survives the editor closing"), CommentBoxes.Num() == 1 && CommentBoxes[0].Id == Added.Id);
		TestTrue(TEXT("Comment box is persisted with the editor-only nodes"),
			GraphConfig->GetEditorOnlyNodes().ContainsByPredicate([](const UObject* InNode) { return InNode && InNode->IsA<UEdGraphNode_Comment>(); }));

		return true;
	}
}
