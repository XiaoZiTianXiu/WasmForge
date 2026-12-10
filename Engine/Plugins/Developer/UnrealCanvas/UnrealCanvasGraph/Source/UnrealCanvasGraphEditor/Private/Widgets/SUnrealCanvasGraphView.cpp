// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/SUnrealCanvasGraphView.h"

#include "Dom/JsonObject.h"
#include "EdGraph/EdGraphSchema.h"
#include "Editor.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Commands/GenericCommands.h"
#include "Framework/Commands/UICommandList.h"
#include "GraphEditor.h"
#include "UnrealCanvasBoardDoc.h"
#include "UnrealCanvasBoardDocCache.h"
#include "UnrealCanvasBoardEdits.h"
#include "UnrealCanvasBoardGraphNode.h"
#include "UnrealCanvasBoardSaveQueue.h"
#include "UnrealCanvasBoardGraphSchema.h"
#include "UnrealCanvasBoardGraphSchemaActions.h"
#include "UnrealCanvasChildCanvas.h"
#include "UnrealCanvasDebugState.h"
#include "UnrealCanvasGraphCommands.h"
#include "UnrealCanvasGraphEditorModule.h"
#include "UnrealCanvasImageLoadQueue.h"
#include "UnrealCanvasManifestCache.h"
#include "UnrealCanvasNodeClipboard.h"
#include "UnrealCanvasRunCoordinator.h"
#include "UnrealCanvasRunLauncher.h"
#include "UnrealCanvasRunStateStore.h"
#include "SGraphPanel.h"
#include "ScopedTransaction.h"
#include "Styling/AppStyle.h"
#include "Types/ISlateMetaData.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SUnrealCanvasGraphBackdrop.h"
#include "Widgets/SUnrealCanvasMaximizedView.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "SUnrealCanvasGraphView"

namespace
{

/**
 * Unreal Canvas's zoom range, which is deliberately the web canvas's range: 0.05x to 10x
 * (`CanvasArea.tsx` minZoom/maxZoom). The Engine's default table stops at 0.1x and 2x, and the
 * floor is not a cosmetic difference. A Unreal Canvas canvas routinely spans thousands of units -- one
 * real 37-node canvas measures 7476 wide -- and at 0.1x that needs 750px of panel just to be
 * visible. In less than that, "frame everything" quietly frames the middle: the outer nodes stay
 * clipped outside the panel, unpainted and unclickable, and the canvas looks like it is missing
 * nodes rather than like it needs zooming out. Matching the web's bounds is what makes "open this
 * canvas and look at it" mean the same thing in both clients.
 *
 * A table rather than a continuous range because SNodePanel steps zoom by index -- the mouse wheel
 * and `ZoomToLocation`'s fit search both walk levels -- and the shared middle keeps the Engine's own
 * labels so the on-canvas readout still means what a UE user expects.
 */
struct FUnrealCanvasZoomLevels : public FZoomLevelsContainer
{
	FUnrealCanvasZoomLevels()
	{
		// Below the Engine's floor: the whole reason this container exists.
		Add(0.050f, TEXT("-15"), EGraphRenderingLOD::LowestDetail);
		Add(0.0625f, TEXT("-14"), EGraphRenderingLOD::LowestDetail);
		Add(0.075f, TEXT("-13"), EGraphRenderingLOD::LowestDetail);

		// The Engine's own levels, amounts and labels unchanged.
		Add(0.100f, TEXT("-12"), EGraphRenderingLOD::LowestDetail);
		Add(0.125f, TEXT("-11"), EGraphRenderingLOD::LowestDetail);
		Add(0.150f, TEXT("-10"), EGraphRenderingLOD::LowestDetail);
		Add(0.175f, TEXT("-9"), EGraphRenderingLOD::LowestDetail);
		Add(0.200f, TEXT("-8"), EGraphRenderingLOD::LowestDetail);
		Add(0.225f, TEXT("-7"), EGraphRenderingLOD::LowDetail);
		Add(0.250f, TEXT("-6"), EGraphRenderingLOD::LowDetail);
		Add(0.375f, TEXT("-5"), EGraphRenderingLOD::MediumDetail);
		Add(0.500f, TEXT("-4"), EGraphRenderingLOD::MediumDetail);
		Add(0.675f, TEXT("-3"), EGraphRenderingLOD::MediumDetail);
		Add(0.750f, TEXT("-2"), EGraphRenderingLOD::DefaultDetail);
		Add(0.875f, TEXT("-1"), EGraphRenderingLOD::DefaultDetail);
		Add(1.000f, TEXT("1:1"), EGraphRenderingLOD::DefaultDetail);
		Add(1.250f, TEXT("+1"), EGraphRenderingLOD::DefaultDetail);
		Add(1.375f, TEXT("+2"), EGraphRenderingLOD::DefaultDetail);
		Add(1.500f, TEXT("+3"), EGraphRenderingLOD::FullyZoomedIn);
		Add(1.675f, TEXT("+4"), EGraphRenderingLOD::FullyZoomedIn);
		Add(1.750f, TEXT("+5"), EGraphRenderingLOD::FullyZoomedIn);
		Add(1.875f, TEXT("+6"), EGraphRenderingLOD::FullyZoomedIn);
		Add(2.000f, TEXT("+7"), EGraphRenderingLOD::FullyZoomedIn);

		// Above it: inspecting a result tile or a pin label without leaving the graph, which is what
		// the web's 10x ceiling is for.
		Add(2.500f, TEXT("+8"), EGraphRenderingLOD::FullyZoomedIn);
		Add(3.000f, TEXT("+9"), EGraphRenderingLOD::FullyZoomedIn);
		Add(4.000f, TEXT("+10"), EGraphRenderingLOD::FullyZoomedIn);
		Add(5.000f, TEXT("+11"), EGraphRenderingLOD::FullyZoomedIn);
		Add(6.000f, TEXT("+12"), EGraphRenderingLOD::FullyZoomedIn);
		Add(8.000f, TEXT("+13"), EGraphRenderingLOD::FullyZoomedIn);
		Add(10.000f, TEXT("+14"), EGraphRenderingLOD::FullyZoomedIn);
	}

	virtual float GetZoomAmount(int32 InZoomLevel) const override { return Level(InZoomLevel).Amount; }

	virtual int32 GetNearestZoomLevel(float InZoomAmount) const override
	{
		for (int32 Index = 0; Index < Levels.Num(); ++Index)
		{
			if (InZoomAmount <= Levels[Index].Amount)
			{
				return Index;
			}
		}
		return Levels.Num() - 1;
	}

	/**
	 * The wheel alone reaches the whole table; no Ctrl required.
	 *
	 * The levels above 1:1 existed already and were unreachable in practice, because `ChangeZoomLevel`
	 * clamps to the default level unless the user holds Ctrl at the moment they cross it -- so the
	 * ceiling read as 1:1 and nodes could not be made bigger than their authored size. That gate is a
	 * *graph editor* convention (a Blueprint is text, and text past 1:1 is rarely what you meant) and it
	 * is the wrong convention here: a Unreal Canvas node is a picture, and zooming into a picture is the
	 * ordinary thing to want. The web canvas has no modifier gate either, so this is also what makes a
	 * wheel gesture mean the same in both clients.
	 *
	 * The zoom-OUT floor is untouched -- clamping below 0 was never modifier-gated.
	 */
	virtual EGraphZoomLimitHandling GetZoomLimitHandling() const override
	{
		return EGraphZoomLimitHandling::AllowLimitBreak;
	}

	virtual FText GetZoomText(int32 InZoomLevel) const override { return Level(InZoomLevel).Text; }
	virtual int32 GetNumZoomLevels() const override { return Levels.Num(); }
	virtual int32 GetDefaultZoomLevel() const override { return DefaultLevel; }
	virtual EGraphRenderingLOD::Type GetLOD(int32 InZoomLevel) const override { return Level(InZoomLevel).LOD; }

private:
	struct FLevel
	{
		float Amount = 1.f;
		FText Text;
		EGraphRenderingLOD::Type LOD = EGraphRenderingLOD::DefaultDetail;
	};

	void Add(float Amount, const TCHAR* Label, EGraphRenderingLOD::Type LOD)
	{
		// Found rather than hardcoded: the default level is an index into this table, and an index
		// that has to be updated by hand every time a level is inserted above 1:1 is an index that
		// will eventually be wrong, silently, and only visibly on someone's first double-click.
		if (FMath::IsNearlyEqual(Amount, 1.f))
		{
			DefaultLevel = Levels.Num();
		}
		Levels.Add(FLevel{ Amount, FText::FromString(Label), LOD });
	}

	// Clamped, not checked: SNodePanel carries a level index across a container swap, so an index
	// from the previous table must degrade to an edge level rather than assert.
	const FLevel& Level(int32 InZoomLevel) const
	{
		return Levels[FMath::Clamp(InZoomLevel, 0, Levels.Num() - 1)];
	}

	TArray<FLevel> Levels;
	int32 DefaultLevel = 0;
};

/**
 * How many entries a document's array field holds, straight from the JSON.
 *
 * Straight from the JSON, and not from the graph's own node list, because the whole point of reading
 * it is that the two can disagree: an edit that updates the widgets and not the file is exactly the
 * bug class this editor's round-trip contract exists to prevent, and a counter that reads the graph
 * would agree with the graph no matter what the file said.
 */
int32 CountDocArray(const FUnrealCanvasBoardDoc& Doc, const TCHAR* Field)
{
	const TArray<TSharedPtr<FJsonValue>>* Array = nullptr;
	return (Doc.GetRoot().IsValid() && Doc.GetRoot()->TryGetArrayField(Field, Array) && Array)
		? Array->Num()
		: 0;
}

/** SGraphPanel::SetShouldDrawBackground is protected in this engine version and the panel is made by
 *  SGraphEditor, so it cannot be subclassed; the using-declaration names the base member for us. */
struct FGraphPanelBackgroundAccess : SGraphPanel
{
	using SGraphPanel::SetShouldDrawBackground;
};

void SetPanelDrawsBackground(SGraphPanel& Panel, bool bDrawBackground)
{
	(Panel.*&FGraphPanelBackgroundAccess::SetShouldDrawBackground)(bDrawBackground);
}

} // namespace

TArray<TWeakPtr<SUnrealCanvasGraphView>> SUnrealCanvasGraphView::LiveViews;

/** The harness's aiming device -- see SUnrealCanvasGraphView::FocusNodes for why it has to exist. */
static FAutoConsoleCommand GUnrealCanvasFocusNodesCommand(
	TEXT("UnrealCanvas.Graph.Focus"),
	TEXT("Select and frame nodes by id prefix: UnrealCanvas.Graph.Focus <id> [<id> ...] [zoom=<amount>]. "
		 "No args frames everything."),
	FConsoleCommandWithArgsDelegate::CreateStatic(&SUnrealCanvasGraphView::FocusFromConsole));

void SUnrealCanvasGraphView::FocusFromConsole(const TArray<FString>& Args)
{
	// Swept here rather than only in the destructor: this is the one place that has a reason to care,
	// and a stale entry is otherwise indistinguishable from a closed tab.
	LiveViews.RemoveAll([](const TWeakPtr<SUnrealCanvasGraphView>& Weak) { return !Weak.IsValid(); });

	if (LiveViews.Num() == 0)
	{
		UE_LOGF(LogUnrealCanvasGraphEditor, Warning, "UnrealCanvas.Graph.Focus: no Unreal Canvas graph view is open.");
		return;
	}
	if (LiveViews.Num() > 1)
	{
		UE_LOGF(LogUnrealCanvasGraphEditor, Warning,
			"UnrealCanvas.Graph.Focus: %d graph views are open; using the most recently opened.", LiveViews.Num());
	}

	const TSharedPtr<SUnrealCanvasGraphView> View = LiveViews.Last().Pin();
	if (!View.IsValid())
	{
		return;
	}

	// `zoom=` is pulled out of the id list rather than positional, because the ids are variadic and a
	// trailing number would be indistinguishable from a node whose id starts with a digit.
	TArray<FString> Prefixes;
	TOptional<float> DesiredZoom;
	for (const FString& Arg : Args)
	{
		FString Value;
		if (FParse::Value(*Arg, TEXT("zoom="), Value))
		{
			DesiredZoom = FCString::Atof(*Value);
			continue;
		}
		Prefixes.Add(Arg);
	}

	if (Prefixes.Num() == 0)
	{
		if (View->GraphEditor.IsValid())
		{
			View->GraphEditor->ZoomToFit(/*bOnlySelection*/ false);
		}
		return;
	}

	View->FocusNodes(Prefixes, DesiredZoom);
}

/** The palette's read-out -- see SUnrealCanvasGraphView::PaletteFromConsole for why the menu widget cannot
 *  answer this. */
static FAutoConsoleCommand GUnrealCanvasPaletteCommand(
	TEXT("UnrealCanvas.Graph.Palette"),
	TEXT("Publish what the right-click node palette would offer, on the Unreal Canvas state channel (channel\n")
	TEXT("\"palette\"): UnrealCanvas.Graph.Palette [<nodeIdPrefix> <pinId>]. With a node and pin, the\n")
	TEXT("drag-from-pin connection palette is published instead. Needs UnrealCanvas.DebugState 1."),
	FConsoleCommandWithArgsDelegate::CreateStatic(&SUnrealCanvasGraphView::PaletteFromConsole));

