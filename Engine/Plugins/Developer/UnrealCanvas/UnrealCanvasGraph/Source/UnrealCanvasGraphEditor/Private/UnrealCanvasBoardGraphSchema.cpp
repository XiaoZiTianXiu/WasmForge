// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasBoardGraphSchema.h"

#include "EdGraph/EdGraphNode.h"
#include "EdGraph/EdGraphPin.h"
#include "Framework/Commands/GenericCommands.h"
#include "UnrealCanvasBundlePorts.h"
#include "UnrealCanvasBoardContainer.h"
#include "UnrealCanvasBoardDoc.h"
#include "UnrealCanvasBoardEdits.h"
#include "UnrealCanvasBoardGraph.h"
#include "UnrealCanvasBoardGraphNode.h"
#include "UnrealCanvasBoardGraphSchemaActions.h"
#include "UnrealCanvasGraphCommands.h"
#include "UnrealCanvasManifestCache.h"
#include "UnrealCanvasNodeMint.h"
#include "ScopedTransaction.h"
#include "ToolMenu.h"
#include "ToolMenuSection.h"

#define LOCTEXT_NAMESPACE "UnrealCanvasBoardGraphSchema"

namespace
{
	/** The Unreal Canvas graph a pin or node belongs to, or null when it belongs to some other kind of graph. */
	UUnrealCanvasBoardGraph* FindUnrealCanvasGraph(const UEdGraphNode* Node)
	{
		return Node ? Cast<UUnrealCanvasBoardGraph>(Node->GetGraph()) : nullptr;
	}

	UUnrealCanvasBoardGraph* FindUnrealCanvasGraph(const UEdGraphPin* Pin)
	{
		return Pin ? FindUnrealCanvasGraph(Pin->GetOwningNodeUnchecked()) : nullptr;
	}

	/** Every INPUT pin whose links this gesture is about to change: the pin itself when it is an input,
	 *  and everything an output feeds. Collected BEFORE the break, because afterwards there is nothing
	 *  left to walk. */
	void CollectAffectedInputs(UEdGraphPin* Pin, TArray<UEdGraphPin*>& Out)
	{
		if (!Pin)
		{
			return;
		}
		if (Pin->Direction == EGPD_Input)
		{
			Out.Add(Pin);
			return;
		}
		for (UEdGraphPin* Linked : Pin->LinkedTo)
		{
			if (Linked && Linked->Direction == EGPD_Input)
			{
				Out.Add(Linked);
			}
		}
	}

	/**
	 * Would a wire dragged from `FromPin` land on any pin of this kind's default surface?
	 *
	 * The type question goes to the manifest, so the palette cannot offer a kind whose drop the schema
	 * would then refuse -- and it asks for the SUGGESTION matrix, which is narrower than the one
	 * CanCreateConnection uses. That asymmetry is the web's, deliberately: the objectRef<->text escape
	 * hatch is legal to wire by hand but must not make a text drag advertise every object-path consumer
	 * in the palette. Narrower is also the safe direction -- everything offered here still connects.
	 *
	 * The checks CanCreateConnection makes that this one does not (same node, occupied scalar input)
	 * are all about pins that exist; a kind that has not been minted yet fails none of them.
	 *
	 * The kind's DEFAULT surface is the honest thing to test even though real nodes grow pins at
	 * runtime: what the user is about to create is a default one.
	 */
	bool KindAcceptsWireFrom(
		const FUnrealCanvasNodeKindManifest& Manifest, const FUnrealCanvasNodeKind& Kind, const UEdGraphPin& FromPin)
	{
		const bool bFromOutput = FromPin.Direction == EGPD_Output;
		const FName FromType = FromPin.PinType.PinCategory;
		const bool bFromBundle = FromPin.PinType.ContainerType == EPinContainerType::Array;

		for (const FUnrealCanvasManifestPin& Pin : Kind.Pins)
		{
			if (Pin.bHidden || Pin.bOutput == bFromOutput)
			{
				continue;
			}

			const bool bOk = bFromOutput
				? Manifest.CanConnect(FromType, Pin.DataType, bFromBundle, Pin.bBundle, /*bSuggestionSurface*/ true)
				: Manifest.CanConnect(Pin.DataType, FromType, Pin.bBundle, bFromBundle, /*bSuggestionSurface*/ true);
			if (bOk)
			{
				return true;
			}
		}
		return false;
	}

