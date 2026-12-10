// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimTree/UAFAnimTreeGraphEditorUtils.h"

#include "AnimNode/UAFAnimTreeEdGraph.h"
#include "AnimNode/UAFAnimTreeEdGraphNode.h"
#include "AnimNode/UAFAnimTreeEdGraphOutputNode.h"
#include "AnimNode/UAFAnimTreeGraphLayout.h"
#include "AssetRegistry/AssetData.h"
#include "Containers/Map.h"
#include "Containers/Ticker.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraphNode_Comment.h"
#include "EdGraphUtilities.h"
#include "GraphEditor.h"
#include "Editor/AssetReferenceFilter.h"
#include "Layout/Margin.h"
#include "Layout/SlateRect.h"
#include "Misc/PackageName.h"
#include "Misc/StringOutputDevice.h"
#include "SGraphNode.h"
#include "SNodePanel.h"
#include "ScopedTransaction.h"
#include "StructUtils/InstancedStruct.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"
#include "UAFAnimNodeDescFactory.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UnrealType.h"
#include "UObject/WeakObjectPtrTemplates.h"

#define LOCTEXT_NAMESPACE "UAFAnimTreeGraphEditorUtils"

namespace UE::UAF::AnimNodeEditor::AnimTreeGraph
{
	using UncookedOnly::AnimTreeGraph::BuildNodesFromDesc;
	using UncookedOnly::AnimTreeGraph::BuildNodesFromDescEx;
	using UncookedOnly::AnimTreeGraph::CanReferenceAsset;
	using UncookedOnly::AnimTreeGraph::CreateNodeForAsset;
	using UncookedOnly::AnimTreeGraph::FUAFAnimNodeDescFactoryBridge;
	using UncookedOnly::AnimTreeGraph::MakeGraphReferenceFilter;
	using UncookedOnly::AnimTreeGraph::SelectNodes;

	namespace Layout = UncookedOnly::AnimTreeGraph::Layout;

	namespace Private
	{
		// Frames the re-measure pass waits for widgets to turn up before settling for the estimated positions.
		static constexpr int32 MaxRemeasureFrames = 10;

		// Space a new comment leaves around the selected nodes, as the engine's graph editors use
		static constexpr float CommentPadding = 50.0f;

		/**
		 * The selection each graph's document last reported, for wrapping a new comment around it. Kept here because
		 * the panel that owns the selection cannot be found reliably: SGraphEditor::FindGraphEditorForGraph returns the
		 * first live graph editor showing the graph, which need not be the one being used - a second tab, say, or a
		 * diff view of the open asset - and its empty selection put new comments at the mouse.
		 */
		static TMap<TWeakObjectPtr<const UEdGraph>, TArray<TWeakObjectPtr<UEdGraphNode>>> RecordedSelections;

		// The workspace panels showing each graph, recorded as the workspace makes them, for the same reason.
		static TMap<TWeakObjectPtr<const UEdGraph>, TArray<TWeakPtr<SGraphEditor>>> RecordedPanels;

		/** The recorded panels still alive and still showing Graph. */
		static TArray<TSharedRef<SGraphEditor>> GetLivePanels(const UEdGraph& Graph)
		{
			TArray<TSharedRef<SGraphEditor>> Live;
			if (const TArray<TWeakPtr<SGraphEditor>>* Panels = RecordedPanels.Find(&Graph))
			{
				for (const TWeakPtr<SGraphEditor>& WeakPanel : *Panels)
				{
					if (const TSharedPtr<SGraphEditor> Panel = WeakPanel.Pin(); Panel.IsValid() && Panel->GetCurrentGraph() == &Graph)
					{
						Live.Add(Panel.ToSharedRef());
					}
				}
			}
			return Live;
		}

		/**
		 * A node's size as it is drawn, or false when it has no widget to measure yet. A widget that exists but has not
		 * been through a Slate prepass yet measures zero, which counts as not measured.
		 */
		static bool GetMeasuredNodeSize(const UEdGraphNode& Node, FVector2f& OutSize)
		{
			if (const TSharedPtr<SGraphNode> NodeWidget = Node.DEPRECATED_NodeWidget.Pin())
			{
				const FVector2f DrawnSize = FVector2f(NodeWidget->GetDesiredSize());
				if (DrawnSize.X > 0.0f && DrawnSize.Y > 0.0f)
				{
					OutSize = DrawnSize;
					return true;
				}
			}

			return false;
		}