void SUnrealCanvasGraphView::PaletteFromConsole(const TArray<FString>& Args)
{
	LiveViews.RemoveAll([](const TWeakPtr<SUnrealCanvasGraphView>& Weak) { return !Weak.IsValid(); });

	if (LiveViews.Num() == 0)
	{
		UE_LOGF(LogUnrealCanvasGraphEditor, Warning, "UnrealCanvas.Graph.Palette: no Unreal Canvas graph view is open.");
		return;
	}
	if (LiveViews.Num() > 1)
	{
		UE_LOGF(LogUnrealCanvasGraphEditor, Warning,
			"UnrealCanvas.Graph.Palette: %d graph views are open; using the most recently opened.", LiveViews.Num());
	}

	const TSharedPtr<SUnrealCanvasGraphView> View = LiveViews.Last().Pin();
	if (!View.IsValid() || !View->Graph.IsValid())
	{
		UE_LOGF(LogUnrealCanvasGraphEditor, Warning, "UnrealCanvas.Graph.Palette: no canvas is open.");
		return;
	}

	// Said out loud rather than silently doing nothing: the command's whole output goes to a channel
	// that is off by default, so an editor launched without it would look like a palette with no
	// entries -- a false negative that reads exactly like the bug this command exists to catch.
	if (!UnrealCanvasDebugState::IsEnabled())
	{
		UE_LOGF(LogUnrealCanvasGraphEditor, Warning,
			"UnrealCanvas.Graph.Palette: the state channel is off, so there is nowhere to publish. Run "
			"`UnrealCanvas.DebugState 1` first, or relaunch with -UnrealCanvasDebugState.");
		return;
	}

	UUnrealCanvasBoardGraph* Graph = View->Graph.Get();

	// Resolved before the builder so a bad pin reference is an error rather than a quietly unfiltered
	// palette -- "the filter offered everything" and "the filter never ran" produce the same list.
	const UEdGraphPin* FromPin = nullptr;
	if (Args.Num() >= 2)
	{
		UUnrealCanvasBoardGraphNode* Match = nullptr;
		int32 Matches = 0;
		for (UEdGraphNode* EdNode : Graph->Nodes)
		{
			UUnrealCanvasBoardGraphNode* Node = Cast<UUnrealCanvasBoardGraphNode>(EdNode);
			if (Node && Node->GetUnrealCanvasNodeId().StartsWith(Args[0], ESearchCase::IgnoreCase))
			{
				++Matches;
				Match = Node;
			}
		}
		if (Matches != 1)
		{
			UE_LOGF(LogUnrealCanvasGraphEditor, Warning,
				"UnrealCanvas.Graph.Palette: node prefix '%ls' names %d nodes; it must name exactly one.",
				*Args[0], Matches);
			return;
		}

		FromPin = Match->FindPinByUnrealCanvasId(Args[1]);
		if (!FromPin)
		{
			UE_LOGF(LogUnrealCanvasGraphEditor, Warning,
				"UnrealCanvas.Graph.Palette: node '%ls' has no pin '%ls'.", *Match->GetUnrealCanvasNodeId(), *Args[1]);
			return;
		}
	}

	FGraphContextMenuBuilder Builder(Graph);
	Builder.FromPin = FromPin;
	Graph->GetSchema()->GetGraphContextActions(Builder);

	const TSharedRef<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("canvasId"), Graph->GetDocument().IsValid()
		? Graph->GetDocument()->GetContainer().GetCanvasId() : FString());
	Payload->SetBoolField(TEXT("editable"), Graph->CanEdit());

	if (FromPin)
	{
		const TSharedRef<FJsonObject> PinJson = MakeShared<FJsonObject>();
		PinJson->SetStringField(TEXT("nodeId"),
			CastChecked<UUnrealCanvasBoardGraphNode>(FromPin->GetOwningNode())->GetUnrealCanvasNodeId());
		PinJson->SetStringField(TEXT("pinId"), FromPin->PinName.ToString());
		// The two facts the filter actually uses. Named the way the manifest names them, so a checker
		// comparing against node-kinds.json is comparing like with like.
		PinJson->SetStringField(TEXT("dataType"), FromPin->PinType.PinCategory.ToString());
		PinJson->SetBoolField(TEXT("bundle"), FromPin->PinType.ContainerType == EPinContainerType::Array);
		PinJson->SetStringField(TEXT("direction"), FromPin->Direction == EGPD_Output ? TEXT("output") : TEXT("input"));
		Payload->SetObjectField(TEXT("fromPin"), PinJson);
	}

	TArray<TSharedPtr<FJsonValue>> Actions;
	Actions.Reserve(Builder.GetNumActions());
	int32 Foreign = 0;
	for (int32 Index = 0; Index < Builder.GetNumActions(); ++Index)
	{
		const TSharedPtr<FEdGraphSchemaAction>& Action = Builder.GetSchemaAction(Index);
		if (!Action.IsValid() || Action->GetTypeId() != FUnrealCanvasSchemaAction_NewNode::StaticGetTypeId())
		{
			// Counted rather than dropped silently. Nothing files a foreign action into this menu today,
			// and if something ever does the number is the first thing worth knowing about it.
			++Foreign;
			continue;
		}

		const FUnrealCanvasSchemaAction_NewNode& NewNode = static_cast<const FUnrealCanvasSchemaAction_NewNode&>(*Action);
		const TSharedRef<FJsonObject> Entry = MakeShared<FJsonObject>();
		Entry->SetStringField(TEXT("kind"), NewNode.Kind.ToString());
		Entry->SetStringField(TEXT("label"), NewNode.GetMenuDescription().ToString());
		Entry->SetStringField(TEXT("category"), NewNode.GetCategory().ToString());
		// Published raw, and the ORDER is deliberately left un-sorted here: FGraphActionNode owns the
		// rule that turns groupings into the tree the user sees, and restating that rule in this command
		// would make the read-out agree with itself rather than with the menu. A checker asserts the
		// mapping (manifest category index -> grouping) instead, which is the fact this plugin owns.
		Entry->SetNumberField(TEXT("grouping"), NewNode.GetGrouping());
		Entry->SetStringField(TEXT("keywords"), NewNode.GetKeywords().ToString());
		Actions.Add(MakeShared<FJsonValueObject>(Entry));
	}

	Payload->SetNumberField(TEXT("count"), Actions.Num());
	Payload->SetNumberField(TEXT("foreign"), Foreign);
	Payload->SetArrayField(TEXT("actions"), Actions);

	// Emit, not EmitIfChanged: this is a query, and asking the same question twice has to produce a
	// second answer or a checker cannot tell a fresh reply from the previous one.
	UnrealCanvasDebugState::Emit(TEXT("palette"), FromPin ? TEXT("fromPin") : TEXT("graph"), Payload);

	UE_LOGF(LogUnrealCanvasGraphEditor, Log, "UnrealCanvas.Graph.Palette: %d action(s)%ls -> state channel.",
		Actions.Num(), FromPin ? TEXT(" for the dragged pin") : TEXT(""));
}

/** Graph-vs-document wire fidelity -- see SUnrealCanvasGraphView::LinksFromConsole for what it catches that
 *  `pinsWired` on the state channel cannot. */
static FAutoConsoleCommand GUnrealCanvasLinksCommand(
	TEXT("UnrealCanvas.Graph.Links"),
	TEXT("Check every edge in the open document against the link the graph holds, and publish the\n")
	TEXT("result on the Unreal Canvas state channel (channel \"links\"): UnrealCanvas.Graph.Links.\n")
	TEXT("`missing` names an edge the graph never linked -- the next edit on that pin deletes it from\n")
	TEXT("the file -- with the endpoint that failed to resolve. `extra` names a link no edge supports.\n")
	TEXT("Needs UnrealCanvas.DebugState 1."),
	FConsoleCommandWithArgsDelegate::CreateStatic(&SUnrealCanvasGraphView::LinksFromConsole));

void SUnrealCanvasGraphView::LinksFromConsole(const TArray<FString>& Args)
{
	LiveViews.RemoveAll([](const TWeakPtr<SUnrealCanvasGraphView>& Weak) { return !Weak.IsValid(); });

	if (LiveViews.Num() == 0)
	{
		UE_LOGF(LogUnrealCanvasGraphEditor, Warning, "UnrealCanvas.Graph.Links: no Unreal Canvas graph view is open.");
		return;
	}

	const TSharedPtr<SUnrealCanvasGraphView> View = LiveViews.Last().Pin();
	if (!View.IsValid() || !View->Graph.IsValid() || !View->Graph->GetDocument().IsValid())
	{
		UE_LOGF(LogUnrealCanvasGraphEditor, Warning, "UnrealCanvas.Graph.Links: no canvas is open.");
		return;
	}
	if (!UnrealCanvasDebugState::IsEnabled())
	{
		UE_LOGF(LogUnrealCanvasGraphEditor, Warning,
			"UnrealCanvas.Graph.Links: the state channel is off, so there is nowhere to publish. Run "
			"`UnrealCanvas.DebugState 1` first, or relaunch with -UnrealCanvasDebugState.");
		return;
	}

	UUnrealCanvasBoardGraph* Graph = View->Graph.Get();
	const TSharedRef<FUnrealCanvasBoardDoc> Doc = Graph->GetDocument().ToSharedRef();

	TMap<FString, UUnrealCanvasBoardGraphNode*> ById;
	for (UEdGraphNode* EdNode : Graph->Nodes)
	{
		if (UUnrealCanvasBoardGraphNode* Node = Cast<UUnrealCanvasBoardGraphNode>(EdNode); Node && !Node->GetUnrealCanvasNodeId().IsEmpty())
		{
			ById.Add(Node->GetUnrealCanvasNodeId(), Node);
		}
	}

	// The document's edges, each looked up in the graph. Keyed on all four endpoints rather than on the
	// edge id, because the graph does not carry edge ids at all -- a link is a pair of pins, so that pair
	// is the only thing the two sides can be compared on. The id travels along for the report.
	const auto EndpointKey = [](const FString& SourceNode, const FString& SourcePin,
		const FString& TargetNode, const FString& TargetPin)
	{
		return FString::Printf(TEXT("%s:%s>%s:%s"), *SourceNode, *SourcePin, *TargetNode, *TargetPin);
	};

	// `TryGetStringField`, not `GetStringField`: the engine one logs a warning per absent field, and a
	// malformed edge in a real document would fill the log with the reading of it rather than the finding.
	const auto Read = [](const TSharedPtr<FJsonObject>& Object, const TCHAR* Field)
	{
		FString Out;
		Object->TryGetStringField(Field, Out);
		return Out;
	};

	TArray<TSharedPtr<FJsonValue>> Missing;
	TSet<FString> DocKeys;
	int32 DocEdges = 0;

	const TArray<TSharedPtr<FJsonValue>>* Edges = nullptr;
	if (Doc->GetRoot().IsValid() && Doc->GetRoot()->TryGetArrayField(TEXT("edges"), Edges) && Edges)
	{
		for (const TSharedPtr<FJsonValue>& Value : *Edges)
		{
			const TSharedPtr<FJsonObject> Edge = Value.IsValid() ? Value->AsObject() : nullptr;
			if (!Edge.IsValid())
			{
				continue;
			}
			++DocEdges;

			const FString EdgeId = Read(Edge, TEXT("id"));
			const FString SourceNodeId = Read(Edge, TEXT("sourceNodeId"));
			const FString SourcePinId = Read(Edge, TEXT("sourcePinId"));
			const FString TargetNodeId = Read(Edge, TEXT("targetNodeId"));
			const FString TargetPinId = Read(Edge, TEXT("targetPinId"));
			DocKeys.Add(EndpointKey(SourceNodeId, SourcePinId, TargetNodeId, TargetPinId));

			UUnrealCanvasBoardGraphNode* const* SourceNode = ById.Find(SourceNodeId);
			UUnrealCanvasBoardGraphNode* const* TargetNode = ById.Find(TargetNodeId);
			UEdGraphPin* SourcePin = SourceNode ? (*SourceNode)->FindPinByUnrealCanvasId(SourcePinId) : nullptr;
			UEdGraphPin* TargetPin = TargetNode ? (*TargetNode)->FindPinByUnrealCanvasId(TargetPinId) : nullptr;

			// The reason, not just the failure. Every one of these is a different bug -- a node the
			// reader skipped, a pin the kind manifest did not produce, and a pair of pins that both
			// exist and were never linked are three separate stories, and the last one is the only one
			// that points at the linker.
			const TCHAR* Reason = nullptr;
			if (!SourceNode)
			{
				Reason = TEXT("no source node in the graph");
			}
			else if (!TargetNode)
			{
				Reason = TEXT("no target node in the graph");
			}
			else if (!SourcePin)
			{
				Reason = TEXT("the source node has no such pin");
			}
			else if (!TargetPin)
			{
				Reason = TEXT("the target node has no such pin");
			}
			else if (!SourcePin->LinkedTo.Contains(TargetPin))
			{
				Reason = TEXT("both pins exist but are not linked");
			}

			if (!Reason)
			{
				continue;
			}

			const TSharedRef<FJsonObject> Entry = MakeShared<FJsonObject>();
			Entry->SetStringField(TEXT("edgeId"), EdgeId);
			Entry->SetStringField(TEXT("source"), FString::Printf(TEXT("%s:%s"), *SourceNodeId, *SourcePinId));
			Entry->SetStringField(TEXT("target"), FString::Printf(TEXT("%s:%s"), *TargetNodeId, *TargetPinId));
			Entry->SetStringField(TEXT("sourceTitle"), SourceNode
				? (*SourceNode)->GetNodeTitle(ENodeTitleType::ListView).ToString() : FString());
			Entry->SetStringField(TEXT("targetTitle"), TargetNode
				? (*TargetNode)->GetNodeTitle(ENodeTitleType::ListView).ToString() : FString());
			Entry->SetStringField(TEXT("reason"), Reason);
			Missing.Add(MakeShared<FJsonValueObject>(Entry));
		}
	}

	// And the other direction. Walked from the INPUT side only, so each link is seen once: LinkedTo is
	// symmetric, and counting both ends would report every wire twice.
	TArray<TSharedPtr<FJsonValue>> Extra;
	int32 GraphLinks = 0;
	for (const TPair<FString, UUnrealCanvasBoardGraphNode*>& Pair : ById)
	{
		for (const UEdGraphPin* Pin : Pair.Value->Pins)
		{
			if (!Pin || Pin->Direction != EGPD_Input)
			{
				continue;
			}
			for (const UEdGraphPin* Linked : Pin->LinkedTo)
			{
				const UUnrealCanvasBoardGraphNode* SourceNode =
					Linked ? Cast<UUnrealCanvasBoardGraphNode>(Linked->GetOwningNodeUnchecked()) : nullptr;
				if (!SourceNode)
				{
					continue;
				}
				++GraphLinks;

				const FString Key = EndpointKey(SourceNode->GetUnrealCanvasNodeId(), Linked->PinName.ToString(),
					Pair.Key, Pin->PinName.ToString());
				if (DocKeys.Contains(Key))
				{
					continue;
				}

				const TSharedRef<FJsonObject> Entry = MakeShared<FJsonObject>();
				Entry->SetStringField(TEXT("source"), FString::Printf(TEXT("%s:%s"),
					*SourceNode->GetUnrealCanvasNodeId(), *Linked->PinName.ToString()));
				Entry->SetStringField(TEXT("target"), FString::Printf(TEXT("%s:%s"),
					*Pair.Key, *Pin->PinName.ToString()));
				Entry->SetStringField(TEXT("sourceTitle"), SourceNode->GetNodeTitle(ENodeTitleType::ListView).ToString());
				Entry->SetStringField(TEXT("targetTitle"), Pair.Value->GetNodeTitle(ENodeTitleType::ListView).ToString());
				Extra.Add(MakeShared<FJsonValueObject>(Entry));
			}
		}
	}

	const TSharedRef<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("canvasId"), Doc->GetContainer().GetCanvasId());
	Payload->SetBoolField(TEXT("editable"), Graph->CanEdit());
	Payload->SetNumberField(TEXT("docEdges"), DocEdges);
	Payload->SetNumberField(TEXT("graphLinks"), GraphLinks);
	Payload->SetNumberField(TEXT("missing"), Missing.Num());
	Payload->SetNumberField(TEXT("extra"), Extra.Num());
	Payload->SetArrayField(TEXT("missingEdges"), Missing);
	Payload->SetArrayField(TEXT("extraLinks"), Extra);

	// Emit, not EmitIfChanged: a query has to answer twice, or a checker cannot tell a fresh reply from
	// the previous one.
	UnrealCanvasDebugState::Emit(TEXT("links"), TEXT("compare"), Payload);

	UE_LOGF(LogUnrealCanvasGraphEditor, Log,
		"UnrealCanvas.Graph.Links: %d document edge(s), %d graph link(s), %d missing, %d extra -> state channel.",
		DocEdges, GraphLinks, Missing.Num(), Extra.Num());
}