	// ── The bundle splice ────────────────────────────────────────────────────
	//
	// Nothing below decides anything about bundles. UnrealCanvasBundlePorts owns every rule, headlessly and
	// with no node kind named anywhere in it; these three helpers translate between EdGraph pins and the
	// document ids that module speaks, and are shared by the ADVERTISE path (CanCreateConnection) and the
	// APPLY path (CreateAutomaticConversionNodeAndConnections) so the two cannot answer differently.

	/** The document endpoints of a would-be splice, plus the graph holding them. Invalid when either pin
	 *  belongs to something other than a Unreal Canvas node in a Unreal Canvas graph with a document. */
	struct FSpliceEnds
	{
		UUnrealCanvasBoardGraph* Graph = nullptr;
		FUnrealCanvasEdgeEnd Source;
		FUnrealCanvasEdgeEnd Target;

		bool IsValid() const { return Graph != nullptr; }
	};

	FSpliceEnds ResolveSpliceEnds(const UEdGraphPin& Output, const UEdGraphPin& Input)
	{
		FSpliceEnds Ends;

		const UUnrealCanvasBoardGraphNode* SourceNode = Cast<UUnrealCanvasBoardGraphNode>(Output.GetOwningNodeUnchecked());
		const UUnrealCanvasBoardGraphNode* TargetNode = Cast<UUnrealCanvasBoardGraphNode>(Input.GetOwningNodeUnchecked());
		if (!SourceNode || !TargetNode)
		{
			return Ends;
		}

		UUnrealCanvasBoardGraph* Graph = FindUnrealCanvasGraph(TargetNode);
		if (!Graph || !Graph->GetDocument().IsValid() || !Graph->CanEdit())
		{
			return Ends;
		}

		// PinName is the Unreal Canvas pin id -- see UUnrealCanvasBoardGraphNode::CreatePinFromJson, which uses the id
		// rather than the label precisely so that a lookup like this one is unambiguous.
		Ends.Graph = Graph;
		Ends.Source = FUnrealCanvasEdgeEnd{ SourceNode->GetUnrealCanvasNodeId(), Output.PinName.ToString() };
		Ends.Target = FUnrealCanvasEdgeEnd{ TargetNode->GetUnrealCanvasNodeId(), Input.PinName.ToString() };
		return Ends;
	}

	/** Would a splice happen if this drop were taken? The whole answer, from the module that owns it. */
	bool CanSpliceBundleFeeder(const UEdGraphPin& Output, const UEdGraphPin& Input)
	{
		const FSpliceEnds Ends = ResolveSpliceEnds(Output, Input);
		if (!Ends.IsValid())
		{
			return false;
		}

		return UnrealCanvasBundlePorts::CanScalarDrop(
			*Ends.Graph->GetDocument(),
			FUnrealCanvasManifestCache::Get().GetManifest(),
			Ends.Source,
			Ends.Target,
			Output.PinType.PinCategory);
	}

	/**
	 * Where a spliced feeder node goes: the midpoint of the two nodes' CENTRES, less half a default
	 * Bundle node.
	 *
	 * The web's arithmetic, constant for constant (CanvasArea.tsx's `newBundlePosition`), so the same
	 * drop in either client leaves the node in the same place -- which is the sort of difference a user
	 * comparing the two UIs side by side reads as one of them being wrong.
	 *
	 * NodeWidth/NodeHeight are 0 on a node nobody has resized, and that is not a gap to paper over: the
	 * web reads `n.width ?? 0` and gets 0 for those same nodes, so a size only the widget knows
	 * contributes nothing to the midpoint in either client.
	 */
	FIntPoint SpliceFeederPosition(const UEdGraphNode& SourceNode, const UEdGraphNode& TargetNode)
	{
		const double CentreX =
			(SourceNode.NodePosX + SourceNode.NodeWidth / 2.0 + TargetNode.NodePosX + TargetNode.NodeWidth / 2.0) / 2.0;
		const double CentreY =
			(SourceNode.NodePosY + SourceNode.NodeHeight / 2.0 + TargetNode.NodePosY + TargetNode.NodeHeight / 2.0) / 2.0;

		return FIntPoint(FMath::RoundToInt(CentreX - 100.0), FMath::RoundToInt(CentreY - 70.0));
	}