		/** A node's size as it is drawn, or an estimate from its data when it has no widget to measure yet. */
		static FVector2f GetNodeSize(const UEdGraphNode& Node, bool& bOutMeasured)
		{
			FVector2f Size = FVector2f::ZeroVector;
			bOutMeasured = GetMeasuredNodeSize(Node, Size);
			return bOutMeasured ? Size : Layout::EstimateNodeSize(Node);
		}

		/**
		 * Runs the layout again on later frames, until the nodes it placed have been drawn and can be measured.
		 *
		 * A node the caller has only just created has no widget yet, so the first pass can do no better than estimate
		 * its size. Widgets appear a frame after the graph is notified and Slate takes another to measure them, so this
		 * keeps retrying and settles for the estimated positions if they never turn up. No notify is needed once they
		 * move: SNodePanel reads node positions afresh every time it arranges.
		 */
		static void ScheduleRemeasuredLayout(UEdGraphNode& Root, Layout::FLayoutRequest FollowUp)
		{
			// todo: look into using a widget specific ticker that only ticks on widget visibility
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
				[WeakRoot = TWeakObjectPtr<UEdGraphNode>(&Root), FollowUp = MoveTemp(FollowUp), FramesLeft = MaxRemeasureFrames](float) mutable
				{
					UEdGraphNode* RootNode = WeakRoot.Get();
					if (RootNode == nullptr || RootNode->GetGraph() == nullptr)
					{
						return false;
					}

					--FramesLeft;
					return !Layout::LayoutFrom(*RootNode, FollowUp) && FramesLeft > 0;
				}));
		}

		/** Lays out from Root, and again on later frames if some of the nodes could not be measured yet. */
		static void RunLayout(UEdGraphNode& Root, Layout::FLayoutRequest FollowUp)
		{
			FollowUp.GetNodeSize = &GetNodeSize;
			if (!Layout::LayoutFrom(Root, FollowUp))
			{
				ScheduleRemeasuredLayout(Root, MoveTemp(FollowUp));
			}
		}

		/** Parses PastedText as an FUAFAnimNodeDescEx, as the details panel writes it when copying that property. */
		static bool TryParseDescEx(const FString& PastedText, FUAFAnimNodeDescEx& OutDescEx)
		{
			// Struct text is parenthesised. Checking first keeps ImportText from logging about obviously wrong input.
			const FString Trimmed = PastedText.TrimStartAndEnd();
			if (!Trimmed.StartsWith(TEXT("(")))
			{
				return false;
			}

			FStringOutputDevice Errors;
			const TCHAR* Buffer = *Trimmed;
			FUAFAnimNodeDescEx::StaticStruct()->ImportText(Buffer, &OutDescEx, nullptr, PPF_None, &Errors, FUAFAnimNodeDescEx::StaticStruct()->GetName());

			return Errors.IsEmpty() && OutDescEx.Get().IsValid();
		}

		/** Parses PastedText as a bare descriptor, the form FInstancedStruct exports: /Script/Module.Struct(...). */
		static TInstancedStruct<FUAFAnimNodeDesc> TryParseDesc(const FString& PastedText)
		{
			TInstancedStruct<FUAFAnimNodeDesc> Result;

			const FString Trimmed = PastedText.TrimStartAndEnd();
			if (!Trimmed.StartsWith(TEXT("/Script/")))
			{
				return Result;
			}

			FStringOutputDevice Errors;
			FInstancedStruct Parsed;
			const TCHAR* Buffer = *Trimmed;
			FInstancedStruct::StaticStruct()->ImportText(Buffer, &Parsed, nullptr, PPF_None, &Errors, FInstancedStruct::StaticStruct()->GetName());

			const UScriptStruct* ParsedStruct = Parsed.GetScriptStruct();
			if (!Errors.IsEmpty() || ParsedStruct == nullptr || !ParsedStruct->IsChildOf(FUAFAnimNodeDesc::StaticStruct()))
			{
				return Result;
			}

			Result.InitializeAsScriptStruct(ParsedStruct, Parsed.GetMemory());
			return Result;
		}

		/**
		 * Resolves PastedText as asset references. Copying an object property or a content browser entry gives
		 * Class'/Game/Path.Asset', one per line, which ExportTextPathToObjectPath reduces to a plain object path.
		 *
		 * Assets the graph's owning asset may not legally reference are skipped, so pasting an asset reaches exactly
		 * what dropping one does - see GatherDroppableAssets in the schema, which applies the same filter.
		 */
		static void ResolvePastedAssets(const UEdGraph& Graph, const FString& PastedText, TArray<UObject*>& OutAssets)
		{
			TArray<FString> Lines;
			PastedText.ParseIntoArrayLines(Lines);

			const TSharedPtr<IAssetReferenceFilter> ReferenceFilter = MakeGraphReferenceFilter(&Graph);

			for (const FString& Line : Lines)
			{
				const FString Trimmed = Line.TrimStartAndEnd();
				if (Trimmed.IsEmpty())
				{
					continue;
				}

				const FString ObjectPath = FPackageName::ExportTextPathToObjectPath(Trimmed);
				if (!FPackageName::IsValidObjectPath(ObjectPath))
				{
					continue;
				}

				// Only load once the path looks plausible: pasting arbitrary text should not hit the asset registry.
				if (UObject* Asset = FSoftObjectPath(ObjectPath).TryLoad())
				{
					if (CanReferenceAsset(ReferenceFilter, FAssetData(Asset))
						&& FUAFAnimNodeDescFactoryBridge::CanMakeNodeFromAsset(Asset))
					{
						OutAssets.Add(Asset);
					}
				}
			}
		}

		/**
		 * Pasting a node whose name is taken renames the node holding it, so a copy would take its original's name. Node
		 * names are what scripts and descriptors refer to nodes by, so the originals get their names back and each copy is
		 * made unique from the name it was copied with, as a pasted descriptor's nodes are.
		 */
		static void RestoreNamesTakenByPaste(UEdGraph& Graph, const TMap<UEdGraphNode*, FName>& NamesBefore)
		{
			for (const TPair<UEdGraphNode*, FName>& Entry : NamesBefore)
			{
				UEdGraphNode* Original = Entry.Key;
				const FName OldName = Entry.Value;
				if (Original->GetFName() == OldName)
				{
					continue;
				}

				if (UObject* Copy = StaticFindObjectFast(UObject::StaticClass(), &Graph, OldName))
				{
					FName CopyName(*OldName.ToString());
					for (int32 Suffix = 1; StaticFindObjectFast(UObject::StaticClass(), &Graph, CopyName) != nullptr; ++Suffix)
					{
						CopyName = FName(*FString::Printf(TEXT("%s_%d"), *OldName.ToString(), Suffix));
					}
					Copy->Rename(*CopyName.ToString(), nullptr, REN_DontCreateRedirectors);
				}

				Original->Rename(*OldName.ToString(), nullptr, REN_DontCreateRedirectors);
			}
		}
	}

	bool SetNodeAsset(UUAFAnimTreeEdGraphNode& Node, UObject* Asset)
	{
		const TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> Desc = FUAFAnimNodeDescFactoryBridge::MakeDesc(Asset, Node.NodeData);
		if (!Desc.IsValid())
		{
			// The node selector offers only assets that the factory allows, so a registered asset refused here has
			// registry data that is out of date, which the author needs to hear about. An unregistered asset makes no
			// node at all, so the refusal message does not apply to it
			if (Asset != nullptr && FUAFAnimNodeDataFactory::IsAssetRegistered(Asset->GetClass()))
			{
				// A graph node allows modifiers, see CreateUAFAnimNodeDescFromObjectWithSettings
				FUAFAnimNodeDataFactory::SpawnAssetRefusedNotification(Asset, FUAFAnimNodeDataFactory::FAssetFilterContext());
			}
			return false;
		}

		const FScopedTransaction Transaction(LOCTEXT("SetNodeAssetTransaction", "Set Node Asset"));
		return UncookedOnly::AnimTreeGraph::ApplyNodeDesc(Node, Desc);
	}

	FString ExportNodesToText(const TSet<UObject*>& Selection)
	{
		// The output node is not copyable, and neither is anything from another kind of graph, so filter first: passing
		// the raw selection would export the output node and then paste a second one in. Comments go along.
		TSet<UObject*> Copyable;
		Copyable.Reserve(Selection.Num());

		for (UObject* SelectedObject : Selection)
		{
			const UEdGraphNode* Node = Cast<UEdGraphNode>(SelectedObject);
			if (Node != nullptr && (Node->IsA<UUAFAnimTreeEdGraphNode>() || Node->IsA<UEdGraphNode_Comment>()) && Node->CanDuplicateNode())
			{
				Copyable.Add(SelectedObject);
			}
		}

		if (Copyable.IsEmpty())
		{
			return FString();
		}

		FString ExportedText;
		FEdGraphUtilities::ExportNodesToText(Copyable, ExportedText);
		return ExportedText;
	}

	bool CanPasteText(const UUAFAnimTreeEdGraph& Graph, const FString& PastedText)
	{
		if (PastedText.IsEmpty())
		{
			return false;
		}

		if (FEdGraphUtilities::CanImportNodesFromText(&Graph, PastedText))
		{
			return true;
		}

		FUAFAnimNodeDescEx DescEx;
		if (Private::TryParseDescEx(PastedText, DescEx))
		{
			return true;
		}

		if (Private::TryParseDesc(PastedText).IsValid())
		{
			return true;
		}

		TArray<UObject*> Assets;
		Private::ResolvePastedAssets(Graph, PastedText, Assets);
		return !Assets.IsEmpty();
	}

	FGraphBuildResult PasteText(UUAFAnimTreeEdGraph& Graph, const FVector2f& Location, const FString& PastedText, bool bRelayoutOnceMeasured)
	{
		FGraphBuildResult Result;

		if (FEdGraphUtilities::CanImportNodesFromText(&Graph, PastedText))
		{
			TMap<UEdGraphNode*, FName> NamesBefore;
			NamesBefore.Reserve(Graph.Nodes.Num());
			for (UEdGraphNode* Node : Graph.Nodes)
			{
				if (Node != nullptr)
				{
					NamesBefore.Add(Node, Node->GetFName());
				}
			}

			TSet<UEdGraphNode*> PastedNodes;
			FEdGraphUtilities::ImportNodesFromText(&Graph, PastedText, PastedNodes);
			Private::RestoreNamesTakenByPaste(Graph, NamesBefore);

			FVector2f Center = FVector2f::ZeroVector;
			for (UEdGraphNode* PastedNode : PastedNodes)
			{
				Center += FVector2f(static_cast<float>(PastedNode->NodePosX), static_cast<float>(PastedNode->NodePosY));
			}
			if (!PastedNodes.IsEmpty())
			{
				Center /= static_cast<float>(PastedNodes.Num());
			}

			for (UEdGraphNode* PastedNode : PastedNodes)
			{
				// A fresh guid per node, or the copies collide with their originals.
				PastedNode->CreateNewGuid();
				PastedNode->NodePosX = FMath::RoundToInt(PastedNode->NodePosX - Center.X + Location.X);
				PastedNode->NodePosY = FMath::RoundToInt(PastedNode->NodePosY - Center.Y + Location.Y);
				PastedNode->SnapToGrid(SNodePanel::GetSnapGridSize());

				if (UUAFAnimTreeEdGraphNode* AnimNode = Cast<UUAFAnimTreeEdGraphNode>(PastedNode))
				{
					Result.CreatedNodes.Add(AnimNode);
					Result.RootNode = AnimNode;
				}
			}

			FEdGraphUtilities::PostProcessPastedNodes(PastedNodes);

			// Pasted comments are selected along with the anim nodes, so the paste can be dragged into place as a whole.
			// bFromUI for the reason SelectNodes gives
			if (!PastedNodes.IsEmpty())
			{
				TSet<const UEdGraphNode*> Selection;
				Selection.Reserve(PastedNodes.Num());
				for (const UEdGraphNode* PastedNode : PastedNodes)
				{
					Selection.Add(PastedNode);
				}
				Graph.SelectNodeSet(Selection, /*bFromUI*/ true);
			}

			return Result;
		}

		// The descriptor paths build from scratch with no positions of their own, so they need laying out where the
		// user asked; the node path already carries relative positions and has been recentered above.
		bool bNeedsLayout = false;

		FUAFAnimNodeDescEx DescEx;
		if (Private::TryParseDescEx(PastedText, DescEx))
		{
			Result = BuildNodesFromDescEx(Graph, DescEx);
			bNeedsLayout = true;
		}
		else if (const TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> Desc = Private::TryParseDesc(PastedText); Desc.IsValid())
		{
			Result = BuildNodesFromDesc(Graph, Desc);
			bNeedsLayout = true;
		}
		else
		{
			TArray<UObject*> Assets;
			Private::ResolvePastedAssets(Graph, PastedText, Assets);

			FVector2f AssetLocation = Location;
			for (UObject* Asset : Assets)
			{
				if (UUAFAnimTreeEdGraphNode* Node = CreateNodeForAsset(Graph, Asset, AssetLocation))
				{
					Result.CreatedNodes.Add(Node);
					Result.RootNode = Node;
					AssetLocation.Y += Layout::EstimatedNodeHeight + Layout::RowGap;
				}
			}
		}

		if (bNeedsLayout && Result.RootNode != nullptr)
		{
			if (bRelayoutOnceMeasured)
			{
				LayoutSubtree(*Result.RootNode, Location);
			}
			else
			{
				Result.RootNode->Modify();
				Result.RootNode->NodePosX = FMath::RoundToInt(Location.X);
				Result.RootNode->NodePosY = FMath::RoundToInt(Location.Y);

				// The same request as LayoutSubtree, in one pass with no remeasure on later frames.
				Layout::FLayoutRequest Request;
				Request.GetNodeSize = &Private::GetNodeSize;
				Layout::LayoutFrom(*Result.RootNode, Request);
			}
		}

		SelectNodes(Graph, Result.CreatedNodes);

		return Result;
	}

	void RefreshNodeCompilerMessageWidgets(const UUAFAnimTreeEdGraph& Graph)
	{
		for (const UEdGraphNode* Node : Graph.Nodes)
		{
			if (Node == nullptr)
			{
				continue;
			}

			// DEPRECATED_NodeWidget is the only route to refresh the messages panel on a node
			// FBlueprintEditor::OnBlueprintChanged does exactly this after a compile for the same reason
			if (const TSharedPtr<SGraphNode> NodeWidget = Node->DEPRECATED_NodeWidget.Pin())
			{
				NodeWidget->RefreshErrorInfo();
			}
		}
	}

	bool GetMeasuredNodeSize(const UEdGraphNode& Node, FVector2f& OutSize)
	{
		return Private::GetMeasuredNodeSize(Node, OutSize);
	}

	void LayoutGraph(UUAFAnimTreeEdGraph& Graph)
	{
		if (UUAFAnimTreeEdGraphOutputNode* OutputNode = Graph.FindOutputNode())
		{
			LayoutSubtreeInPlace(*OutputNode);
		}
	}

	void LayoutSubtree(UUAFAnimTreeEdGraphNode& Root, const FVector2f& RootTopLeft)
	{
		Root.Modify();
		Root.NodePosX = FMath::RoundToInt(RootTopLeft.X);
		Root.NodePosY = FMath::RoundToInt(RootTopLeft.Y);

		// The subtree was just built, wherever its nodes happened to be created, so what a comment looks to contain
		// says nothing about where they belong. And the user just put it there, so the nodes already there stay too.
		Private::RunLayout(Root, Layout::FLayoutRequest());
	}

	void LayoutSubtreeInPlace(UEdGraphNode& Root)
	{
		Layout::FLayoutRequest FollowUp;
		FollowUp.bMoveCoveredNodes = true;
		if (const UEdGraph* Graph = Root.GetGraph())
		{
			FollowUp.CommentFits = Layout::GatherCommentFits(*Graph, &Private::GetNodeSize);
		}

		Private::RunLayout(Root, MoveTemp(FollowUp));
	}

	void RecordSelection(const UEdGraph& Graph, const TSet<UObject*>& Selection)
	{
		// Drop graphs that have gone, so the map does not grow over a long session
		for (auto It = Private::RecordedSelections.CreateIterator(); It; ++It)
		{
			if (!It.Key().IsValid())
			{
				It.RemoveCurrent();
			}
		}

		TArray<TWeakObjectPtr<UEdGraphNode>>& Recorded = Private::RecordedSelections.FindOrAdd(&Graph);
		Recorded.Reset();
		for (UObject* SelectedObject : Selection)
		{
			if (UEdGraphNode* Node = Cast<UEdGraphNode>(SelectedObject))
			{
				Recorded.Add(Node);
			}
		}
	}

	void ClearRecordedSelection(const UEdGraph& Graph)
	{
		Private::RecordedSelections.Remove(&Graph);
	}

	bool GetSelectionBounds(const UEdGraph& Graph, FSlateRect& OutBounds)
	{
		const TArray<TWeakObjectPtr<UEdGraphNode>>* Recorded = Private::RecordedSelections.Find(&Graph);
		if (Recorded == nullptr)
		{
			return false;
		}

		// A node deleted since it was selected leaves the graph without being destroyed, so it is still a live object
		TArray<TWeakObjectPtr<UEdGraphNode>> InGraph;
		for (const TWeakObjectPtr<UEdGraphNode>& WeakNode : *Recorded)
		{
			if (const UEdGraphNode* Node = WeakNode.Get(); Node != nullptr && Graph.Nodes.Contains(Node))
			{
				InGraph.Add(WeakNode);
			}
		}

		FSlateRect ContentBounds;
		if (!Layout::GetNodesBounds(InGraph, &Private::GetNodeSize, ContentBounds))
		{
			return false;
		}

		OutBounds = ContentBounds.ExtendBy(FMargin(Private::CommentPadding));
		return true;
	}

	void RecordGraphPanel(const UEdGraph& Graph, const TSharedRef<SGraphEditor>& Panel)
	{
		// Drop closed panels and graphs that have gone, so the map does not grow over a long session
		for (auto It = Private::RecordedPanels.CreateIterator(); It; ++It)
		{
			It.Value().RemoveAll([](const TWeakPtr<SGraphEditor>& WeakPanel) { return !WeakPanel.IsValid(); });
			if (!It.Key().IsValid() || It.Value().IsEmpty())
			{
				It.RemoveCurrent();
			}
		}

		Private::RecordedPanels.FindOrAdd(&Graph).AddUnique(Panel);
	}

	bool GetRecordedSelection(const UEdGraph& Graph, TArray<UEdGraphNode*>& OutNodes)
	{
		OutNodes.Reset();

		// A selection outlives its panel in the map, and a graph no panel shows has nothing selected
		const TArray<TWeakObjectPtr<UEdGraphNode>>* Recorded = Private::RecordedSelections.Find(&Graph);
		if (Recorded == nullptr || Private::GetLivePanels(Graph).IsEmpty())
		{
			return false;
		}

		for (const TWeakObjectPtr<UEdGraphNode>& WeakNode : *Recorded)
		{
			if (UEdGraphNode* Node = WeakNode.Get(); Node != nullptr && Graph.Nodes.Contains(Node))
			{
				OutNodes.Add(Node);
			}
		}
		return true;
	}

	bool FocusNodes(const UEdGraph& Graph, TConstArrayView<UEdGraphNode*> Nodes)
	{
		const TArray<TSharedRef<SGraphEditor>> Panels = Private::GetLivePanels(Graph);
		if (Panels.IsEmpty())
		{
			return false;
		}

		for (const TSharedRef<SGraphEditor>& Panel : Panels)
		{
			Panel->ClearSelectionSet();
			for (UEdGraphNode* Node : Nodes)
			{
				Panel->SetNodeSelection(Node, /*bSelect*/ true);
			}
			Panel->ZoomToFit(/*bOnlySelection*/ true);
		}

		// Recorded here too, so the selection reads back at once whether or not the panels raise a selection event
		TSet<UObject*> Selection;
		for (UEdGraphNode* Node : Nodes)
		{
			Selection.Add(Node);
		}
		RecordSelection(Graph, Selection);
		return true;
	}
}

#undef LOCTEXT_NAMESPACE