/** Copy/cut/paste/duplicate, driven and read back -- see SUnrealCanvasGraphView::ClipboardFromConsole for
 *  why the selection cannot be built by clicking. */
static FAutoConsoleCommand GUnrealCanvasClipboardCommand(
	TEXT("UnrealCanvas.Graph.Clipboard"),
	TEXT("Run a clipboard gesture and publish the result on the Unreal Canvas state channel (channel\n")
	TEXT("\"clipboard\"):\n")
	TEXT("  UnrealCanvas.Graph.Clipboard copy|cut|duplicate <nodeIdPrefix> [<nodeIdPrefix> ...]\n")
	TEXT("  UnrealCanvas.Graph.Clipboard paste [<x> <y>]\n")
	TEXT("  UnrealCanvas.Graph.Clipboard peek\n")
	TEXT("Each prefix must name exactly one node. `paste` without coordinates uses the graph's own\n")
	TEXT("paste location, as a keystroke would. Needs UnrealCanvas.DebugState 1."),
	FConsoleCommandWithArgsDelegate::CreateStatic(&SUnrealCanvasGraphView::ClipboardFromConsole));

void SUnrealCanvasGraphView::ClipboardFromConsole(const TArray<FString>& Args)
{
	LiveViews.RemoveAll([](const TWeakPtr<SUnrealCanvasGraphView>& Weak) { return !Weak.IsValid(); });

	if (LiveViews.Num() == 0)
	{
		UE_LOGF(LogUnrealCanvasGraphEditor, Warning, "UnrealCanvas.Graph.Clipboard: no Unreal Canvas graph view is open.");
		return;
	}
	if (LiveViews.Num() > 1)
	{
		UE_LOGF(LogUnrealCanvasGraphEditor, Warning,
			"UnrealCanvas.Graph.Clipboard: %d graph views are open; using the most recently opened.", LiveViews.Num());
	}

	const TSharedPtr<SUnrealCanvasGraphView> View = LiveViews.Last().Pin();
	if (!View.IsValid() || !View->Graph.IsValid() || View->CanvasStack.Num() == 0)
	{
		UE_LOGF(LogUnrealCanvasGraphEditor, Warning, "UnrealCanvas.Graph.Clipboard: no canvas is open.");
		return;
	}

	// Same reason as the palette command: the output goes to a channel that is off by default, so a
	// silent success here would look exactly like the feature not working.
	if (!UnrealCanvasDebugState::IsEnabled())
	{
		UE_LOGF(LogUnrealCanvasGraphEditor, Warning,
			"UnrealCanvas.Graph.Clipboard: the state channel is off, so there is nowhere to publish. Run "
			"`UnrealCanvas.DebugState 1` first, or relaunch with -UnrealCanvasDebugState.");
		return;
	}

	const FString Verb = Args.Num() > 0 ? Args[0].ToLower() : FString(TEXT("peek"));
	const bool bNeedsSelection = (Verb == TEXT("copy") || Verb == TEXT("cut") || Verb == TEXT("duplicate"));
	if (Verb != TEXT("copy") && Verb != TEXT("cut") && Verb != TEXT("duplicate")
		&& Verb != TEXT("paste") && Verb != TEXT("peek"))
	{
		UE_LOGF(LogUnrealCanvasGraphEditor, Warning,
			"UnrealCanvas.Graph.Clipboard: '%ls' is not one of copy, cut, paste, duplicate, peek.", *Args[0]);
		return;
	}

	UUnrealCanvasBoardGraph* Graph = View->Graph.Get();
	const TSharedRef<FUnrealCanvasBoardDoc> Doc = View->CanvasStack.Last().Doc;

	// ── Selection, for the gestures that need one ────────────────────────────
	if (bNeedsSelection)
	{
		if (Args.Num() < 2)
		{
			UE_LOGF(LogUnrealCanvasGraphEditor, Warning,
				"UnrealCanvas.Graph.Clipboard %ls: name at least one node by id prefix.", *Verb);
			return;
		}

		if (!View->GraphEditor.IsValid())
		{
			UE_LOGF(LogUnrealCanvasGraphEditor, Warning, "UnrealCanvas.Graph.Clipboard: the graph editor is not built yet.");
			return;
		}

		// Resolved fully before anything is selected: a prefix that names two nodes has to be an error
		// rather than a coin flip, and a half-applied selection would make the next gesture act on a set
		// the caller did not ask for.
		TArray<UUnrealCanvasBoardGraphNode*> Selection;
		for (int32 Index = 1; Index < Args.Num(); ++Index)
		{
			UUnrealCanvasBoardGraphNode* Match = nullptr;
			int32 Matches = 0;
			for (UEdGraphNode* EdNode : Graph->Nodes)
			{
				UUnrealCanvasBoardGraphNode* Node = Cast<UUnrealCanvasBoardGraphNode>(EdNode);
				if (Node && Node->GetUnrealCanvasNodeId().StartsWith(Args[Index], ESearchCase::IgnoreCase))
				{
					++Matches;
					Match = Node;
				}
			}
			if (Matches != 1)
			{
				UE_LOGF(LogUnrealCanvasGraphEditor, Warning,
					"UnrealCanvas.Graph.Clipboard: node prefix '%ls' names %d nodes; it must name exactly one.",
					*Args[Index], Matches);
				return;
			}
			Selection.Add(Match);
		}

		// Through the graph editor widget, NOT `Graph->SelectNodeSet`, and the difference is the whole
		// reason this comment exists. `UEdGraph` holds no selection: SelectNodeSet only raises a
		// GRAPHACTION_SelectNode notification, and SGraphPanel::OnGraphChanged deliberately defers
		// handling it to an active timer (SGraphPanel.cpp: "the *only* reason we defer these actions is
		// because code higher up the call stack assumes that the node is created later"). A console
		// command runs to completion inside one frame, so it would then read the selection that was in
		// place BEFORE it -- every gesture acting on the previous gesture's selection, one behind,
		// forever, and silently, because the command still reports success and the nodes really do
		// highlight a frame later.
		//
		// Found by clipboard-check: `copy a b` on a fresh canvas filled the clipboard with 0 nodes and
		// the NEXT command saw 2 selected. Selecting on the panel is also simply closer to the gesture
		// being stood in for -- a user's click goes to the panel's selection manager, which is the same
		// set `SelectedUnrealCanvasNodes` reads.
		View->GraphEditor->ClearSelectionSet();
		for (UUnrealCanvasBoardGraphNode* Node : Selection)
		{
			View->GraphEditor->SetNodeSelection(Node, /*bSelect*/ true);
		}
	}

	// ── The gesture ─────────────────────────────────────────────────────────
	const TSharedRef<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("verb"), Verb);
	Payload->SetStringField(TEXT("canvasId"), Doc->GetContainer().GetCanvasId());
	Payload->SetBoolField(TEXT("editable"), View->IsGraphEditable());

	// The CanExecute the real command list would consult, published rather than merely obeyed: a gate
	// asserting that Paste is unavailable on a read-only canvas needs to see the refusal, and a gesture
	// that did nothing because it was disabled reads identically to one that did nothing because it is
	// broken.
	const bool bCanCopy = View->CanCopySelection();
	const bool bCanCut = View->CanCutSelection();
	const bool bCanPaste = View->CanPasteFromClipboard();
	const bool bCanDuplicate = View->CanDuplicateSelection();
	const TSharedRef<FJsonObject> CanJson = MakeShared<FJsonObject>();
	CanJson->SetBoolField(TEXT("copy"), bCanCopy);
	CanJson->SetBoolField(TEXT("cut"), bCanCut);
	CanJson->SetBoolField(TEXT("paste"), bCanPaste);
	CanJson->SetBoolField(TEXT("duplicate"), bCanDuplicate);
	Payload->SetObjectField(TEXT("canExecute"), CanJson);

	// Counted before the edit so a checker can assert the delta rather than an absolute -- the canvas a
	// gate runs against is a real one and its node count is not the gate's business.
	const int32 NodesBefore = CountDocArray(*Doc, TEXT("nodes"));
	const int32 EdgesBefore = CountDocArray(*Doc, TEXT("edges"));

	bool bRan = false;
	UnrealCanvasNodeClipboard::FPasteResult Result;
	if (Verb == TEXT("copy") && bCanCopy)
	{
		View->CopySelection();
		bRan = true;
	}
	else if (Verb == TEXT("cut") && bCanCut)
	{
		View->CutSelection();
		bRan = true;
	}
	else if (Verb == TEXT("duplicate") && bCanDuplicate)
	{
		// Not View->DuplicateSelection(), only so the result can be published. Same payload, same unset
		// cursor, same shared PastePayload -- if these two ever diverge the gate stops testing the
		// handler, so keep them one line apart.
		TSet<FString> NodeIds;
		for (const UUnrealCanvasBoardGraphNode* Node : View->SelectedUnrealCanvasNodes())
		{
			NodeIds.Add(Node->GetUnrealCanvasNodeId());
		}
		Result = View->PastePayload(
			UnrealCanvasNodeClipboard::Gather(*Doc, NodeIds),
			TOptional<FIntPoint>(),
			LOCTEXT("DuplicateNodes", "Duplicate Nodes"),
			TEXT("duplicate"));
		bRan = true;
	}
	else if (Verb == TEXT("paste") && bCanPaste)
	{
		TOptional<FIntPoint> Cursor;
		if (Args.Num() >= 3)
		{
			Cursor = FIntPoint(FCString::Atoi(*Args[1]), FCString::Atoi(*Args[2]));
		}
		else if (View->GraphEditor.IsValid())
		{
			const FVector2f Location = View->GraphEditor->GetPasteLocation2f();
			Cursor = FIntPoint(FMath::RoundToInt(Location.X), FMath::RoundToInt(Location.Y));
		}
		Payload->SetBoolField(TEXT("anchorForced"), Args.Num() >= 3);
		Result = View->PastePayload(
			UnrealCanvasNodeClipboard::Get(),
			Cursor,
			LOCTEXT("PasteNodes", "Paste Nodes"),
			TEXT("paste"));
		bRan = true;
	}
	Payload->SetBoolField(TEXT("ran"), bRan);

	// ── The read-back ───────────────────────────────────────────────────────
	const UnrealCanvasNodeClipboard::FPayload& Clip = UnrealCanvasNodeClipboard::Get();
	const TSharedRef<FJsonObject> ClipJson = MakeShared<FJsonObject>();
	ClipJson->SetStringField(TEXT("canvasId"), Clip.CanvasId);
	ClipJson->SetNumberField(TEXT("nodes"), Clip.Nodes.Num());
	ClipJson->SetNumberField(TEXT("edges"), Clip.Edges.Num());
	{
		TArray<TSharedPtr<FJsonValue>> Kinds;
		for (const TSharedPtr<FJsonObject>& Node : Clip.Nodes)
		{
			FString Kind;
			if (Node.IsValid())
			{
				Node->TryGetStringField(TEXT("kind"), Kind);
			}
			Kinds.Add(MakeShared<FJsonValueString>(Kind));
		}
		ClipJson->SetArrayField(TEXT("kinds"), Kinds);
	}
	Payload->SetObjectField(TEXT("clipboard"), ClipJson);

	if (Verb == TEXT("paste") || Verb == TEXT("duplicate"))
	{
		const TSharedRef<FJsonObject> PasteJson = MakeShared<FJsonObject>();
		PasteJson->SetNumberField(TEXT("nodes"), Result.Nodes.Num());
		PasteJson->SetNumberField(TEXT("links"), Result.Links.Num());
		PasteJson->SetNumberField(TEXT("anchorX"), Result.Anchor.X);
		PasteJson->SetNumberField(TEXT("anchorY"), Result.Anchor.Y);

		TArray<TSharedPtr<FJsonValue>> Ids, Refusals;
		for (const UnrealCanvasNodeClipboard::FPastedNode& Node : Result.Nodes)
		{
			const TSharedRef<FJsonObject> Entry = MakeShared<FJsonObject>();
			Entry->SetStringField(TEXT("from"), Node.SourceNodeId);
			Entry->SetStringField(TEXT("id"), Node.NodeId);
			Ids.Add(MakeShared<FJsonValueObject>(Entry));
		}
		for (const FText& Refusal : Result.Refusals)
		{
			Refusals.Add(MakeShared<FJsonValueString>(Refusal.ToString()));
		}
		PasteJson->SetArrayField(TEXT("pasted"), Ids);
		PasteJson->SetArrayField(TEXT("refusals"), Refusals);
		Payload->SetObjectField(TEXT("result"), PasteJson);
	}

	// The document's own count, not the result's. This is the assertion the whole command exists for:
	// "the paste says it made 3 nodes" and "the file now has 3 more nodes" are different claims, and the
	// second is the one a round-trip contract is about.
	const TSharedRef<FJsonObject> DocJson = MakeShared<FJsonObject>();
	DocJson->SetNumberField(TEXT("nodesBefore"), NodesBefore);
	DocJson->SetNumberField(TEXT("nodesAfter"), CountDocArray(*Doc, TEXT("nodes")));
	DocJson->SetNumberField(TEXT("edgesBefore"), EdgesBefore);
	DocJson->SetNumberField(TEXT("edgesAfter"), CountDocArray(*Doc, TEXT("edges")));
	DocJson->SetNumberField(TEXT("graphNodes"), Graph->Nodes.Num());
	Payload->SetObjectField(TEXT("document"), DocJson);

	// Emit, not EmitIfChanged: two identical duplicates in a row are two events, and a checker that
	// cannot tell them apart cannot test the second one.
	UnrealCanvasDebugState::Emit(TEXT("clipboard"), Verb, Payload);

	UE_LOGF(LogUnrealCanvasGraphEditor, Log,
		"UnrealCanvas.Graph.Clipboard %ls: %ls, clipboard holds %d node(s) -> state channel.",
		*Verb, bRan ? TEXT("ran") : TEXT("refused"), Clip.Nodes.Num());
}