	/**
	 * The graph node holding this Unreal Canvas node id, or null.
	 *
	 * A linear scan, and deliberately not an index: UUnrealCanvasBoardGraph keeps no persistent id map (the
	 * one in RebuildFromDocument is a local), and this runs once per completed drop rather than per
	 * frame. An index that could go stale against a graph the user is editing would cost more than the
	 * scan it saves -- the same trade UnrealCanvasGraphEdges states for edges.
	 */
	UUnrealCanvasBoardGraphNode* FindNodeByUnrealCanvasId(UUnrealCanvasBoardGraph& Graph, const FString& NodeId)
	{
		for (UEdGraphNode* Node : Graph.Nodes)
		{
			UUnrealCanvasBoardGraphNode* UnrealCanvasNode = Cast<UUnrealCanvasBoardGraphNode>(Node);
			if (UnrealCanvasNode && UnrealCanvasNode->GetUnrealCanvasNodeId() == NodeId)
			{
				return UnrealCanvasNode;
			}
		}
		return nullptr;
	}
}

FLinearColor UUnrealCanvasBoardGraphSchema::GetPinTypeColor(const FEdGraphPinType& PinType) const
{
	// GetPinColor answers white for a type it does not know, which is exactly right: an unrecognised
	// wire must not borrow the colour of a real one.
	return FUnrealCanvasManifestCache::Get().GetManifest().GetPinColor(PinType.PinCategory);
}

const FPinConnectionResponse UUnrealCanvasBoardGraphSchema::CanCreateConnection(const UEdGraphPin* A, const UEdGraphPin* B) const
{
	if (!A || !B)
	{
		return FPinConnectionResponse(CONNECT_RESPONSE_DISALLOW, LOCTEXT("NoPin", "Invalid pin."));
	}

	if (A->GetOwningNode() == B->GetOwningNode())
	{
		return FPinConnectionResponse(CONNECT_RESPONSE_DISALLOW, LOCTEXT("SameNode", "A node cannot feed itself."));
	}

	if (A->Direction == B->Direction)
	{
		return FPinConnectionResponse(CONNECT_RESPONSE_DISALLOW,
			LOCTEXT("SameDirection", "Connect an output to an input."));
	}

	const UEdGraphPin* Output = (A->Direction == EGPD_Output) ? A : B;
	const UEdGraphPin* Input = (Output == A) ? B : A;

	const bool bOutputBundle = Output->PinType.ContainerType == EPinContainerType::Array;
	const bool bInputBundle = Input->PinType.ContainerType == EPinContainerType::Array;

	const FUnrealCanvasNodeKindManifest& Manifest = FUnrealCanvasManifestCache::Get().GetManifest();

	// The bundle splice, asked BEFORE the arity rule -- because scalar-onto-bundle is precisely what the
	// arity rule refuses, and it is right to. The answer is not "allow it after all", it is "this drop
	// means something else": insert the feeder node that turns N scalars into the array the receptacle
	// wants (UnrealCanvasBundlePorts). Asked before the occupied-input branch below too, and that ordering is
	// load-bearing in the other direction: on the APPEND path the receptacle IS already wired -- to the
	// feeder we are about to extend -- so "replace the existing input" would break the very wire the
	// gesture depends on.
	//
	// Gated on the arity shape first, which is the two flags already computed above rather than a second
	// copy of anything: only a scalar output onto a bundle input can be this gesture, and skipping the
	// question otherwise keeps the create path's speculative node mint off every ordinary hover.
	if (bInputBundle && !bOutputBundle && CanSpliceBundleFeeder(*Output, *Input))
	{
		return FPinConnectionResponse(CONNECT_RESPONSE_MAKE_WITH_CONVERSION_NODE,
			LOCTEXT("AddToBundle", "Add to the bundle."));
	}

	if (!Manifest.CanConnect(Output->PinType.PinCategory, Input->PinType.PinCategory, bOutputBundle, bInputBundle))
	{
		return FPinConnectionResponse(CONNECT_RESPONSE_DISALLOW,
			FText::Format(LOCTEXT("TypeMismatch", "{0} does not connect to {1}."),
				FText::FromName(Output->PinType.PinCategory),
				FText::FromName(Input->PinType.PinCategory)));
	}

	// EVERY Unreal Canvas input pin takes exactly one edge, bundle or not, so a second one replaces the first.
	//
	// This read "a bundle input keeps them all -- that is the entire point of a bundle", and that was
	// a misreading of what a bundle is. A bundle pin's array-ness is a fact about the VALUE it carries,
	// not about how many wires reach it: the ordered set is assembled by a FEEDER NODE upstream (see
	// UnrealCanvasBundlePorts) and arrives down one wire like everything else. Three independent
	// corroborations, because getting this wrong is silent rather than loud:
	//  - the web's own bound-port resolver is `canvas.edges.find(...)`, SINGULAR
	//    (`inputResolution.ts`), so a second edge into a bundle pin is simply never read at run time;
	//  - `neighbourPinsOf` documents "an input pin yields at most one (its upstream source)";
	//  - UnrealCanvasGraphEdges::IncomingByPinId already assumed it ("Last edge wins on a duplicated target
	//    pin. Unreal Canvas's own editors do not produce that") -- and with the old guard, this editor DID.
	// So the cost was a user stacking N wires onto a reference port, seeing N wires, and getting the
	// value of whichever one the document happened to list first.
	if (Input->LinkedTo.Num() > 0)
	{
		return FPinConnectionResponse(
			(Input == A) ? CONNECT_RESPONSE_BREAK_OTHERS_A : CONNECT_RESPONSE_BREAK_OTHERS_B,
			LOCTEXT("ReplaceInput", "Replace the existing input."));
	}

	return FPinConnectionResponse(CONNECT_RESPONSE_MAKE, FText::GetEmpty());
}

bool UUnrealCanvasBoardGraphSchema::TryCreateConnection(UEdGraphPin* A, UEdGraphPin* B) const
{
	// Before BeginStructureEdit, always -- see the note on the break paths below for what goes wrong
	// when it is the other way round. The drag-drop caller already holds GraphEd_CreateConnection and
	// this joins it; the paths that do not (autowire, paste, a schema action) get one from here.
	const FScopedTransaction Transaction(LOCTEXT("CreateConnection", "Connect Pins"));

	UUnrealCanvasBoardGraph* Graph = FindUnrealCanvasGraph(A);
	if (!Graph || !Graph->BeginStructureEdit())
	{
		return false;
	}

	// Both, without asking which is which: BREAK_OTHERS may clear the *input* side's other wire, and
	// after Super the only pin that matters is whichever one is the input. CommitPinLinks ignores
	// outputs, so handing it both is cheaper than deciding here.
	if (!Super::TryCreateConnection(A, B))
	{
		return false;
	}

	Graph->CommitPinLinks({ A, B });
	Graph->EndStructureEdit();
	return true;
}

bool UUnrealCanvasBoardGraphSchema::CreateAutomaticConversionNodeAndConnections(UEdGraphPin* A, UEdGraphPin* B) const
{
	// No FScopedTransaction and no BeginStructureEdit here, and their absence is deliberate rather than
	// forgotten: UEdGraphSchema::TryCreateConnection dispatches to this from inside the frame our own
	// override already opened. A second BeginStructureEdit would Modify() the graph twice for one drop.
	if (!A || !B || A->Direction == B->Direction)
	{
		return false;
	}

	UEdGraphPin* Output = (A->Direction == EGPD_Output) ? A : B;
	UEdGraphPin* Input = (Output == A) ? B : A;

	const FSpliceEnds Ends = ResolveSpliceEnds(*Output, *Input);
	if (!Ends.IsValid())
	{
		return false;
	}

	UUnrealCanvasBoardGraph& Graph = *Ends.Graph;
	FUnrealCanvasBoardDoc& Doc = *Graph.GetDocument();
	const FUnrealCanvasNodeKindManifest& Manifest = FUnrealCanvasManifestCache::Get().GetManifest();

	const FIntPoint FeederPos = SpliceFeederPosition(*Output->GetOwningNode(), *Input->GetOwningNode());

	const UnrealCanvasBundlePorts::FScalarDropPlan Plan = UnrealCanvasBundlePorts::PlanScalarDrop(
		Doc, Manifest, Ends.Source, Ends.Target, Output->PinType.PinCategory, FeederPos.X, FeederPos.Y);

	if (!Plan.IsValid())
	{
		// CanCreateConnection said yes and the plan now says no: the document moved under the drag.
		// Nothing has been written, so refusing is clean.
		return false;
	}

	UUnrealCanvasBoardGraphNode* Feeder = nullptr;
	UEdGraphPin* MemberPin = nullptr;

	if (Plan.Action == UnrealCanvasBundlePorts::EDropAction::Create)
	{
		// Document first, then the graph -- the order FUnrealCanvasSchemaAction_NewNode establishes, because
		// CreateNodeFromJson takes the document's own JSON object as the node's view of itself.
		if (!UnrealCanvasBoardEdits::InsertNode(Doc, Plan.FeederNodeJson, INDEX_NONE))
		{
			return false;
		}

		Feeder = Graph.CreateNodeFromJson(Plan.FeederNodeJson, Manifest);
		if (!Feeder)
		{
			int32 Unused = INDEX_NONE;
			UnrealCanvasBoardEdits::RemoveNode(Doc, Plan.FeederNodeId, Unused);
			return false;
		}

		// Or PostEditUndo never fires on this node, and an undo would take it off the graph while leaving
		// it in the document.
		Feeder->Modify();

		MemberPin = Feeder->FindPinByUnrealCanvasId(Plan.MemberPinId);
		UEdGraphPin* FeederOut = Feeder->FindPinByUnrealCanvasId(Plan.FeederOutPinId);
		if (!MemberPin || !FeederOut)
		{
			// Unreachable short of the plan disagreeing with the node it just minted -- and rolled back
			// rather than trusted, because what it would otherwise leave behind is an unwired feeder in the
			// middle of the canvas that the user has to notice and delete, in both UIs.
			Graph.RemoveNode(Feeder);
			int32 Unused = INDEX_NONE;
			UnrealCanvasBoardEdits::RemoveNode(Doc, Plan.FeederNodeId, Unused);
			return false;
		}

		FeederOut->MakeLinkTo(Input);
	}
	else
	{
		Feeder = FindNodeByUnrealCanvasId(Graph, Plan.FeederNodeId);
		if (!Feeder)
		{
			return false;
		}

		// Before the pins grow: PinsSnapshot is captured by Modify(), so a pin appended first would be
		// inside the value an undo restores and the undo would keep it.
		Feeder->Modify();

		const FUnrealCanvasNodeKind* FeederKind = Manifest.FindKind(Feeder->GetUnrealCanvasKind());
		for (const TSharedPtr<FJsonObject>& PinJson : Plan.AppendPins)
		{
			// A null return is not fatal by itself: the second entry, when the plan has one, is the trailing
			// spare the family keeps for the next drag, and losing it costs a convenience rather than this
			// connection. The pin that has to exist is checked immediately below, by name.
			Feeder->AddPinFromJson(PinJson, FeederKind);
		}

		MemberPin = Feeder->FindPinByUnrealCanvasId(Plan.MemberPinId);
		if (!MemberPin)
		{
			// The plan named a member the feeder does not have. Nothing is wired yet, so stopping leaves the
			// feeder as it was apart from a spare pin the next drop will fill.
			return false;
		}
	}

	Output->MakeLinkTo(MemberPin);

	// The member edge, which the caller's own CommitPinLinks({A, B}) cannot see: it lands on a pin of a
	// third node that was not part of the gesture it was handed. The receptacle goes in too -- duplicates
	// are skipped, and it makes this override correct on its own rather than only inside this one caller.
	Graph.CommitPinLinks({ MemberPin, Input });

	// A new node needs a widget, and only a graph-changed notification gets it one; wires alone would
	// redraw without this. Safe here despite running mid-gesture: SGraphPanel::OnGraphChanged only raises
	// bVisualUpdatePending and defers the rebuild to its next Update, so the pins the caller is still
	// holding stay valid through the rest of TryCreateConnection.
	Graph.NotifyGraphChanged();
	return true;
}