void SUnrealCanvasGraphView::Construct(const FArguments& InArgs)
{
	OnCanvasShown = InArgs._OnCanvasShown;
	OnNodeSelected = InArgs._OnNodeSelected;

	LiveViews.Add(SharedThis(this));

	BindCommands();

	if (GEditor)
	{
		GEditor->RegisterForUndo(this);
	}

	// The chrome is built ONCE and the document swaps underneath it. Rebuilding ChildSlot per
	// document (which is what this widget used to do) is what would make the breadcrumb flicker in
	// and out of existence on every navigation, and it is also why the graph-view tag used to be
	// re-added on every open -- AddMetadata appends, so the store saw one more UnrealCanvas.GraphView tag
	// per canvas opened.
	ChildSlot
	[
		SNew(SVerticalBox)

		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SNew(SBorder)
			.BorderImage(FAppStyle::GetBrush("Brushes.Header"))
			.Padding(FMargin(6.f, 3.f))
			// Nothing is open until a canvas is; a breadcrumb bar over an empty state would be a
			// trail to nowhere.
			//
			// Deliberate divergence from the web, which hides its trail at the root: theirs is a
			// floating pill over the canvas, so appearing costs no layout, while this is a docked
			// strip and a graph that changes height the moment you enter a subgraph reads as a
			// glitch. It also gives the navigation status somewhere to live before there is a trail.
			.Visibility_Lambda([this]
			{
				return CanvasStack.Num() > 0 ? EVisibility::Visible : EVisibility::Collapsed;
			})
			[
				SNew(SHorizontalBox)

				+ SHorizontalBox::Slot()
				.FillWidth(1.f)
				.VAlign(VAlign_Center)
				[
					SAssignNew(BreadcrumbTrail, SHorizontalBox)
				]

				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.Text_Lambda([this] { return NavStatus; })
					.ColorAndOpacity(FSlateColor::UseSubduedForeground())
					.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.BreadcrumbStatus")))
				]
			]
		]

		+ SVerticalBox::Slot()
		.FillHeight(1.f)
		[
			SAssignNew(GraphOverlay, SOverlay)

			// Under the graph, and outside it: the panel's own backdrop is one appearance for every
			// graph editor in the Engine, where Unreal Canvas's is a fact about which canvas is open. Mounted
			// here rather than rebuilt per navigation so it keeps painting across the moment the graph
			// is being replaced.
			+ SOverlay::Slot()
			[
				SAssignNew(Backdrop, SUnrealCanvasGraphBackdrop)
			]

			+ SOverlay::Slot()
			[
				SAssignNew(GraphHost, SBox)
			]

			// How many result images are still being decoded, in the corner, and nothing else. The web
			// puts the same readout in the same place and arrived at the same shape by
			// deleting: no phase name, no bar, no pill -- a canvas open is not a task the user started,
			// so anything that announces itself is an interruption rather than an answer. Its whole job
			// is to distinguish "nothing has appeared yet" from "nothing is going to".
			//
			// Hit-test invisible: it sits over the graph surface, and a number the user cannot click is
			// still a number that would swallow a marquee-select started in that corner.
			+ SOverlay::Slot()
			.HAlign(HAlign_Right)
			.VAlign(VAlign_Bottom)
			.Padding(FMargin(0.f, 0.f, 10.f, 6.f))
			[
				SNew(STextBlock)
				.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.ImageLoadStatus")))
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
				.Visibility_Lambda([]
				{
					return FUnrealCanvasImageLoadQueue::Get().GetStatus().IsBusy()
						? EVisibility::HitTestInvisible
						: EVisibility::Collapsed;
				})
				.Text_Lambda([]
				{
					const FUnrealCanvasImageLoadStatus Status = FUnrealCanvasImageLoadQueue::Get().GetStatus();
					return FText::Format(
						LOCTEXT("ImageLoadProgress", "{0} / {1}"), Status.Done, Status.Total);
				})
			]

			// Slot 3 is the maximized view's, added and removed on demand. Kept as an overlay rather
			// than as a swap of GraphHost's content so the graph keeps its zoom, scroll and selection
			// while it is covered -- restoring must put the user back exactly where they were.
		]
	];

	// The store cannot tag an SGraphEditor from inside it, so the tag goes on this wrapper: the
	// harness needs one stable handle for "the graph surface" to scope queries and screenshots to.
	AddMetadata(MakeShared<FTagMetaData>(TEXT("UnrealCanvas.GraphView")));

	// Only when asked for. An active timer keeps this widget ticking, which is a fine price for a test
	// harness and not one to charge every user for. Twice a second: fast enough that a check which
	// resizes the window and then reads the state is not racing it, slow enough to be free.
	if (UnrealCanvasDebugState::IsEnabled())
	{
		RegisterActiveTimer(0.5f, FWidgetActiveTimerDelegate::CreateSP(this, &SUnrealCanvasGraphView::PollDebugState));

		// A run transition gets its own line rather than being noticed by the next poll. Both would
		// record it -- the poll is what covers a run that starts and ends between two of them -- but a
		// line labelled `run` says a state CHANGED, where a `poll` line only says what was true when
		// somebody looked, and it lands immediately instead of up to half a second later.
		FUnrealCanvasRunStateStore::Get().OnChanged().AddSPLambda(
			this, [this]() { PublishDebugState(TEXT("run")); });
	}

	ClearDocument();
}

SUnrealCanvasGraphView::~SUnrealCanvasGraphView()
{
	// Not merely tidiness: the console command sweeps stale entries, but a session that never runs it
	// would grow this array by one per tab opened and closed for as long as the editor lives.
	LiveViews.RemoveAll([this](const TWeakPtr<SUnrealCanvasGraphView>& Weak)
	{
		return !Weak.IsValid() || Weak.Pin().Get() == this;
	});

	if (GEditor)
	{
		GEditor->UnregisterForUndo(this);
	}

	// The graph is about to be collected while the undo buffer may still hold its nodes. Same reason as
	// the navigation case in ShowTopOfStack.
	if (Graph.IsValid())
	{
		Graph->MarkAbandoned();
	}
}

void SUnrealCanvasGraphView::PostUndo(bool /*bSuccess*/)
{
	// The transaction buffer has already restored NodePosX/Y and each node has already pushed that back
	// into its document (UUnrealCanvasBoardGraphNode::PostEditUndo). What is left is the picture: SGraphPanel
	// caches node positions in its slots, so without this the data moves and the nodes do not.
	//
	// Harmless for an undo that had nothing to do with Unreal Canvas, which is what makes sharing the editor's
	// global transaction buffer safe here: re-reading positions that did not change is a no-op.
	if (Graph.IsValid())
	{
		Graph->NotifyGraphChanged();
	}

	// And the panel: an undo of a param edit changes the document without changing the selection, so
	// nothing else would tell the details panel that what it is displaying is now stale. Re-reporting
	// the same selection is the cheapest correct answer -- the panel rebuilds from the document, which
	// is where the undo landed.
	if (GraphEditor.IsValid())
	{
		ReportSelection(GraphEditor->GetSelectedNodes());
	}

	PublishDebugState(TEXT("undo"));
}

void SUnrealCanvasGraphView::PostRedo(bool bSuccess)
{
	PostUndo(bSuccess);
}

bool SUnrealCanvasGraphView::IsGraphEditable() const
{
	return CanvasStack.Num() > 0 && CanvasStack.Last().Doc->CanSave();
}

void SUnrealCanvasGraphView::BindCommands()
{
	const FUnrealCanvasGraphCommands& Commands = FUnrealCanvasGraphCommands::Get();

	CommandList = MakeShared<FUICommandList>();

	// Undo/redo are not bound by SGraphEditor -- the asset editors that host graphs bind them from their
	// own toolkit, and this graph has no toolkit. Without these two lines Ctrl+Z inside the Unreal Canvas tab
	// does nothing at all, which is a worse first impression of "editable" than not being editable.
	// Routed to the editor's global transaction buffer rather than a private one: node moves are
	// recorded by the engine's own FScopedTransaction in SNodePanel, and that is where they land.
	CommandList->MapAction(
		FGenericCommands::Get().Undo,
		FExecuteAction::CreateLambda([] { if (GEditor) { GEditor->UndoTransaction(); } }));
	CommandList->MapAction(
		FGenericCommands::Get().Redo,
		FExecuteAction::CreateLambda([] { if (GEditor) { GEditor->RedoTransaction(); } }));

	CommandList->MapAction(
		Commands.FrameSelection,
		FExecuteAction::CreateSP(this, &SUnrealCanvasGraphView::FrameSelection));
	CommandList->MapAction(
		Commands.FrameAll,
		FExecuteAction::CreateLambda([this]
		{
			if (GraphEditor.IsValid())
			{
				GraphEditor->ZoomToFit(/*bOnlySelection*/ false);
			}
		}));
	CommandList->MapAction(
		Commands.ToggleMaximize,
		FExecuteAction::CreateSP(this, &SUnrealCanvasGraphView::ToggleMaximize));

	// No CanExecute, on purpose, and it costs the right-click entry its greying: a W that does nothing is
	// indistinguishable from a W that is not bound, so `StartCompare` writes the reason into the status
	// line instead ("Select two nodes to compare"). The menu entry resolves this same mapping, so it
	// stays clickable with one node selected and answers the same way -- one behaviour, two entry points,
	// rather than a menu that greys and a key that is silent about the identical situation.
	CommandList->MapAction(
		Commands.CompareSelection,
		FExecuteAction::CreateSP(this, &SUnrealCanvasGraphView::StartCompare));
	CommandList->MapAction(
		Commands.RunSelection,
		FExecuteAction::CreateSP(this, &SUnrealCanvasGraphView::RunSelection));
	CommandList->MapAction(
		Commands.CancelSelection,
		FExecuteAction::CreateSP(this, &SUnrealCanvasGraphView::CancelSelection));

	// Delete is not bound by SGraphEditor either, for the same reason undo is not: the hosting toolkit
	// normally owns it. The CanExecute is what greys the right-click "Delete" entry out on a read-only
	// canvas rather than letting it fire and silently do nothing.
	CommandList->MapAction(
		FGenericCommands::Get().Delete,
		FExecuteAction::CreateSP(this, &SUnrealCanvasGraphView::DeleteSelection),
		FCanExecuteAction::CreateSP(this, &SUnrealCanvasGraphView::CanDeleteSelection));

	// Copy/cut/paste/duplicate, unbound by SGraphEditor for the same reason as delete and undo. Note
	// that Copy's CanExecute is NOT gated on the canvas being editable: the 51 case-collision canvases
	// open read-only (see the class comment), and being able to lift a node graph out of one is the most
	// useful thing you can do with a document you are not allowed to write.
	CommandList->MapAction(
		FGenericCommands::Get().Copy,
		FExecuteAction::CreateSP(this, &SUnrealCanvasGraphView::CopySelection),
		FCanExecuteAction::CreateSP(this, &SUnrealCanvasGraphView::CanCopySelection));
	CommandList->MapAction(
		FGenericCommands::Get().Cut,
		FExecuteAction::CreateSP(this, &SUnrealCanvasGraphView::CutSelection),
		FCanExecuteAction::CreateSP(this, &SUnrealCanvasGraphView::CanCutSelection));
	CommandList->MapAction(
		FGenericCommands::Get().Paste,
		FExecuteAction::CreateSP(this, &SUnrealCanvasGraphView::PasteFromClipboard),
		FCanExecuteAction::CreateSP(this, &SUnrealCanvasGraphView::CanPasteFromClipboard));
	CommandList->MapAction(
		FGenericCommands::Get().Duplicate,
		FExecuteAction::CreateSP(this, &SUnrealCanvasGraphView::DuplicateSelection),
		FCanExecuteAction::CreateSP(this, &SUnrealCanvasGraphView::CanDuplicateSelection));

	// Rename, unbound by SGraphEditor for the same reason as the rest of this list. The base
	// UEdGraphSchema adds no Rename entry either -- only the Blueprint schema does -- so both the F2
	// shortcut and the right-click entry come from here. CanExecute is what makes it grey rather than
	// silent on a read-only canvas and on a multi-selection.
	CommandList->MapAction(
		FGenericCommands::Get().Rename,
		FExecuteAction::CreateSP(this, &SUnrealCanvasGraphView::RenameSelection),
		FCanExecuteAction::CreateSP(this, &SUnrealCanvasGraphView::CanRenameSelection));
}

TArray<UUnrealCanvasBoardGraphNode*> SUnrealCanvasGraphView::SelectedUnrealCanvasNodes() const
{
	TArray<UUnrealCanvasBoardGraphNode*> Nodes;
	if (!GraphEditor.IsValid())
	{
		return Nodes;
	}

	const FGraphPanelSelectionSet& Selection = GraphEditor->GetSelectedNodes();
	Nodes.Reserve(Selection.Num());
	for (UObject* Selected : Selection)
	{
		if (UUnrealCanvasBoardGraphNode* Node = Cast<UUnrealCanvasBoardGraphNode>(Selected))
		{
			Nodes.Add(Node);
		}
	}
	return Nodes;
}

TArray<UUnrealCanvasBoardGraphNode*> SUnrealCanvasGraphView::SelectedUnrealCanvasNodesInOrder() const
{
	TArray<UUnrealCanvasBoardGraphNode*> Nodes = SelectedUnrealCanvasNodes();

	// Nodes whose id was never recorded sort to the end rather than to the front. They are the ones the
	// order channel does not know about -- a selection that arrived some way `ReportSelection` did not
	// see -- and putting an unknown on the left would be a guess presented as the user's choice.
	const TArray<FString>& Order = SelectionOrder;
	Nodes.StableSort([&Order](const UUnrealCanvasBoardGraphNode& A, const UUnrealCanvasBoardGraphNode& B)
	{
		const int32 IndexA = Order.IndexOfByKey(A.GetUnrealCanvasNodeId());
		const int32 IndexB = Order.IndexOfByKey(B.GetUnrealCanvasNodeId());
		return (IndexA == INDEX_NONE ? MAX_int32 : IndexA) < (IndexB == INDEX_NONE ? MAX_int32 : IndexB);
	});

	return Nodes;
}

bool SUnrealCanvasGraphView::CanDeleteSelection() const
{
	if (!IsGraphEditable())
	{
		return false;
	}

	for (const UUnrealCanvasBoardGraphNode* Node : SelectedUnrealCanvasNodes())
	{
		if (Node->CanUserDeleteNode())
		{
			return true;
		}
	}
	return false;
}

bool SUnrealCanvasGraphView::CanRenameSelection() const
{
	if (!IsGraphEditable())
	{
		return false;
	}

	const TArray<UUnrealCanvasBoardGraphNode*> Selected = SelectedUnrealCanvasNodes();
	return Selected.Num() == 1 && Selected[0]->GetCanRenameNode();
}

void SUnrealCanvasGraphView::RenameSelection()
{
	if (!CanRenameSelection() || !GraphEditor.IsValid())
	{
		return;
	}

	GraphEditor->IsNodeTitleVisible(SelectedUnrealCanvasNodes()[0], /*bRequestRename*/ true);
}

void SUnrealCanvasGraphView::DeleteSelection()
{
	if (!CanDeleteSelection())
	{
		return;
	}

	TArray<UUnrealCanvasBoardGraphNode*> Doomed;
	for (UUnrealCanvasBoardGraphNode* Node : SelectedUnrealCanvasNodes())
	{
		if (Node->CanUserDeleteNode())
		{
			Doomed.Add(Node);
		}
	}

	DeleteNodes(Doomed,
		FText::Format(LOCTEXT("DeleteNodesFmt", "Delete {0}|plural(one=Node,other=Nodes)"),
			FText::AsNumber(Doomed.Num())));
}