void UUnrealCanvasBoardGraphSchema::BreakNodeLinks(UEdGraphNode& TargetNode) const
{
	// Opened BEFORE BeginStructureEdit, and the ordering is load-bearing: BeginStructureEdit's Modify()
	// is what puts the graph -- and with it the edge tape PostEditUndo restores from -- into the undo
	// record, and a Modify() outside the transaction records nothing. With it after, an undo brought the
	// wires back on screen (UEdGraphPin::BreakLinkTo Modifies the pins, and Super runs inside the
	// transaction) while the document kept the break and nothing scheduled a save: the file and the
	// screen disagreed until the next reload, which then won.
	const FScopedTransaction Transaction(LOCTEXT("BreakNodeLinks", "Break Node Links"));

	UUnrealCanvasBoardGraph* Graph = FindUnrealCanvasGraph(&TargetNode);
	if (!Graph || !Graph->BeginStructureEdit())
	{
		// Not a Unreal Canvas graph, or a canvas that cannot be written. Delegating anyway would break wires on
		// screen that the file still holds, and they would all come back on the next open. The refusal
		// leaves the transaction above empty, and an empty one is discarded (FTransaction::IsTransient),
		// so it costs the user no phantom Ctrl+Z.
		return;
	}

	TArray<UEdGraphPin*> Affected;
	for (UEdGraphPin* Pin : TargetNode.Pins)
	{
		CollectAffectedInputs(Pin, Affected);
	}

	Super::BreakNodeLinks(TargetNode);

	Graph->CommitPinLinks(Affected);
	Graph->EndStructureEdit();
}

void UUnrealCanvasBoardGraphSchema::BreakPinLinks(UEdGraphPin& TargetPin, bool bSendsNodeNotifcation) const
{
	// Before BeginStructureEdit -- see BreakNodeLinks. This is the path Alt+LeftClick on a pin takes
	// (SGraphPin::OnPinMouseDown), which brings no transaction of its own, so this one is the gesture's.
	const FScopedTransaction Transaction(LOCTEXT("BreakPinLinks", "Break Pin Links"));

	UUnrealCanvasBoardGraph* Graph = FindUnrealCanvasGraph(&TargetPin);
	if (!Graph || !Graph->BeginStructureEdit())
	{
		return;
	}

	TArray<UEdGraphPin*> Affected;
	CollectAffectedInputs(&TargetPin, Affected);

	Super::BreakPinLinks(TargetPin, bSendsNodeNotifcation);

	Graph->CommitPinLinks(Affected);
	Graph->EndStructureEdit();
}

void UUnrealCanvasBoardGraphSchema::BreakSinglePinLink(UEdGraphPin* SourcePin, UEdGraphPin* TargetPin) const
{
	// Before BeginStructureEdit -- see BreakNodeLinks.
	const FScopedTransaction Transaction(LOCTEXT("BreakSinglePinLink", "Break Pin Link"));

	UUnrealCanvasBoardGraph* Graph = FindUnrealCanvasGraph(SourcePin);
	if (!Graph || !Graph->BeginStructureEdit())
	{
		return;
	}

	Super::BreakSinglePinLink(SourcePin, TargetPin);

	// No pre-collection needed: this names both ends up front, and only one of them is an input.
	Graph->CommitPinLinks({ SourcePin, TargetPin });
	Graph->EndStructureEdit();
}