void SUnrealCanvasGraphView::DeleteNodes(const TArray<UUnrealCanvasBoardGraphNode*>& Doomed, const FText& TransactionLabel)
{
	if (Doomed.Num() == 0 || !Graph.IsValid() || !GraphEditor.IsValid())
	{
		return;
	}

	const FScopedTransaction Transaction(TransactionLabel);

	if (!Graph->BeginStructureEdit())
	{
		return;
	}

	// Before the nodes go, so the details panel is not left rendering a destroyed node. It reads the
	// selection, and a deleted node is still a valid UObject pointer for a while.
	GraphEditor->ClearSelectionSet();

	for (UUnrealCanvasBoardGraphNode* Node : Doomed)
	{
		// Modify() first: the node's own record has to be in the transaction for PostEditUndo to be
		// called on it at all, which is what puts it back in the document on undo.
		Node->Modify();
		Node->RemoveFromDocument();

		// DestroyNode breaks this node's links itself, through UEdGraph::RemoveNode rather than through
		// the schema -- so the Break* overrides do not double-fire, and the edges have already gone from
		// the document with the node above.
		Node->DestroyNode();
	}

	Graph->EndStructureEdit();
	Graph->NotifyGraphChanged();
	ReportSelection(FGraphPanelSelectionSet());
	PublishDebugState(TEXT("delete"));
}

bool SUnrealCanvasGraphView::CanCopySelection() const
{
	return CanvasStack.Num() > 0 && SelectedUnrealCanvasNodes().Num() > 0;
}

void SUnrealCanvasGraphView::CopySelection()
{
	if (!CanCopySelection())
	{
		return;
	}

	const TArray<UUnrealCanvasBoardGraphNode*> Selected = SelectedUnrealCanvasNodes();
	TSet<FString> NodeIds;
	NodeIds.Reserve(Selected.Num());
	for (const UUnrealCanvasBoardGraphNode* Node : Selected)
	{
		NodeIds.Add(Node->GetUnrealCanvasNodeId());
	}

	// Container kinds are NOT filtered out here. A copy is a read, so copying one costs nothing, and the
	// refusal belongs at paste where the user can see which nodes arrived -- see UnrealCanvasNodeClipboard.
	UnrealCanvasNodeClipboard::FPayload Payload = UnrealCanvasNodeClipboard::Gather(*CanvasStack.Last().Doc, NodeIds);
	const int32 Count = Payload.Nodes.Num();
	const int32 Wires = Payload.Edges.Num();
	UnrealCanvasNodeClipboard::Set(MoveTemp(Payload));

	// The wire count is worth saying: an edge with one end outside the selection is not copied, so
	// "3 nodes, 0 wires" tells a user who expected a connected chain that they missed a node, at the
	// moment they can still fix it rather than after the paste arrives unwired.
	NavStatus = FText::Format(
		LOCTEXT("CopiedFmt", "Copied {0}|plural(one=node,other=nodes) and {1}|plural(one=wire,other=wires)."),
		FText::AsNumber(Count), FText::AsNumber(Wires));
	PublishDebugState(TEXT("copy"));
}

bool SUnrealCanvasGraphView::CanCutSelection() const
{
	return CanCopySelection() && CanDeleteSelection();
}

void SUnrealCanvasGraphView::CutSelection()
{
	if (!CanCutSelection())
	{
		return;
	}

	// Copy first, and outside the transaction: it writes nothing to the document, and a clipboard is not
	// undoable -- a Ctrl+Z after a cut has to put the nodes back without emptying the clipboard the user
	// is about to paste from.
	CopySelection();

	TArray<UUnrealCanvasBoardGraphNode*> Doomed;
	for (UUnrealCanvasBoardGraphNode* Node : SelectedUnrealCanvasNodes())
	{
		if (Node->CanUserDeleteNode())
		{
			Doomed.Add(Node);
		}
	}

	DeleteNodes(Doomed,
		FText::Format(LOCTEXT("CutNodesFmt", "Cut {0}|plural(one=Node,other=Nodes)"),
			FText::AsNumber(Doomed.Num())));
	PublishDebugState(TEXT("cut"));
}

bool SUnrealCanvasGraphView::CanPasteFromClipboard() const
{
	return IsGraphEditable() && UnrealCanvasNodeClipboard::Get().IsValid();
}

void SUnrealCanvasGraphView::PasteFromClipboard()
{
	if (!CanPasteFromClipboard() || !GraphEditor.IsValid())
	{
		return;
	}

	// The graph editor's own answer, not the platform cursor's: it returns the cursor position in graph
	// space when the paste came from a keystroke over the panel, and the view centre when it came from a
	// menu -- which is the difference between "paste where I am looking" and "paste at wherever the mouse
	// happened to be when I opened the menu".
	const FVector2f Location = GraphEditor->GetPasteLocation2f();
	const FIntPoint Cursor(FMath::RoundToInt(Location.X), FMath::RoundToInt(Location.Y));

	PastePayload(
		UnrealCanvasNodeClipboard::Get(),
		Cursor,
		LOCTEXT("PasteNodes", "Paste Nodes"),
		TEXT("paste"));
}

bool SUnrealCanvasGraphView::CanDuplicateSelection() const
{
	if (!IsGraphEditable())
	{
		return false;
	}

	for (const UUnrealCanvasBoardGraphNode* Node : SelectedUnrealCanvasNodes())
	{
		if (Node->CanDuplicateNode())
		{
			return true;
		}
	}
	return false;
}

void SUnrealCanvasGraphView::DuplicateSelection()
{
	if (!CanDuplicateSelection() || CanvasStack.Num() == 0)
	{
		return;
	}

	TSet<FString> NodeIds;
	for (const UUnrealCanvasBoardGraphNode* Node : SelectedUnrealCanvasNodes())
	{
		NodeIds.Add(Node->GetUnrealCanvasNodeId());
	}

	// The whole selection, including any node CanDuplicateNode refused, because the refused ones still
	// belong to the bounding box the copy is placed beside -- a duplicate of the two nodes flanking a
	// subgraph should land clear of all three, not on top of the one in the middle.
	const UnrealCanvasNodeClipboard::FPayload Payload =
		UnrealCanvasNodeClipboard::Gather(*CanvasStack.Last().Doc, NodeIds);

	// Unset cursor: beside the source. Never through the clipboard -- Ctrl+D must not cost the user
	// whatever they had copied.
	PastePayload(
		Payload,
		TOptional<FIntPoint>(),
		LOCTEXT("DuplicateNodes", "Duplicate Nodes"),
		TEXT("duplicate"));
}

UnrealCanvasNodeClipboard::FPasteResult SUnrealCanvasGraphView::PastePayload(
	const UnrealCanvasNodeClipboard::FPayload& Payload,
	TOptional<FIntPoint> Cursor,
	const FText& TransactionLabel,
	const FString& DebugEvent)
{
	// What actually landed, not what was planned. The two differ -- a node the graph half failed on, a
	// wire whose pin the minted node does not have -- and every caller that reports a number to a user
	// or a checker wants the first one.
	UnrealCanvasNodeClipboard::FPasteResult Applied;

	if (!IsGraphEditable() || !Graph.IsValid() || !GraphEditor.IsValid() || !Payload.IsValid())
	{
		return Applied;
	}

	const FUnrealCanvasNodeKindManifest& Manifest = FUnrealCanvasManifestCache::Get().GetManifest();
	const TSharedRef<FUnrealCanvasBoardDoc> Doc = CanvasStack.Last().Doc;

	// Every rule -- placement, re-minting, which pin ids survive, which edges survive, what a copy
	// sheds, what is refused -- is decided here, headlessly, before a transaction is open. This function
	// only applies the answer.
	const UnrealCanvasNodeClipboard::FPasteResult Pasted =
		UnrealCanvasNodeClipboard::Paste(Payload, *Doc, Manifest, Cursor);

	Applied.Refusals = Pasted.Refusals;
	Applied.Anchor = Pasted.Anchor;

	// Reported whether or not anything pasted, and before the early-out: a paste of one subgraph node
	// produces no nodes and one refusal, and that refusal is the entire answer to "why did nothing
	// happen".
	if (Pasted.Refusals.Num() > 0)
	{
		NavStatus = FText::Join(FText::FromString(TEXT(" ")), Pasted.Refusals);
	}

	if (!Pasted.IsValid())
	{
		PublishDebugState(DebugEvent);
		return Applied;
	}

	const FScopedTransaction Transaction(TransactionLabel);

	if (!Graph->BeginStructureEdit())
	{
		return Applied;
	}

	// Document first, then graph, then Modify() -- the order FUnrealCanvasSchemaAction_NewNode::PerformAction
	// establishes, and for its reasons: a graph node built from a JSON object that is not in the document
	// views nothing, and a node whose own record is not in the transaction never gets PostEditUndo, so an
	// undo would take it out of the graph and leave it in the file.
	TMap<FString, UUnrealCanvasBoardGraphNode*> ByNodeId;
	TSet<const UEdGraphNode*> Created;
	for (const UnrealCanvasNodeClipboard::FPastedNode& Node : Pasted.Nodes)
	{
		if (!UnrealCanvasBoardEdits::InsertNode(*Doc, Node.NodeJson, INDEX_NONE))
		{
			continue;
		}

		UUnrealCanvasBoardGraphNode* GraphNode = Graph->CreateNodeFromJson(Node.NodeJson, Manifest);
		if (!GraphNode)
		{
			int32 Unused = INDEX_NONE;
			UnrealCanvasBoardEdits::RemoveNode(*Doc, Node.NodeId, Unused);
			continue;
		}

		GraphNode->Modify();
		ByNodeId.Add(Node.NodeId, GraphNode);
		Created.Add(GraphNode);
		Applied.Nodes.Add(Node);
	}

	// Wires: link in the graph, then commit each target pin once.
	//
	// MakeLinkTo directly rather than through the schema's TryCreateConnection, which would be the wrong
	// question twice over. These wires were legal in the document they were copied from, so re-litigating
	// them can only produce a disagreement; and TryCreateConnection's job includes BREAKING an existing
	// link on a scalar input to make room, which on a freshly minted node can only mean breaking a wire
	// this same paste just made.
	TArray<UEdGraphPin*> ToCommit;
	for (const UnrealCanvasNodeClipboard::FLink& Link : Pasted.Links)
	{
		UUnrealCanvasBoardGraphNode** Source = ByNodeId.Find(Link.SourceNodeId);
		UUnrealCanvasBoardGraphNode** Target = ByNodeId.Find(Link.TargetNodeId);
		if (!Source || !Target)
		{
			continue;
		}

		UEdGraphPin* SourcePin = (*Source)->FindPinByUnrealCanvasId(Link.SourcePinId);
		UEdGraphPin* TargetPin = (*Target)->FindPinByUnrealCanvasId(Link.TargetPinId);
		if (!SourcePin || !TargetPin)
		{
			// A pin the payload named and the minted node does not have. Real, not defensive: a bundle
			// port's pins are minted per connected reference, so a kind whose pin surface changed between
			// the copy and the paste (a server upgrade, a different build) drops the wire and keeps the
			// nodes, which is the recoverable half.
			continue;
		}

		SourcePin->MakeLinkTo(TargetPin);
		ToCommit.AddUnique(TargetPin);
		Applied.Links.Add(Link);
	}
	Graph->CommitPinLinks(ToCommit);

	Graph->EndStructureEdit();
	Graph->NotifyGraphChanged();

	// Selecting the copies rather than leaving the originals selected, so a second Ctrl+D duplicates the
	// duplicate and walks -- and so the details panel follows what was just made. bFromUI is load-bearing
	// here for the reason PerformAction spells out: a selection arriving while a visual update is pending
	// is discarded unless it is marked user-invoked.
	Graph->SelectNodeSet(Created, /*bFromUI*/ true);

	if (Applied.Refusals.Num() == 0)
	{
		NavStatus = FText::Format(
			LOCTEXT("PastedFmt", "Pasted {0}|plural(one=node,other=nodes) and {1}|plural(one=wire,other=wires)."),
			FText::AsNumber(Applied.Nodes.Num()), FText::AsNumber(Applied.Links.Num()));
	}

	PublishDebugState(DebugEvent);
	return Applied;
}

TArray<FString> SUnrealCanvasGraphView::CurrentCanvasPath() const
{
	TArray<FString> Path;
	Path.Reserve(CanvasStack.Num());
	for (const FCanvasStackEntry& Entry : CanvasStack)
	{
		Path.Add(Entry.Doc->GetContainer().GetCanvasId());
	}
	return Path;
}

void SUnrealCanvasGraphView::RunSelection()
{
	if (!GraphEditor.IsValid() || CanvasStack.Num() == 0)
	{
		return;
	}

	const FGraphPanelSelectionSet Selection = GraphEditor->GetSelectedNodes();
	if (Selection.Num() == 0)
	{
		NavStatus = LOCTEXT("RunNoSelection", "Select a node to run it.");
		return;
	}

	// Several nodes at once is now a sensible gesture rather than one this had to refuse: the chain
	// plans them together, so a selection that happens to contain a node and its own upstream runs
	// each once, in order, instead of dispatching the downstream one against an input that is still
	// being made.
	TArray<FString> Targets;
	FName FirstUnrunnableKind;
	for (UObject* Selected : Selection)
	{
		const UUnrealCanvasBoardGraphNode* Node = Cast<UUnrealCanvasBoardGraphNode>(Selected);
		if (!Node)
		{
			continue;
		}

		// Answered here rather than left to the launcher, because the two refusals are different in
		// kind. "This kind has no service to call" is a property of the node the user picked -- a Text
		// node is never going to run -- so it reads as an answer to what they just asked. A dispatch
		// that fails once it has tried belongs on the node, and that is where the launcher puts it.
		if (!FUnrealCanvasRunLauncher::IsRunnableNode(Node->GetNodeJson(), Node->GetUnrealCanvasKind()))
		{
			if (FirstUnrunnableKind.IsNone())
			{
				FirstUnrunnableKind = Node->GetUnrealCanvasKind();
			}
			continue;
		}

		Targets.AddUnique(Node->GetUnrealCanvasNodeId());
	}

	if (Targets.Num() == 0)
	{
		NavStatus = FirstUnrunnableKind.IsNone()
			? LOCTEXT("RunNoSelection", "Select a node to run it.")
			: FText::Format(
				  LOCTEXT("RunNotRunnableFmt", "{0} nodes are not run from here."),
				  FText::FromName(FirstUnrunnableKind));
		return;
	}

	NavStatus = FText::GetEmpty();

	FUnrealCanvasRunLauncher::RunChain(
		CanvasStack.Last().Doc,
		CanvasStack.Last().Doc->GetContainer().GetCanvasId(),
		Targets,
		CurrentCanvasPath());
}

void SUnrealCanvasGraphView::CancelSelection()
{
	if (!GraphEditor.IsValid() || CanvasStack.Num() == 0)
	{
		return;
	}

	// Every selected node, matching RunSelection: Stop on a selection that Run accepted has to mean
	// the same set. Cancelling a node that is part of a chain stops the whole chain (see
	// FUnrealCanvasRunLauncher::Cancel), so the second and later calls are no-ops -- which is why this can
	// stay a plain loop rather than deduplicating chains first.
	const FString CanvasId = CanvasStack.Last().Doc->GetContainer().GetCanvasId();
	for (UObject* Selected : GraphEditor->GetSelectedNodes())
	{
		if (const UUnrealCanvasBoardGraphNode* Node = Cast<UUnrealCanvasBoardGraphNode>(Selected))
		{
			FUnrealCanvasRunLauncher::Cancel(CanvasId, Node->GetUnrealCanvasNodeId());
		}
	}
}

void SUnrealCanvasGraphView::ToggleMaximize()
{
	if (MaximizedView.IsValid())
	{
		RestoreFromMaximized();
		return;
	}

	if (!GraphEditor.IsValid())
	{
		return;
	}

	const TArray<UUnrealCanvasBoardGraphNode*> Selected = SelectedUnrealCanvasNodes();
	if (Selected.Num() != 1)
	{
		// Said out loud rather than ignored. A key that does nothing is indistinguishable from a key
		// that is broken, and this is the one case where the user is one click away from it working.
		NavStatus = Selected.Num() == 0
			? LOCTEXT("MaximizeNoSelection", "Select a node to maximize it.")
			: Selected.Num() == 2
				// Two selected is not a mistake, it is the other feature -- so name the key rather than
				// ask for a smaller selection the user does not want.
				? LOCTEXT("MaximizeTwoSelected", "Two nodes selected — press W to compare them.")
				: LOCTEXT("MaximizeMultiSelection", "Select a single node to maximize it.");
		return;
	}

	NavStatus = FText::GetEmpty();
	OpenMaximized(MakeMaximizedTarget(*Selected[0]), FUnrealCanvasMaximizedTarget());
}

void SUnrealCanvasGraphView::MaximizeNode(UUnrealCanvasBoardGraphNode& Node)
{
	// Replace rather than stack, exactly as StartCompare does: an overlay under an overlay keeps
	// decoding for nobody. Reached from a node's own toolbar, so unlike ToggleMaximize there is no
	// selection to interrogate and nothing to refuse -- the user named the node by pressing its button.
	if (MaximizedView.IsValid())
	{
		RestoreFromMaximized();
	}

	NavStatus = FText::GetEmpty();
	OpenMaximized(MakeMaximizedTarget(Node), FUnrealCanvasMaximizedTarget());
}

void SUnrealCanvasGraphView::StartCompare()
{
	if (!GraphEditor.IsValid())
	{
		return;
	}

	// A compare replaces a maximize rather than layering over it. Pressing W with one node maximized
	// and two selected is a coherent request -- the selection under the overlay never changed -- and
	// stacking a second overlay on the first would leave the one underneath decoding for nobody.
	if (MaximizedView.IsValid())
	{
		RestoreFromMaximized();
	}

	const TArray<UUnrealCanvasBoardGraphNode*> Selected = SelectedUnrealCanvasNodesInOrder();
	if (Selected.Num() != 2)
	{
		NavStatus = Selected.Num() < 2
			? LOCTEXT("CompareTooFew", "Select two nodes to compare them.")
			: LOCTEXT("CompareTooMany", "Compare takes exactly two nodes.");
		return;
	}

	NavStatus = FText::GetEmpty();
	OpenMaximized(MakeMaximizedTarget(*Selected[0]), MakeMaximizedTarget(*Selected[1]));
}

FUnrealCanvasMaximizedTarget SUnrealCanvasGraphView::MakeMaximizedTarget(const UUnrealCanvasBoardGraphNode& Node) const
{
	FUnrealCanvasMaximizedTarget Out;
	Out.NodeJson = Node.GetNodeJson();
	Out.NodeId = Node.GetUnrealCanvasNodeId();
	// `TSharedRef` on the stack entry, `TSharedPtr` on the target: an empty stack has no document to
	// hand over, and a ref cannot say that. Assigned in a statement rather than a ternary for the same
	// reason -- the two branches have no common type.
	if (CanvasStack.Num() > 0)
	{
		Out.Doc = CanvasStack.Last().Doc;
	}
	Out.CanvasId = Out.Doc.IsValid() ? Out.Doc->GetContainer().GetCanvasId() : FString();
	Out.Title = Node.GetNodeTitle(ENodeTitleType::FullTitle);
	return Out;
}

void SUnrealCanvasGraphView::OpenMaximized(
	const FUnrealCanvasMaximizedTarget& InTarget, const FUnrealCanvasMaximizedTarget& InCompareTarget)
{
	GraphOverlay->AddSlot()
	[
		SAssignNew(MaximizedView, SUnrealCanvasMaximizedView, InTarget)
		.CompareTarget(InCompareTarget)
		.OnClose(FSimpleDelegate::CreateSP(this, &SUnrealCanvasGraphView::RestoreFromMaximized))
	];

	// Focus moves to the overlay so Esc and Space reach it. Without this the graph panel keeps focus
	// and Space would re-fire the command that opened the view -- which closes it, one frame later,
	// for no visible reason.
	FSlateApplication::Get().SetKeyboardFocus(MaximizedView, EFocusCause::SetDirectly);

	// The overlay is a fact about the surface, not about the graph, so nothing else publishes it.
	PublishDebugState(TEXT("maximize"));
}

void SUnrealCanvasGraphView::RestoreFromMaximized()
{
	if (!MaximizedView.IsValid())
	{
		return;
	}

	GraphOverlay->RemoveSlot(MaximizedView.ToSharedRef());
	MaximizedView.Reset();

	// Handed back explicitly, but NEXT frame -- and the delay is the whole point. This is usually
	// called from inside the overlay's own Esc handler, and Slate revalidates the focus path after an
	// event finishes routing: focus set here synchronously is on a widget that is about to be found
	// missing, so Slate clears it to the window and F, Home and Space all stop working until the user
	// clicks the canvas. Measured, not theorised: Esc-then-Space did nothing until this moved a tick.
	if (!bRefocusPending)
	{
		bRefocusPending = true;
		RegisterActiveTimer(0.f, FWidgetActiveTimerDelegate::CreateSP(this, &SUnrealCanvasGraphView::RefocusGraph));
	}
}

EActiveTimerReturnType SUnrealCanvasGraphView::RefocusGraph(double, float)
{
	bRefocusPending = false;

	// Not while something is maximized: a rebuild that happens to land between the Esc and this tick
	// would otherwise steal focus back off an overlay the user just opened.
	if (GraphEditor.IsValid() && !MaximizedView.IsValid())
	{
		// CaptureKeyboard, not SetKeyboardFocus(GraphEditor): SGraphEditor is a thin public wrapper that
		// does NOT override SupportsKeyboardFocus, so focusing it makes Slate walk *up* the path looking
		// for something focusable and settle on the window -- which is indistinguishable from the focus
		// loss this function exists to repair. CaptureKeyboard forwards to the implementation, which
		// focuses the graph panel: the widget that actually runs the command bindings.
		GraphEditor->CaptureKeyboard();
	}

	return EActiveTimerReturnType::Stop;
}

void SUnrealCanvasGraphView::FrameSelection()
{
	if (!GraphEditor.IsValid())
	{
		return;
	}

	const bool bHasSelection = GraphEditor->GetSelectedNodes().Num() > 0;
	GraphEditor->ZoomToFit(bHasSelection);
}

void SUnrealCanvasGraphView::FocusNodes(const TArray<FString>& NodeIdPrefixes, const TOptional<float> DesiredZoom)
{
	if (!GraphEditor.IsValid() || !Graph.IsValid())
	{
		UE_LOGF(LogUnrealCanvasGraphEditor, Warning, "UnrealCanvas.Graph.Focus: no canvas is open.");
		return;
	}

	GraphEditor->ClearSelectionSet();

	TArray<FString> Missing;
	TArray<FString> Ambiguous;
	int32 Found = 0;

	for (const FString& Prefix : NodeIdPrefixes)
	{
		UUnrealCanvasBoardGraphNode* Match = nullptr;
		int32 Matches = 0;

		for (UEdGraphNode* EdNode : Graph->Nodes)
		{
			UUnrealCanvasBoardGraphNode* Node = Cast<UUnrealCanvasBoardGraphNode>(EdNode);
			if (Node && Node->GetUnrealCanvasNodeId().StartsWith(Prefix, ESearchCase::IgnoreCase))
			{
				++Matches;
				Match = Node;
			}
		}

		// Refused rather than resolved: a prefix that names two nodes means the caller does not know
		// which node it is about to assert on, and picking one for it turns that into a flaky test
		// instead of an error message.
		if (Matches > 1)
		{
			Ambiguous.Add(FString::Printf(TEXT("%s (%d nodes)"), *Prefix, Matches));
			continue;
		}
		if (Matches == 0)
		{
			Missing.Add(Prefix);
			continue;
		}

		GraphEditor->SetNodeSelection(Match, /*bSelect*/ true);
		++Found;
	}

	if (Missing.Num() > 0 || Ambiguous.Num() > 0)
	{
		UE_LOGF(LogUnrealCanvasGraphEditor, Warning, "UnrealCanvas.Graph.Focus: %ls%ls%ls",
			Missing.Num() > 0 ? *FString::Printf(TEXT("no node matches %ls. "), *FString::Join(Missing, TEXT(", "))) : TEXT(""),
			Ambiguous.Num() > 0 ? *FString::Printf(TEXT("ambiguous: %ls. "), *FString::Join(Ambiguous, TEXT(", "))) : TEXT(""),
			Found > 0 ? *FString::Printf(TEXT("framing the %d that matched."), Found) : TEXT("nothing to frame."));
	}

	if (Found == 0)
	{
		return;
	}

	SGraphPanel* Panel = GraphEditor->GetGraphPanel();
	FSlateRect Bounds;
	if (!DesiredZoom.IsSet() || !Panel || !Panel->GetBoundsForSelectedNodes(Bounds))
	{
		// bOnlySelection, which is the whole point -- and it pads, so a single node arrives at a
		// comfortable zoom rather than filling the panel edge to edge.
		GraphEditor->ZoomToFit(/*bOnlySelection*/ true);
		UE_LOGF(LogUnrealCanvasGraphEditor, Log, "UnrealCanvas.Graph.Focus: framed %d node(s).", Found);
		return;
	}

	// A frame at a REQUESTED zoom, which exists because "frame these, then wheel to a workable zoom"
	// is not the same gesture as "frame these at a workable zoom". ZoomToFit picks whatever zoom the
	// selection needs, and a harness whose gestures need a zoom range (a pin is ~12px, so below about
	// 0.6x aiming at one aims at its neighbour) then has to wheel -- and the wheel zooms about the
	// CURSOR, so it slides the very nodes that were just framed. That failed as a refused drag on a
	// pin 10px outside the panel's left edge, reported as belonging to the canvas browser next door,
	// which reads as a broken drop rather than as a view that moved.
	const FVector2f PanelSize = Panel->GetTickSpaceGeometry().GetLocalSize();
	// Padded, because aiming at a pin is aiming at the node's BOUNDARY: a frame that fits the node
	// exactly puts its pins on the seam, where the widget under the point is whatever is beside the
	// panel. One default node's width of margin, so the pin band is comfortably inside.
	constexpr float EdgePad = 100.0f;
	const FVector2f Extent = FVector2f(FMath::Max(Bounds.GetSize().X, 1.0f), FMath::Max(Bounds.GetSize().Y, 1.0f));
	const float Fit = FMath::Min(
		FMath::Max(PanelSize.X - 2.0f * EdgePad, 1.0f) / Extent.X,
		FMath::Max(PanelSize.Y - 2.0f * EdgePad, 1.0f) / Extent.Y);
	const float Target = FMath::Min(*DesiredZoom, Fit);

	// Zoom first, then centre on the zoom that LANDED. `RestoreViewSettings` snaps to the nearest level
	// in the panel's zoom table, so an offset computed from the requested zoom miscentres by the
	// rounding error times half the panel -- ~100px on this panel, which is the difference between a
	// pin being on screen and not.
	GraphEditor->SetViewLocation(FVector2f(Panel->GetViewOffset()), Target);
	FVector2f Unused = FVector2f::ZeroVector;
	float Landed = Target;
	GraphEditor->GetViewLocation(Unused, Landed);
	Landed = FMath::Max(Landed, UE_KINDA_SMALL_NUMBER);
	GraphEditor->SetViewLocation(FVector2f(Bounds.GetCenter()) - PanelSize * 0.5f / Landed, Landed);

	UE_LOGF(LogUnrealCanvasGraphEditor, Log, "UnrealCanvas.Graph.Focus: framed %d node(s) at %.2fx%ls.", Found, Landed,
		Target < *DesiredZoom - UE_KINDA_SMALL_NUMBER
			? *FString::Printf(TEXT(" (%.2fx was asked for; the selection does not fit at it)"), *DesiredZoom)
			: TEXT(""));
}

void SUnrealCanvasGraphView::SetDocument(const TSharedRef<FUnrealCanvasBoardDoc>& Doc)
{
	// Opening a canvas from the browser is a new root, so wherever the user had navigated to inside
	// the previous canvas is gone. Bumping the serial matters as much as clearing the stack: a child
	// fetch started in the OLD canvas must not land in the new one.
	++NavSerial;
	NavStatus = FText::GetEmpty();

	CanvasStack.Empty();
	CanvasStack.Add(FCanvasStackEntry{ Doc, MakeCanvasLabel(Doc) });

	ShowTopOfStack();
}

void SUnrealCanvasGraphView::RefreshCurrent()
{
	if (CanvasStack.Num() == 0)
	{
		return;
	}

	ShowTopOfStack();
}