void UUnrealCanvasBoardGraphSchema::GetGraphContextActions(FGraphContextMenuBuilder& ContextMenuBuilder) const
{
	const UUnrealCanvasBoardGraph* Graph = Cast<UUnrealCanvasBoardGraph>(ContextMenuBuilder.CurrentGraph);
	if (!Graph || !Graph->CanEdit())
	{
		// A read-only canvas (case-collision, see FUnrealCanvasBoardDoc::CanSave) offers nothing to create.
		// Offering entries that would then refuse to place is worse than an empty menu.
		return;
	}

	const FUnrealCanvasNodeKindManifest& Manifest = FUnrealCanvasManifestCache::Get().GetManifest();

	// Manifest category order, reproduced through Grouping: FGraphActionNode sorts higher groupings
	// first, and a category node inherits the grouping of the first action filed under it. Same-grouping
	// siblings then sort alphabetically, which is the right answer for the kinds INSIDE a category and
	// the wrong one for the categories themselves -- hence the mapping rather than leaving it at 0.
	const TArray<FName>& Categories = Manifest.GetCategories();
	TMap<FName, int32> GroupingByCategory;
	GroupingByCategory.Reserve(Categories.Num());
	for (int32 Index = 0; Index < Categories.Num(); ++Index)
	{
		GroupingByCategory.Add(Categories[Index], Categories.Num() - Index);
	}

	for (const FUnrealCanvasNodeKind& Kind : Manifest.GetKinds())
	{
		if (!UnrealCanvasNodeMint::IsCreatable(Kind))
		{
			continue;
		}

		if (Kind.HasTrait(UnrealCanvasKindTraits::HasChildCanvas))
		{
			// Withheld, and this is a known gap rather than a rule. A container node is a POINTER; minting
			// one mints only the pointer, and the canvas it names has to be created before the node is any
			// use (UnrealCanvasNodeMint::FMintedNode::ChildCanvasIds). Creating it needs a document write this
			// path has no route to, so offering the kind would place a node that opens onto nothing -- in
			// both UIs. Lifting this and lifting UnrealCanvasNodeMint::Reminted's container refusal are the same
			// piece of work: a "create a child canvas" capability in the command layer, which has a
			// container. Until then the web UI creates containers and this editor enters and edits them.
			continue;
		}

		if (ContextMenuBuilder.FromPin && !KindAcceptsWireFrom(Manifest, Kind, *ContextMenuBuilder.FromPin))
		{
			continue;
		}

		const int32* Grouping = GroupingByCategory.Find(Kind.Category);

		TSharedPtr<FUnrealCanvasSchemaAction_NewNode> Action = MakeShared<FUnrealCanvasSchemaAction_NewNode>(
			Kind.Kind,
			FText::FromName(Kind.Category),
			FText::FromString(Kind.Label),
			FText::Format(LOCTEXT("NewNodeTooltipFmt", "Add a {0} node."), FText::FromString(Kind.Label)),
			// The kind name is searchable as well as the label, so `imageGenerator` finds "Image
			// Generation" -- the id is what appears in the JSON, in logs and in the MCP surface, so it is
			// what someone who has seen this product's internals will type.
			FText::FromName(Kind.Kind));

		// A kind whose category the manifest's own list does not name still gets an entry; it just sorts
		// after every named category instead of being dropped.
		Action->Grouping = Grouping ? *Grouping : 0;

		ContextMenuBuilder.AddAction(Action);
	}
}

void UUnrealCanvasBoardGraphSchema::GetContextMenuActions(UToolMenu* Menu, UGraphNodeContextMenuContext* Context) const
{
	Super::GetContextMenuActions(Menu, Context);

	if (!Menu || !Context || !Context->Node || Context->Pin)
	{
		return;
	}

	// First section, so the two view commands sit above the engine's node entries. Looking at a result
	// is what a Unreal Canvas node is for; Break Links and Comment are the housekeeping under it.
	FToolMenuSection& Section = Menu->AddSection(
		TEXT("UnrealCanvasNodeView"), LOCTEXT("UnrealCanvasNodeViewHeader", "Unreal Canvas"), FToolMenuInsert(NAME_None, EToolMenuInsertType::First));

	// The command objects themselves. `FToolMenuSection::AddMenuEntry` resolves them against the command
	// list `SGraphEditorImpl` put in the menu context -- which is the one the graph view registered via
	// `.AdditionalCommands` -- so these entries carry their own shortcut text, their own enabling, and
	// no second copy of what they do.
	Section.AddMenuEntry(FUnrealCanvasGraphCommands::Get().ToggleMaximize);
	Section.AddMenuEntry(FUnrealCanvasGraphCommands::Get().CompareSelection);

	// Rename lives here rather than with the engine's node entries because the base UEdGraphSchema does
	// not offer one at all -- only the Blueprint schema does, and this graph is not one. Its mapping in
	// SUnrealCanvasGraphView greys it on a read-only canvas and on a multi-selection, so the entry says what
	// is possible rather than firing into nothing.
	Section.AddMenuEntry(FGenericCommands::Get().Rename);
}

void UUnrealCanvasBoardGraphSchema::GetGraphDisplayInformation(const UEdGraph& Graph, FGraphDisplayInfo& DisplayInfo) const
{
	Super::GetGraphDisplayInformation(Graph, DisplayInfo);

	if (const UUnrealCanvasBoardGraph* UnrealCanvasGraph = Cast<UUnrealCanvasBoardGraph>(&Graph))
	{
		if (const TSharedPtr<FUnrealCanvasBoardDoc> Doc = UnrealCanvasGraph->GetDocument())
		{
			DisplayInfo.DisplayName = FText::FromString(Doc->GetContainer().GetDisplayName());
			DisplayInfo.PlainName = DisplayInfo.DisplayName;
		}
	}
}

#undef LOCTEXT_NAMESPACE