void SUnrealCanvasGraphView::ShowTopOfStack()
{
	// The maximized view holds a node from the graph that is about to be thrown away. Closing it here
	// rather than trying to re-target it is the honest answer: after a navigation the user is looking
	// at a different canvas, and a result panel that survived it would be describing a node that is no
	// longer on screen.
	RestoreFromMaximized();

	if (CanvasStack.Num() == 0)
	{
		ClearDocument();
		return;
	}

	const TSharedRef<FUnrealCanvasBoardDoc> Doc = CanvasStack.Last().Doc;

	// The run store learns the breadcrumb, root first. Two things need it and neither can re-derive it:
	// a run started here gets the ancestor path that lights up every container above it, and
	// `UnrealCanvas.SimulateNodeState .` gets a name for "the canvas on screen". Published on every
	// navigation, including back up, so it never describes a canvas the user has left.
	const TArray<FString> CanvasPath = CurrentCanvasPath();
	FUnrealCanvasRunStateStore::Get().SetVisibleCanvasPath(CanvasPath);

	// Whatever the server is still running for this canvas becomes visible again here -- a
	// generation started before the editor was closed, or started by the web UI a minute ago, or
	// simply still going while the user navigated away and back. This is the whole of the recovery
	// story: the server owns the execution, so re-adopting is asking it what it has rather than
	// restoring anything. Cheap to repeat, because the coordinator skips runs it is already polling,
	// and silent when the server is down.
	FUnrealCanvasRunLauncher::Adopt(Doc, Doc->GetContainer().GetCanvasId(), CanvasPath);

	// A fresh graph per document rather than a reset one: the graph is a disposable view of the
	// JSON, so rebuilding from scratch removes a whole class of "stale node survived the reload"
	// bugs at the cost of an allocation nobody will ever measure.
	//
	// The graph being replaced is told so first. Its nodes are transactional and the undo buffer holds
	// them alive, so without this a Ctrl+Z after a navigation could write a position into a canvas the
	// user is no longer looking at -- see UUnrealCanvasBoardGraph::IsLive.
	if (Graph.IsValid())
	{
		Graph->MarkAbandoned();
	}
	// RF_Transactional as well as RF_Transient, which is not the contradiction it reads as -- the same
	// pairing the nodes already use, for the same reason. The graph is disposable and never saved, but
	// its `Nodes` array and its edge tape have to be undoable: a delete removes an entry from that array
	// and a wiring edit changes the tape, and neither is recorded for an object the transaction system
	// is told not to track. See UUnrealCanvasBoardGraph::EdgesSnapshot.
	Graph.Reset(NewObject<UUnrealCanvasBoardGraph>(
		GetTransientPackage(), NAME_None, RF_Transient | RF_Transactional));

	// What this host can be asked to do to a node, published where a node widget can find it -- the
	// node's toolbar needs Maximize, which belongs to the view rather than to the node. Set BEFORE the
	// rebuild, because the rebuild is what creates the node widgets that read it.
	{
		FUnrealCanvasGraphHostOps Ops;
		Ops.Maximize = FUnrealCanvasGraphNodeOp::CreateSP(this, &SUnrealCanvasGraphView::MaximizeNode);
		Graph->SetHostOps(Ops);
	}

	const FUnrealCanvasGraphRebuildStats Stats =
		Graph->RebuildFromDocument(Doc, FUnrealCanvasManifestCache::Get().GetManifest());
	LastStats = Stats;

	FGraphAppearanceInfo Appearance;
	Appearance.CornerText = CanvasStack.Last().Label;

	SGraphEditor::FGraphEditorEvents Events;
	Events.OnNodeDoubleClicked = FSingleNodeEvent::CreateSP(this, &SUnrealCanvasGraphView::OnNodeDoubleClicked);
	Events.OnSelectionChanged = SGraphEditor::FOnSelectionChanged::CreateSP(this, &SUnrealCanvasGraphView::ReportSelection);

	GraphHost->SetContent(
		SAssignNew(GraphEditor, SGraphEditor)
		.AdditionalCommands(CommandList)
		// Editable exactly when a save would be accepted. A canvas that lost a field to UE's
		// case-insensitive JSON keys refuses to save (FUnrealCanvasBoardDoc::CanSave, 51 of the 283-canvas
		// corpus), and a graph that accepts drags it can never write back is worse than one that plainly
		// does not move: the user's arrangement survives until the reload that throws it away. Bound as
		// an attribute rather than a constant so it re-reads if a document's status ever changes under
		// it. The status line says why -- see ShowTopOfStack.
		.IsEditable(TAttribute<bool>::CreateSP(this, &SUnrealCanvasGraphView::IsGraphEditable))
		.Appearance(Appearance)
		.GraphToEdit(Graph.Get())
		.GraphEvents(Events)
		// The mouse's Back button, for free: SGraphEditorImpl fires this on ThumbMouseButton. It
		// costs one line and it is the gesture people already use for hierarchy everywhere else.
		.OnNavigateHistoryBack(FSimpleDelegate::CreateSP(this, &SUnrealCanvasGraphView::NavigateUp))
		.ShowGraphStateOverlay(false));

	// Tagged so a harness has something to aim at. Every other Unreal Canvas surface is reachable through a
	// node or pin tag, but the palette's gesture is a right-click on *empty* graph space, which by
	// definition has no widget of its own -- and an untagged SGraphEditor is one anonymous row among
	// hundreds in the mirror. With this tag the click can name the graph and pass a normalized point
	// computed from the state channel's `view.rect` and the nodes' `screen` rects, which is the only
	// way to hit a spot the graph is *not* using. Safe to re-add per document: this widget is rebuilt
	// by the SAssignNew above on every navigation, so the metadata cannot accumulate the way the
	// view's own tag once did.
	GraphEditor->AddMetadata(MakeShared<FTagMetaData>(TEXT("UnrealCanvas.GraphPanel")));

	// After construction, because the panel installs the Engine's default table in its own
	// constructor. The level index survives the swap and is re-derived from the zoom amount, and the
	// frame below then chooses a level from the new table anyway.
	if (SGraphPanel* Panel = GraphEditor->GetGraphPanel())
	{
		Panel->SetZoomLevelsContainer(MakeShared<FUnrealCanvasZoomLevels>());
		ApplySurface(Panel);
	}

	RebuildBreadcrumb();

	// Said out loud, on the status line the navigation messages already use. A graph whose nodes simply
	// will not move is indistinguishable from a broken editor unless it says why, and "why" here is a
	// property of this particular document rather than of the build.
	if (!Doc->CanSave())
	{
		NavStatus = LOCTEXT("CanvasReadOnly",
			"Read-only: this canvas has fields Unreal's JSON reader cannot tell apart, so saving it "
			"would delete one. Edit it in the web UI.");
	}

	if (!bFramePending)
	{
		bFramePending = true;
		RegisterActiveTimer(0.f, FWidgetActiveTimerDelegate::CreateSP(this, &SUnrealCanvasGraphView::FrameGraph));
	}

	OnCanvasShown.ExecuteIfBound(
		FUnrealCanvasBoardShown{ Doc, CanvasStack.Last().Label, CanvasStack.Num(), Stats });

	// A fresh graph has an empty selection and therefore fires no selection event. Saying so out loud
	// is what stops a listener from carrying on describing a node that belonged to the canvas the user
	// just navigated away from.
	ReportSelection(FGraphPanelSelectionSet());

	// Deliberately after the framing timer is only *scheduled*, not run: this line records the canvas
	// change with whatever geometry exists now, and the poll below records the framed view a moment
	// later. Two lines describing one navigation is the point -- the harness can tell "opened" from
	// "opened and settled", which is exactly the distinction a single snapshot cannot make.
	PublishDebugState(TEXT("canvas"));
}

FName SUnrealCanvasGraphView::CurrentSurfaceType() const
{
	const FUnrealCanvasSurfaces& Surfaces = FUnrealCanvasManifestCache::Get().GetManifest().GetSurfaces();
	if (CanvasStack.Num() == 0 || !Surfaces.bValid)
	{
		return NAME_None;
	}

	// The root is the one level with nothing above it, and a canvas nobody owns is a canvas surface --
	// the whole of the web's rule (`surfaceTypeForCanvas`). Below the root the owning node's kind
	// decides, and a kind this build has never heard of falls back rather than guessing.
	return CanvasStack.Num() == 1
		? Surfaces.Unowned
		: FUnrealCanvasManifestCache::Get().GetManifest().ResolveChildSurface(CanvasStack.Last().ContainerKind);
}

void SUnrealCanvasGraphView::ApplySurface(SGraphPanel* Panel)
{
	if (!Backdrop.IsValid() || !Panel)
	{
		return;
	}

	const FUnrealCanvasNodeKindManifest& Manifest = FUnrealCanvasManifestCache::Get().GetManifest();
	const FUnrealCanvasSurfaceStyle* Style = Manifest.GetSurfaces().Find(CurrentSurfaceType());
	if (!Style)
	{
		// No surfaces in the manifest, or a surface type it does not describe. Leaving the Engine's
		// backdrop on is the answer rather than inventing colours here: the web owns these hexes, and a
		// second set of them in C++ is a second set to keep in step.
		Backdrop->ClearSurface();
		return;
	}

	SetPanelDrawsBackground(*Panel, false);
	Backdrop->SetSurface(GraphEditor, *Style, Manifest.GetSurfaces().DotGap, Manifest.GetSurfaces().DotRadius);
}

void SUnrealCanvasGraphView::ClearDocument()
{
	RestoreFromMaximized();

	if (Backdrop.IsValid())
	{
		Backdrop->ClearSurface();
	}

	++NavSerial;
	NavStatus = FText::GetEmpty();

	CanvasStack.Empty();
	GraphEditor.Reset();
	Graph.Reset();

	FUnrealCanvasRunStateStore::Get().SetVisibleCanvasPath(TArray<FString>());

	if (BreadcrumbTrail.IsValid())
	{
		BreadcrumbTrail->ClearChildren();
	}

	GraphHost->SetContent(
		SNew(SBox)
		.HAlign(HAlign_Center)
		.VAlign(VAlign_Center)
		[
			SNew(STextBlock)
			.Text(LOCTEXT("NoCanvas", "Select a canvas to open it."))
			.ColorAndOpacity(FSlateColor::UseSubduedForeground())
			.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.GraphEmptyState")))
		]);

	ReportSelection(FGraphPanelSelectionSet());
}

void SUnrealCanvasGraphView::ReportSelection(const FGraphPanelSelectionSet& Selection)
{
	// ── Keep the pick order ──────────────────────────────────────────────────
	// Differenced rather than rebuilt: rebuilding from the set each time would put the ids in hash order
	// and lose the only thing this array exists to remember. Departures first, so an id that was
	// deselected and re-selected in one report goes to the back, which is where the user just put it.
	{
		TSet<FString> Present;
		Present.Reserve(Selection.Num());
		for (UObject* Selected : Selection)
		{
			if (const UUnrealCanvasBoardGraphNode* Node = Cast<UUnrealCanvasBoardGraphNode>(Selected))
			{
				Present.Add(Node->GetUnrealCanvasNodeId());
			}
		}

		SelectionOrder.RemoveAll([&Present](const FString& Id) { return !Present.Contains(Id); });

		for (const FString& Id : Present)
		{
			if (!SelectionOrder.Contains(Id))
			{
				SelectionOrder.Add(Id);
			}
		}
	}

	// Before the early-out below: whether anything is listening to the selection event has nothing to do
	// with whether the harness needs to know what is selected.
	PublishDebugState(TEXT("selection"));

	if (!OnNodeSelected.IsBound())
	{
		return;
	}

	FUnrealCanvasNodeSelected Report;
	Report.SelectionCount = Selection.Num();

	if (CanvasStack.Num() > 0)
	{
		Report.Doc = CanvasStack.Last().Doc;
	}

	// One node or nothing. A multi-selection is reported as a count with no node rather than as the
	// first of several: a panel that silently described one of four selected nodes would be wrong in
	// the way that is hardest to notice.
	UUnrealCanvasBoardGraphNode* Node = Selection.Num() == 1
		? Cast<UUnrealCanvasBoardGraphNode>(*Selection.CreateConstIterator())
		: nullptr;

	if (!Node)
	{
		OnNodeSelected.Execute(Report);
		return;
	}

	// Permission to write, handed over as a bound delegate rather than as the node -- see
	// FUnrealCanvasCommitParam. Bound only for a writable canvas, so the panel's controls light up from the
	// same fact that decides whether the graph itself can be rearranged, not from a second opinion.
	// CreateUObject keeps only a weak reference, so a graph rebuilt out from under a stale panel
	// leaves the delegate unbound rather than calling into a collected node.
	if (IsGraphEditable())
	{
		Report.CommitParam = FUnrealCanvasCommitParam::CreateUObject(
			Node, &UUnrealCanvasBoardGraphNode::SetParamInDocument);
	}

	Report.NodeJson = Node->GetNodeJson();
	Report.NodeId = Node->GetUnrealCanvasNodeId();
	Report.Kind = Node->GetUnrealCanvasKind();
	Report.bUnknownKind = Node->IsUnknownKind();
	Report.Title = Node->GetNodeTitle(ENodeTitleType::FullTitle);

	Report.Pins.Reserve(Node->Pins.Num());
	for (const UEdGraphPin* Pin : Node->Pins)
	{
		if (!Pin)
		{
			continue;
		}

		FUnrealCanvasSelectedPin Entry;
		// PinName is the Unreal Canvas pin id and PinFriendlyName is its name -- see UUnrealCanvasBoardGraphNode,
		// which stores them that way round because two ports on one node routinely share a display name.
		Entry.Id = Pin->PinName.ToString();
		Entry.Name = Pin->PinFriendlyName.IsEmpty() ? Entry.Id : Pin->PinFriendlyName.ToString();
		Entry.DataType = Pin->PinType.PinCategory;
		Entry.bOutput = (Pin->Direction == EGPD_Output);
		Entry.bHidden = Pin->bHidden;
		Entry.bBundle = (Pin->PinType.ContainerType == EPinContainerType::Array);
		Entry.LinkCount = Pin->LinkedTo.Num();

		Report.Pins.Add(MoveTemp(Entry));
	}

	OnNodeSelected.Execute(Report);
}

void SUnrealCanvasGraphView::OnNodeDoubleClicked(UEdGraphNode* InNode)
{
	const UUnrealCanvasBoardGraphNode* Node = Cast<UUnrealCanvasBoardGraphNode>(InNode);
	if (!Node)
	{
		return;
	}

	const FString ChildId = UnrealCanvasChildCanvas::ResolveLiveId(Node->GetNodeJson());
	if (ChildId.IsEmpty())
	{
		// The overwhelmingly common case -- most nodes have no child canvas. Silence is the right
		// answer; a "this node has no subgraph" message would fire on nearly every double-click.
		return;
	}

	EnterChildCanvas(ChildId, Node->GetNodeTitle(ENodeTitleType::ListView), Node->GetUnrealCanvasKind());
}

void SUnrealCanvasGraphView::EnterChildCanvas(const FString& ChildCanvasId, const FText& ContextLabel, FName ContainerKind)
{
	if (ChildCanvasId.IsEmpty())
	{
		return;
	}

	for (int32 Index = 0; Index < CanvasStack.Num(); ++Index)
	{
		if (CanvasStack[Index].Doc->GetContainer().GetCanvasId() == ChildCanvasId)
		{
			// Already somewhere above us on the stack. Popping back is both the cycle guard (a canvas
			// that contains itself is a hand-edited document, not an impossibility) and the honest
			// answer to "take me to X" when X is already open.
			PopTo(Index);
			return;
		}
	}

	const uint32 Serial = ++NavSerial;
	NavStatus = FText::Format(LOCTEXT("NavOpening", "Opening {0}…"), ContextLabel);

	TWeakPtr<SUnrealCanvasGraphView> WeakSelf = SharedThis(this);
	FUnrealCanvasBoardDocCache::Get().Request(ChildCanvasId,
		[WeakSelf, Serial, ContextLabel, ContainerKind](TSharedPtr<FUnrealCanvasBoardDoc> Doc)
		{
			const TSharedPtr<SUnrealCanvasGraphView> Self = WeakSelf.Pin();
			if (!Self.IsValid())
			{
				return;
			}

			// Superseded: the user double-clicked something else, went back, or opened another canvas
			// while this fetch was in flight. Pushing now would drop them somewhere they did not ask
			// to be, which is the worst failure mode a navigation surface has.
			if (Self->NavSerial != Serial)
			{
				return;
			}

			if (!Doc.IsValid())
			{
				Self->NavStatus = FText::Format(LOCTEXT("NavFailed", "Could not open {0}."), ContextLabel);
				return;
			}

			Self->NavStatus = FText::GetEmpty();

			// Labelled by the NODE, not by the canvas -- the same rule the web's breadcrumb uses
			// (buildBreadcrumb in CanvasLayerChrome.tsx), and it is not cosmetic. Child canvases are
			// routinely all called "Graph": the canvas verified against here has six subgraphs and
			// every one of their documents is named "Graph", so a canvas-named trail would read
			// "Graph › Graph" and say nothing. The node's name is the one the user chose.
			const FText Label = ContextLabel.IsEmptyOrWhitespace()
				? MakeCanvasLabel(Doc.ToSharedRef())
				: ContextLabel;

			Self->CanvasStack.Add(FCanvasStackEntry{ Doc.ToSharedRef(), Label, ContainerKind });
			Self->ShowTopOfStack();
		});
}

void SUnrealCanvasGraphView::PopTo(int32 Index)
{
	if (!CanvasStack.IsValidIndex(Index) || Index == CanvasStack.Num() - 1)
	{
		return;
	}

	// Cancels any in-flight enter: going back while a child is still loading means the child is no
	// longer wanted.
	++NavSerial;
	NavStatus = FText::GetEmpty();

	CanvasStack.RemoveAt(Index + 1, CanvasStack.Num() - Index - 1);
	ShowTopOfStack();
}

void SUnrealCanvasGraphView::NavigateUp()
{
	PopTo(CanvasStack.Num() - 2);
}

void SUnrealCanvasGraphView::RebuildBreadcrumb()
{
	if (!BreadcrumbTrail.IsValid())
	{
		return;
	}

	BreadcrumbTrail->ClearChildren();

	if (CanvasStack.Num() > 1)
	{
		BreadcrumbTrail->AddSlot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(0.f, 0.f, 6.f, 0.f)
		[
			SNew(SButton)
			.ButtonStyle(FAppStyle::Get(), "SimpleButton")
			.ToolTipText(LOCTEXT("NavUpTip", "Go up one canvas (or use the mouse's Back button)."))
			.OnClicked_Lambda([this] { NavigateUp(); return FReply::Handled(); })
			.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.BreadcrumbUp")))
			[
				SNew(STextBlock).Text(LOCTEXT("NavUp", "↑ Up"))
			]
		];
	}

	for (int32 Index = 0; Index < CanvasStack.Num(); ++Index)
	{
		if (Index > 0)
		{
			BreadcrumbTrail->AddSlot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(2.f, 0.f)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("NavSeparator", "›"))
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
			];
		}

		const bool bIsCurrent = (Index == CanvasStack.Num() - 1);
		const FText Label = CanvasStack[Index].Label;

		if (bIsCurrent)
		{
			// Exactly one tag per widget: two FTagMetaData entries on one widget are ambiguous to the
			// document store, so the current level answers to its role and not also to its index.
			BreadcrumbTrail->AddSlot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Text(Label)
				.AddMetaData<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.Breadcrumb.Current")))
			];
		}
		else
		{
			BreadcrumbTrail->AddSlot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				SNew(SButton)
				.ButtonStyle(FAppStyle::Get(), "SimpleButton")
				.OnClicked_Lambda([this, Index] { PopTo(Index); return FReply::Handled(); })
				.AddMetaData<FTagMetaData>(FTagMetaData(*FString::Printf(TEXT("UnrealCanvas.Breadcrumb.%d"), Index)))
				[
					SNew(STextBlock)
					.Text(Label)
					.ColorAndOpacity(FSlateColor::UseSubduedForeground())
				]
			];
		}
	}
}

FText SUnrealCanvasGraphView::MakeCanvasLabel(const TSharedRef<FUnrealCanvasBoardDoc>& Doc)
{
	// The document first, because a child canvas is fetched by id and its container is constructed
	// with an empty display name -- only the document itself knows what it is called.
	if (const TSharedPtr<FJsonObject>& Root = Doc->GetRoot())
	{
		FString Name;
		if (Root->TryGetStringField(TEXT("name"), Name) && !Name.IsEmpty())
		{
			return FText::FromString(Name);
		}
	}

	const FString DisplayName = Doc->GetContainer().GetDisplayName();
	if (!DisplayName.IsEmpty())
	{
		return FText::FromString(DisplayName);
	}

	// An unnamed canvas still needs to be distinguishable from the one above it in the trail; the
	// head of the id is short enough to read and long enough to be unique in practice.
	return FText::FromString(Doc->GetContainer().GetCanvasId().Left(8));
}

EActiveTimerReturnType SUnrealCanvasGraphView::FrameGraph(double InCurrentTime, float InDeltaTime)
{
	bFramePending = false;

	if (GraphEditor.IsValid())
	{
		// Frame the canvas on open rather than leaving it at the default camera -- the same call the
		// web UI made for the same reason (web frontend repo, 340a9b9b): a canvas authored around the
		// origin is invisible at the default view, and "it opened empty" is the first thing a user
		// concludes.
		GraphEditor->ZoomToFit(/*bOnlySelection*/ false);
	}

	return EActiveTimerReturnType::Stop;
}

TSharedRef<FJsonObject> SUnrealCanvasGraphView::BuildDebugState() const
{
	const TSharedRef<FJsonObject> State = UnrealCanvasDebugState::DescribeGraph(GraphEditor);
	State->SetObjectField(TEXT("surface"), UnrealCanvasDebugState::DescribeSurface(SharedThis(this)));

	const TSharedRef<FJsonObject> Canvas = MakeShared<FJsonObject>();
	Canvas->SetNumberField(TEXT("depth"), CanvasStack.Num());

	TArray<TSharedPtr<FJsonValue>> Trail;
	Trail.Reserve(CanvasStack.Num());
	for (const FCanvasStackEntry& Entry : CanvasStack)
	{
		Trail.Add(MakeShared<FJsonValueString>(Entry.Label.ToString()));
	}
	Canvas->SetArrayField(TEXT("breadcrumb"), Trail);

	if (CanvasStack.Num() > 0)
	{
		const TSharedRef<FUnrealCanvasBoardDoc> Doc = CanvasStack.Last().Doc;
		Canvas->SetStringField(TEXT("id"), Doc->GetContainer().GetCanvasId());

		// The canvas the user OPENED, as opposed to the level they have descended to. Without it a
		// harness inside a subgraph has no way to say which canvas it is in -- `id` is the child's,
		// and the breadcrumb carries labels, which are not ids and are not unique. It is also what a
		// "get back to where I started" step needs, and it is how the first version of the
		// subgraph-navigation check managed to wait forever for a predicate that could never come true.
		Canvas->SetStringField(TEXT("rootId"), CanvasStack[0].Doc->GetContainer().GetCanvasId());

		// Both names, because they disagree and the disagreement matters: the label is what the
		// breadcrumb and the status line draw (the container node's name below the root), while `name` is
		// what the document calls itself. A canvas whose six subgraphs are all called "Graph" is exactly
		// where a check asserting on the wrong one passes for the wrong reason.
		Canvas->SetStringField(TEXT("label"), CanvasStack.Last().Label.ToString());
		FString Name;
		if (Doc->GetRoot().IsValid())
		{
			Doc->GetRoot()->TryGetStringField(TEXT("name"), Name);
		}
		Canvas->SetStringField(TEXT("name"), Name);

		Canvas->SetBoolField(TEXT("readOnly"), !Doc->CanSave());

		// The write-back's two observable facts, and they are not the same fact. `dirty` is the document
		// holding an edit; `saving` is the queue still owing a write for SOME canvas. A check that drags
		// a node and then reads the file needs to know when to look, and "dirty went false" is the only
		// honest signal -- polling the file until it changes cannot tell a slow save from a lost one.
		Canvas->SetBoolField(TEXT("dirty"), Doc->IsDirty());
		Canvas->SetBoolField(TEXT("saving"), FUnrealCanvasBoardSaveQueue::Get().IsBusy());

		// Writes this canvas has cost since the editor started. The debounce exists to make a five-node
		// drag one PUT instead of five, and one PUT and five PUTs leave the same bytes on disk -- so
		// without a count, coalescing is a claim no check can test.
		Canvas->SetNumberField(TEXT("writes"),
			FUnrealCanvasBoardSaveQueue::Get().WriteCount(Doc->GetContainer().GetCanvasId()));

		// Which backdrop this level is drawn on, and the colour it resolved to. Both, because they fail
		// separately: the type is what a check asserts against the manifest, and the hex is what says
		// the paint actually followed it. Absent on a build whose manifest carries no surfaces, which is
		// the same fact as "the Engine's backdrop is still on".
		const FName SurfaceType = CurrentSurfaceType();
		if (!SurfaceType.IsNone())
		{
			Canvas->SetStringField(TEXT("surfaceType"), SurfaceType.ToString());
			if (const FUnrealCanvasSurfaceStyle* Style = FUnrealCanvasManifestCache::Get().GetManifest().GetSurfaces().Find(SurfaceType))
			{
				Canvas->SetStringField(TEXT("surfaceFill"), Style->Background.ToFColor(true).ToHex());
			}
		}
		Canvas->SetNumberField(TEXT("nodes"), LastStats.Nodes);
		Canvas->SetNumberField(TEXT("edges"), LastStats.Edges);
		Canvas->SetNumberField(TEXT("danglingEdges"), LastStats.DanglingEdges);
		Canvas->SetNumberField(TEXT("unknownKindNodes"), LastStats.UnknownKindNodes);
	}
	State->SetObjectField(TEXT("canvas"), Canvas);

	// What this editor is dispatching, canvas-wide -- including runs on canvases the user has navigated
	// away from, which is exactly what the per-node entries above cannot show. Omitted entirely when
	// nothing is running, so an idle canvas's line is unchanged from before this existed.
	const TMap<FUnrealCanvasRunKey, FString> Active = FUnrealCanvasRunCoordinator::Get().GetActiveExecutions();
	if (Active.Num() > 0)
	{
		TArray<TSharedPtr<FJsonValue>> Runs;
		Runs.Reserve(Active.Num());
		for (const TPair<FUnrealCanvasRunKey, FString>& Pair : Active)
		{
			const TSharedRef<FJsonObject> Entry = MakeShared<FJsonObject>();
			Entry->SetStringField(TEXT("canvasId"), Pair.Key.CanvasId);
			Entry->SetStringField(TEXT("nodeId"), Pair.Key.NodeId);
			Entry->SetStringField(TEXT("executionId"), Pair.Value);
			Runs.Add(MakeShared<FJsonValueObject>(Entry));
		}

		// Sorted, because a TMap's order is a hash order: unsorted, two identical states would emit as
		// two different lines and EmitIfChanged would log a change that did not happen.
		Runs.Sort([](const TSharedPtr<FJsonValue>& A, const TSharedPtr<FJsonValue>& B)
		{
			return A->AsObject()->GetStringField(TEXT("nodeId")) < B->AsObject()->GetStringField(TEXT("nodeId"));
		});

		State->SetArrayField(TEXT("runs"), Runs);
	}

	// Heavy viewers, if any are running. Process-wide rather than canvas-scoped because the budget is:
	// a maximized video and the tile behind it compete in the same pool, and the interesting assertion
	// is about the two of them together.
	const TSharedRef<FJsonObject> LiveMedia = UnrealCanvasDebugState::DescribeLiveMediaPool();
	if (LiveMedia->Values.Num() > 0)
	{
		State->SetObjectField(TEXT("liveMedia"), LiveMedia);
	}

	// Stills, one level down from the heavy viewers and process-wide for the same reason: the decode
	// queue is shared by the graph, the maximized view and every face tile at once.
	const TSharedRef<FJsonObject> ImageLoad = UnrealCanvasDebugState::DescribeImageLoadQueue();
	if (ImageLoad->Values.Num() > 0)
	{
		State->SetObjectField(TEXT("imageLoad"), ImageLoad);
	}

	// No maximized node id: maximizing keeps the graph's selection, so the node is the one already
	// flagged `selected` in the node list. A second copy of that answer is a second thing to keep true.
	State->SetBoolField(TEXT("maximized"), MaximizedView.IsValid());

	// The viewer's own control bar, only while there is one. Written even when the viewer offers
	// nothing -- an empty array is the honest answer for an image, and distinguishing it from a bar
	// that failed to build is the assertion this field exists for.
	if (MaximizedView.IsValid())
	{
		State->SetArrayField(TEXT("previewControls"), MaximizedView->DescribeControls());

		// Where the viewer is looking, in the viewer's own vocabulary. `navStatus` below is the same
		// fact reduced to one number for the header, which is enough to see that *something* moved and
		// not enough to see that a carried camera came back on the right angle -- a reframe onto a
		// rescaled mesh changes the picture and can leave the zoom readout identical. Omitted rather
		// than nulled when the viewer reports no view, so `"navState" in state` means "there is a view
		// to assert on".
		if (const TSharedPtr<FJsonObject> NavState = MaximizedView->DescribeNavigation())
		{
			State->SetObjectField(TEXT("navState"), NavState);
		}

		// Present only while comparing, so `"compare" in state` is the test for it. `maximized` stays
		// true throughout because a compare IS a maximize with a second target -- a separate boolean
		// would invite a gate to assert one and get the other.
		if (const TSharedPtr<FJsonObject> Compare = MaximizedView->DescribeCompare())
		{
			State->SetObjectField(TEXT("compare"), Compare);
		}
	}
	State->SetStringField(TEXT("navStatus"), NavStatus.ToString());

	// The pick order, which nothing else can report: `selected` on each node in the list above is a set
	// membership, and which of two selected nodes lands on the left of a compare is not derivable from
	// it. Always written, empty included -- an absent key would read as "the surface does not track
	// order" rather than "nothing is selected".
	{
		TArray<TSharedPtr<FJsonValue>> Order;
		Order.Reserve(SelectionOrder.Num());
		for (const FString& Id : SelectionOrder)
		{
			Order.Add(MakeShared<FJsonValueString>(Id));
		}
		State->SetArrayField(TEXT("selectionOrder"), Order);
	}

	return State;
}

void SUnrealCanvasGraphView::PublishDebugState(const FString& Event)
{
	if (!UnrealCanvasDebugState::IsEnabled())
	{
		return;
	}

	UnrealCanvasDebugState::EmitIfChanged(TEXT("graphView"), Event, BuildDebugState());
}

EActiveTimerReturnType SUnrealCanvasGraphView::PollDebugState(double, float)
{
	PublishDebugState(TEXT("poll"));
	return EActiveTimerReturnType::Continue;
}

#undef LOCTEXT_NAMESPACE
