// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasBoardGraphNode.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "UnrealCanvasBoardDoc.h"
#include "UnrealCanvasBoardEdits.h"
#include "UnrealCanvasBoardGraph.h"
#include "UnrealCanvasBoardSaveQueue.h"
#include "UnrealCanvasChildCanvas.h"
#include "UnrealCanvasNodeKindManifest.h"
#include "UnrealCanvasNodeMint.h"
#include "UnrealCanvasPinControlSpec.h"
#include "UnrealCanvasRunStateStore.h"
#include "UnrealCanvasSchemaPins.h"
#include "UnrealCanvasServiceRegistry.h"
#include "ScopedTransaction.h"

#define LOCTEXT_NAMESPACE "UnrealCanvasBoardGraphNode"

void UUnrealCanvasBoardGraphNode::InitFromJson(const TSharedPtr<FJsonObject>& InNodeJson, const FUnrealCanvasNodeKind* KindDef)
{
	check(InNodeJson.IsValid());

	NodeJson = InNodeJson;

	NodeJson->TryGetStringField(TEXT("id"), UnrealCanvasNodeId);

	FString KindString;
	NodeJson->TryGetStringField(TEXT("kind"), KindString);
	UnrealCanvasKind = FName(*KindString);

	bUnknownKind = (KindDef == nullptr);

	// The KIND's claim, unlike ChildCanvasId below, and the difference is load-bearing: this gates
	// CanDuplicateNode, which has to agree with what UnrealCanvasNodeMint::Reminted refuses -- and Reminted
	// asks the kind, because only the kind can say a copy would need a canvas tree copied with it.
	bContainerKind = KindDef && KindDef->HasTrait(UnrealCanvasKindTraits::HasChildCanvas);

	DocumentRunState = FUnrealCanvasNodeRunState::FromNodeJson(NodeJson);

	// The zero point for undo. Taken here rather than lazily on first edit because the first Modify()
	// captures whatever this field holds at that moment, so it has to already be true.
	ParamsSnapshot = UnrealCanvasBoardEdits::SerializeNodeParams(NodeJson);

	// The same zero point for the pin surface, which grows: a bundle receptacle absorbing a reference
	// mints a member pin (UnrealCanvasBundlePorts::GrowMember), and that is a document edit an undo has to be
	// able to take back. Note this is captured before the pins are BUILT below, which is deliberate and
	// harmless -- it is a serialisation of the document's array, not of anything this node constructs.
	PinsSnapshot = UnrealCanvasBoardEdits::SerializeNodePins(NodeJson);

	// Asked of the document, not of the kind: any node that grows a child canvas becomes a container
	// here with no change, which is the same rule the tooltip and the double-click gesture already use.
	ChildCanvasId = UnrealCanvasChildCanvas::ResolveLiveId(NodeJson);

	// Raw, and the fallback kept separate. Resolving the two together here would make an unnamed node
	// indistinguishable from one named after its kind, and the first undo of a rename would write the
	// fallback into the document as if the user had typed it.
	NodeName.Reset();
	NodeJson->TryGetStringField(TEXT("name"), NodeName);
	TitleFallback = (KindDef && !KindDef->Label.IsEmpty())
		? FText::FromString(KindDef->Label)
		: FText::FromName(UnrealCanvasKind);

	if (KindDef && KindDef->bHasHeaderColor)
	{
		TitleColor = KindDef->HeaderColor;
		bHasTitleColor = true;
	}

	// Unreal Canvas positions are floats; NodePosX/Y are ints. Rounding here is safe because the write-back
	// path only touches the JSON when the rounded value actually differs from what is stored -- a
	// node the user never dragged must not acquire a diff just from having been opened.
	const TSharedPtr<FJsonObject>* Position = nullptr;
	if (NodeJson->TryGetObjectField(TEXT("position"), Position) && Position)
	{
		double X = 0.0;
		double Y = 0.0;
		(*Position)->TryGetNumberField(TEXT("x"), X);
		(*Position)->TryGetNumberField(TEXT("y"), Y);
		NodePosX = FMath::RoundToInt(X);
		NodePosY = FMath::RoundToInt(Y);
	}

	double Width = 0.0;
	double Height = 0.0;
	if (NodeJson->TryGetNumberField(TEXT("width"), Width) && Width > 0.0)
	{
		NodeWidth = FMath::RoundToInt(Width);
	}
	if (NodeJson->TryGetNumberField(TEXT("height"), Height) && Height > 0.0)
	{
		NodeHeight = FMath::RoundToInt(Height);
	}

	NodeComment.Reset();

	// ── Pins ─────────────────────────────────────────────────────────────────
	const TArray<TSharedPtr<FJsonValue>>* PinArray = nullptr;
	if (!NodeJson->TryGetArrayField(TEXT("pins"), PinArray) || !PinArray)
	{
		return;
	}

	PinsByUnrealCanvasId.Reserve(PinArray->Num());

	for (const TSharedPtr<FJsonValue>& Value : *PinArray)
	{
		const TSharedPtr<FJsonObject>* PinObject = nullptr;
		if (!Value.IsValid() || !Value->TryGetObject(PinObject) || !PinObject)
		{
			continue;
		}

		CreatePinFromJson(*PinObject, KindDef);
	}
}

UEdGraphPin* UUnrealCanvasBoardGraphNode::CreatePinFromJson(
	const TSharedPtr<FJsonObject>& PinObject, const FUnrealCanvasNodeKind* KindDef)
{
	if (!PinObject.IsValid())
	{
		return nullptr;
	}

	FString PinId;
	if (!PinObject->TryGetStringField(TEXT("id"), PinId) || PinId.IsEmpty())
	{
		// A pin with no id cannot be an edge endpoint, so it cannot be wired and would only
		// mislead. Skipping it is more honest than drawing a pin nothing can connect to.
		return nullptr;
	}

	FString Direction;
	PinObject->TryGetStringField(TEXT("direction"), Direction);
	const EEdGraphPinDirection PinDirection = (Direction == TEXT("output")) ? EGPD_Output : EGPD_Input;

	FString DataType;
	PinObject->TryGetStringField(TEXT("dataType"), DataType);

	FString Label;
	PinObject->TryGetStringField(TEXT("name"), Label);

	// PinName is the Unreal Canvas pin id, not the label: two ports on one node routinely share a
	// display name ("Image 1" on both a bundle slot and its legacy twin), and EdGraph's own
	// name-based pin lookups would then pick the wrong one.
	FEdGraphPinType PinType;
	PinType.PinCategory = FName(*DataType);

	// Bundle-ness has two sources and the document is the stronger one. A pin the document marks
	// `bundle` IS a collection whatever any table says -- that flag is what the web UI itself
	// reads (`Pin.bundle`, src/types/graph.ts), and it is how a node grown at runtime from a
	// service schema records a variadic port that no node-kind declares. The manifest covers the
	// other half: a port DECLARED on the kind, which older documents leave unflagged.
	//
	// Pins a bundle port MINTS ("Image 1", "Image 2") correctly stay scalar under both rules:
	// each one carries a single element, and it is the port they belong to that is the
	// collection. The manifest is matched on the port name for that reason -- a minted slot's
	// label is not the port's.
	bool bBundlePin = false;
	PinObject->TryGetBoolField(TEXT("bundle"), bBundlePin);

	if (!bBundlePin && KindDef && !Label.IsEmpty())
	{
		const FUnrealCanvasManifestPin* ManifestPin = KindDef->Pins.FindByPredicate(
			[&Label](const FUnrealCanvasManifestPin& Candidate) { return Candidate.Name == Label; });

		bBundlePin = ManifestPin && ManifestPin->bBundle;
	}

	if (bBundlePin)
	{
		PinType.ContainerType = EPinContainerType::Array;
	}

	const FName PinName(*PinId);
	if (PinsByUnrealCanvasId.Contains(PinName))
	{
		// FName is case-insensitive and Unreal Canvas pin ids are lowercase GUIDs or kebab literals, so
		// this should be unreachable from a document. If it ever fires, the second pin is unreachable
		// by edges and the canvas is subtly broken -- say so rather than silently overwriting.
		//
		// Checked BEFORE CreatePin, unlike the version this was extracted from: a grown member pin
		// arrives here one at a time, and creating the pin and then refusing to index it would leave a
		// pin on the node that no edge could ever resolve to.
		UE_LOGF(LogTemp, Warning,
			"[UnrealCanvasGraph] Node %ls has duplicate pin id '%ls'; the later pin will not resolve edges.",
			*UnrealCanvasNodeId, *PinId);
		return nullptr;
	}

	UEdGraphPin* Pin = CreatePin(PinDirection, PinType, PinName);

	if (!Label.IsEmpty())
	{
		Pin->PinFriendlyName = FText::FromString(Label);
	}

	bool bHidden = false;
	PinObject->TryGetBoolField(TEXT("hidden"), bHidden);
	// Hidden pins are created rather than skipped: in Unreal Canvas `hidden` means "not drawn", not
	// "not wired", and an edge into one still has to resolve.
	Pin->bHidden = bHidden;

	PinsByUnrealCanvasId.Add(PinName, FEdGraphPinReference(Pin));
	return Pin;
}

UEdGraphPin* UUnrealCanvasBoardGraphNode::AddPinFromJson(
	const TSharedPtr<FJsonObject>& PinObject, const FUnrealCanvasNodeKind* KindDef)
{
	UUnrealCanvasBoardGraph* Graph = Cast<UUnrealCanvasBoardGraph>(GetGraph());
	if (!Graph || !Graph->CanEdit() || !NodeJson.IsValid() || !PinObject.IsValid())
	{
		return nullptr;
	}

	UEdGraphPin* Pin = CreatePinFromJson(PinObject, KindDef);
	if (!Pin)
	{
		return nullptr;
	}

	// ONE write, through the document, even though this node holds the object being written. The
	// document's `nodes` array holds this very JSON object -- that is the round-trip contract -- so
	// appending here and appending there would append the pin twice. Going through the document is the
	// half that also marks it dirty.
	UnrealCanvasBoardEdits::AppendNodePin(*Graph->GetDocument(), UnrealCanvasNodeId, PinObject);
	PinsSnapshot = UnrealCanvasBoardEdits::SerializeNodePins(NodeJson);
	return Pin;
}

void UUnrealCanvasBoardGraphNode::RebuildPinIndex()
{
	PinsByUnrealCanvasId.Reset();
	for (UEdGraphPin* Pin : Pins)
	{
		if (Pin)
		{
			PinsByUnrealCanvasId.Add(Pin->PinName, FEdGraphPinReference(Pin));
		}
	}
}

int32 UUnrealCanvasBoardGraphNode::ReconcileSchemaPins()
{
	UUnrealCanvasBoardGraph* Graph = Cast<UUnrealCanvasBoardGraph>(GetGraph());
	if (!Graph || !Graph->CanEdit() || !NodeJson.IsValid())
	{
		return 0;
	}

	const FUnrealCanvasPinControlContext Context = FUnrealCanvasPinControlContext::FromCaches();
	if (!Context.IsValid())
	{
		return 0;
	}

	const FUnrealCanvasNodeKind* KindDef = Context.Manifest->FindKind(UnrealCanvasKind);

	// A kind with no picker has no schema to reconcile against -- `llm` and every static kind land here,
	// and guessing a model param key for them would reconcile a node against a schema it never dispatches
	// to. The same gate UnrealCanvasRunRequest uses, and for the same reason.
	if (!KindDef || KindDef->ServiceCategory.IsNone() || KindDef->ModelParamKey.IsEmpty())
	{
		return 0;
	}

	FString ModelId;
	if (const TSharedPtr<FJsonObject> Params = GetParams())
	{
		Params->TryGetStringField(KindDef->ModelParamKey, ModelId);
	}
	if (ModelId.IsEmpty() && KindDef->DefaultParams.IsValid())
	{
		// The kind's own default, exactly as the run request resolves it: a node that has never had its
		// model touched still runs against a schema, so it still has pins to reconcile against.
		KindDef->DefaultParams->TryGetStringField(KindDef->ModelParamKey, ModelId);
	}
	if (ModelId.IsEmpty())
	{
		return 0;
	}

	// Null when the id does not resolve, which PlanForSchema answers with an EMPTY plan rather than
	// "remove everything" -- a registry that has not landed, or a retired id, is not evidence that the
	// node's pins are wrong. See its header.
	const FUnrealCanvasServiceSchema* Schema = Context.Registry->FindService(ModelId);

	TSet<FString> ConnectedPinIds;
	for (const UEdGraphPin* Pin : Pins)
	{
		if (Pin && Pin->Direction == EGPD_Input && Pin->LinkedTo.Num() > 0)
		{
			ConnectedPinIds.Add(Pin->PinName.ToString());
		}
	}

	const UnrealCanvasSchemaPins::FPlan Plan = UnrealCanvasSchemaPins::PlanForSchema(NodeJson, Schema, ConnectedPinIds);

	if (Plan.StrandedIds.Num() > 0)
	{
		// Reported, never acted on. The run request names these again at dispatch time
		// (FUnrealCanvasRunRequest::UnmappedPins), which is the surface the user actually reads; this line is for
		// whoever is looking at a log wondering why a pin outlived its model.
		UE_LOGF(LogTemp, Log,
			"[UnrealCanvasGraph] Node %ls kept %d wired pin(s) that '%ls' does not declare: %ls",
			*UnrealCanvasNodeId, Plan.StrandedIds.Num(), *ModelId, *FString::Join(Plan.StrandedIds, TEXT(", ")));
	}

	if (Plan.IsEmpty())
	{
		return 0;
	}

	int32 Changed = 0;

	for (const FString& PinId : Plan.RemoveIds)
	{
		UEdGraphPin* Pin = FindPinByUnrealCanvasId(PinId);
		if (!Pin)
		{
			// The document can carry a pin the EdGraph never built -- an entry with no usable id is skipped
			// at load (CreatePinFromJson) -- so the document half runs regardless of whether there is a
			// widget-side pin to take with it.
			Changed += UnrealCanvasBoardEdits::RemoveNodePin(*Graph->GetDocument(), UnrealCanvasNodeId, PinId) ? 1 : 0;
			continue;
		}

		// Unwired by construction (a wired pin is reported stranded, not removed), so this breaks nothing.
		// Belt and braces anyway: RemovePin leaves any surviving link pointing at freed memory, and the one
		// place that could ever change is the plan, which is a file away.
		Pin->BreakAllPinLinks();
		RemovePin(Pin);
		PinsByUnrealCanvasId.Remove(FName(*PinId));
		UnrealCanvasBoardEdits::RemoveNodePin(*Graph->GetDocument(), UnrealCanvasNodeId, PinId);
		++Changed;
	}

	for (const FUnrealCanvasManifestPin& Add : Plan.Adds)
	{
		// Minted through the same function the node factory uses, so a pin that arrives on a model change
		// is byte-for-byte the shape a pin that arrived at creation is -- which is the whole reason MintPin
		// is public.
		if (AddPinFromJson(UnrealCanvasNodeMint::MintPin(Add), KindDef))
		{
			++Changed;
		}
	}

	if (Changed > 0)
	{
		PinsSnapshot = UnrealCanvasBoardEdits::SerializeNodePins(NodeJson);
	}

	return Changed;
}

UEdGraphPin* UUnrealCanvasBoardGraphNode::FindPinByUnrealCanvasId(const FString& PinId) const
{
	if (const FEdGraphPinReference* Found = PinsByUnrealCanvasId.Find(FName(*PinId)))
	{
		return Found->Get();
	}
	return nullptr;
}

FString UUnrealCanvasBoardGraphNode::GetCanvasId() const
{
	const UUnrealCanvasBoardGraph* Graph = Cast<UUnrealCanvasBoardGraph>(GetGraph());
	const TSharedPtr<FUnrealCanvasBoardDoc> Doc = Graph ? Graph->GetDocument() : nullptr;
	return Doc.IsValid() ? Doc->GetContainer().GetCanvasId() : FString();
}

bool UUnrealCanvasBoardGraphNode::CommitPositionToDocument()
{
	UUnrealCanvasBoardGraph* Graph = Cast<UUnrealCanvasBoardGraph>(GetGraph());
	if (!Graph || !Graph->IsLive())
	{
		// A node still referenced by the undo buffer after the view navigated away. Its JSON pointer is
		// very likely still valid -- documents are cached -- so writing would succeed, and that is
		// exactly the problem: it would move a node on a canvas nobody is looking at, and the rebuilt
		// graph that IS on screen would not know. See UUnrealCanvasBoardGraph::IsLive.
		return false;
	}

	const TSharedPtr<FUnrealCanvasBoardDoc> Doc = Graph->GetDocument();
	if (!Doc.IsValid() || !Doc->CanSave())
	{
		return false;
	}

	if (!UnrealCanvasBoardEdits::SetNodePosition(*Doc, UnrealCanvasNodeId, NodePosX, NodePosY))
	{
		return false;
	}

	FUnrealCanvasBoardSaveQueue::Get().Schedule(Doc.ToSharedRef());
	return true;
}

void UUnrealCanvasBoardGraphNode::ResizeNode(const FVector2f& NewSize)
{
	const int32 NewWidth = FMath::RoundToInt(NewSize.X);
	const int32 NewHeight = FMath::RoundToInt(NewSize.Y);
	if (NewWidth == NodeWidth && NewHeight == NodeHeight)
	{
		// Refused rather than rewritten, because the engine calls this on mouse-up whether or not the
		// gesture moved anything: a click on a node's border would otherwise Modify() the node and put an
		// undo step in the buffer that undoes nothing the user did.
		return;
	}

	// This is what makes the first snap step of a resize undoable. SGraphNodeResizable applies that step
	// and only afterwards opens its transaction, so the pre-drag size has to be captured by the thing
	// being changed rather than by the caller. SUnrealCanvasNode opens the transaction at mouse-DOWN so that
	// there is one for this to land in.
	Modify();

	NodeWidth = NewWidth;
	NodeHeight = NewHeight;
}

bool UUnrealCanvasBoardGraphNode::CommitSizeToDocument()
{
	UUnrealCanvasBoardGraph* Graph = Cast<UUnrealCanvasBoardGraph>(GetGraph());
	if (!Graph || !Graph->IsLive())
	{
		// See CommitPositionToDocument: a node the undo buffer still holds after the view navigated away
		// would otherwise resize a node on a canvas nobody is looking at.
		return false;
	}

	const TSharedPtr<FUnrealCanvasBoardDoc> Doc = Graph->GetDocument();
	if (!Doc.IsValid() || !Doc->CanSave())
	{
		return false;
	}

	if (!UnrealCanvasBoardEdits::SetNodeSize(*Doc, UnrealCanvasNodeId, NodeWidth, NodeHeight))
	{
		return false;
	}

	FUnrealCanvasBoardSaveQueue::Get().Schedule(Doc.ToSharedRef());
	return true;
}

bool UUnrealCanvasBoardGraphNode::CommitNameToDocument()
{
	UUnrealCanvasBoardGraph* Graph = Cast<UUnrealCanvasBoardGraph>(GetGraph());
	if (!Graph || !Graph->IsLive())
	{
		return false;
	}

	const TSharedPtr<FUnrealCanvasBoardDoc> Doc = Graph->GetDocument();
	if (!Doc.IsValid() || !Doc->CanSave())
	{
		return false;
	}

	if (!UnrealCanvasBoardEdits::SetNodeName(*Doc, UnrealCanvasNodeId, NodeName))
	{
		return false;
	}

	FUnrealCanvasBoardSaveQueue::Get().Schedule(Doc.ToSharedRef());
	return true;
}

bool UUnrealCanvasBoardGraphNode::SetNameInDocument(const FString& NewName)
{
	// Trimmed and refused empty, matching NodeFloatingLabel.tsx exactly: `const next = draft.trim(); if
	// (next && next !== name)`. Both halves matter -- a name of three spaces would draw as a blank title
	// bar the user cannot see to fix, and an empty commit is how someone backs out of an edit box.
	const FString Trimmed = NewName.TrimStartAndEnd();
	if (Trimmed.IsEmpty() || Trimmed.Equals(NodeName, ESearchCase::CaseSensitive))
	{
		return false;
	}

	UUnrealCanvasBoardGraph* Graph = Cast<UUnrealCanvasBoardGraph>(GetGraph());
	if (!Graph || !Graph->IsLive())
	{
		return false;
	}

	const TSharedPtr<FUnrealCanvasBoardDoc> Doc = Graph->GetDocument();
	if (!Doc.IsValid() || !Doc->CanSave())
	{
		return false;
	}

	// Same shape as SetParamInDocument: opened before the write so Modify() captures the OLD NodeName,
	// cancelled if the document turns out not to change, so a committed no-op edit leaves nothing in the
	// undo stack for the user to press Ctrl+Z through.
	FScopedTransaction Transaction(LOCTEXT("RenameNodeTransaction", "Rename Node"));
	Modify();

	const FString Previous = NodeName;
	NodeName = Trimmed;

	if (!CommitNameToDocument())
	{
		// Unreachable in practice -- the three refusals were all checked above and the name differs, so
		// SetNodeName cannot no-op. Put the field back anyway rather than leave the node claiming a name
		// the document does not hold: a cancelled transaction restores the UPROPERTY, but only once the
		// user actually undoes past it.
		NodeName = Previous;
		Transaction.Cancel();
		return false;
	}

	return true;
}

TSharedPtr<FJsonObject> UUnrealCanvasBoardGraphNode::GetParams() const
{
	const TSharedPtr<FJsonObject>* Params = nullptr;
	if (NodeJson.IsValid() && NodeJson->TryGetObjectField(TEXT("params"), Params) && Params)
	{
		return *Params;
	}
	return nullptr;
}

bool UUnrealCanvasBoardGraphNode::SetParamInDocument(
	const FString& Key, const TSharedPtr<FJsonValue>& Value, const FText& TransactionLabel)
{
	UUnrealCanvasBoardGraph* Graph = Cast<UUnrealCanvasBoardGraph>(GetGraph());
	if (!Graph || !Graph->IsLive())
	{
		return false;
	}

	const TSharedPtr<FUnrealCanvasBoardDoc> Doc = Graph->GetDocument();
	if (!Doc.IsValid() || !Doc->CanSave())
	{
		return false;
	}

	// Opened before the equality test rather than after, so Modify() captures the params as they were.
	// A no-op edit cancels it, which costs nothing and keeps a rejected write out of the undo stack --
	// an empty transaction the user has to press Ctrl+Z through twice is a bug they would report.
	FScopedTransaction Transaction(TransactionLabel);
	Modify();

	if (!UnrealCanvasBoardEdits::SetNodeParam(*Doc, UnrealCanvasNodeId, Key, Value))
	{
		Transaction.Cancel();
		return false;
	}

	ParamsSnapshot = UnrealCanvasBoardEdits::SerializeNodeParams(NodeJson);

	// Inside the same transaction, deliberately: choosing a model and re-deriving the pins that choice
	// implies is ONE thing the user did, so it has to be one Ctrl+Z. This is also the single commit path
	// for every param write from every surface -- details panel, face tile, pin control -- which is why
	// the reconcile hangs here rather than off the widget that happened to host the dropdown.
	if (ReconcileSchemaPins() > 0)
	{
		Graph->NotifyGraphChanged();
	}

	FUnrealCanvasBoardSaveQueue::Get().Schedule(Doc.ToSharedRef());
	return true;
}

bool UUnrealCanvasBoardGraphNode::RestoreParamsFromSnapshot()
{
	UUnrealCanvasBoardGraph* Graph = Cast<UUnrealCanvasBoardGraph>(GetGraph());
	if (!Graph || !Graph->IsLive())
	{
		return false;
	}

	const TSharedPtr<FUnrealCanvasBoardDoc> Doc = Graph->GetDocument();
	if (!Doc.IsValid() || !Doc->CanSave())
	{
		return false;
	}

	if (!UnrealCanvasBoardEdits::ReplaceNodeParams(*Doc, UnrealCanvasNodeId, UnrealCanvasBoardEdits::ParseParams(ParamsSnapshot)))
	{
		return false;
	}

	FUnrealCanvasBoardSaveQueue::Get().Schedule(Doc.ToSharedRef());
	return true;
}

bool UUnrealCanvasBoardGraphNode::RestorePinsFromSnapshot()
{
	UUnrealCanvasBoardGraph* Graph = Cast<UUnrealCanvasBoardGraph>(GetGraph());
	if (!Graph || !Graph->IsLive())
	{
		return false;
	}

	const TSharedPtr<FUnrealCanvasBoardDoc> Doc = Graph->GetDocument();
	if (!Doc.IsValid() || !Doc->CanSave())
	{
		return false;
	}

	if (!UnrealCanvasBoardEdits::ReplaceNodePins(*Doc, UnrealCanvasNodeId, PinsSnapshot))
	{
		return false;
	}

	FUnrealCanvasBoardSaveQueue::Get().Schedule(Doc.ToSharedRef());
	return true;
}

bool UUnrealCanvasBoardGraphNode::RemoveFromDocument()
{
	UUnrealCanvasBoardGraph* Graph = Cast<UUnrealCanvasBoardGraph>(GetGraph());
	if (!Graph || !Graph->CanEdit())
	{
		return false;
	}

	// The index is recorded even on a failed removal, because INDEX_NONE is what RestoreToDocument
	// reads as "clamp to the end", which is the right answer for a node whose original slot is unknown.
	return UnrealCanvasBoardEdits::RemoveNode(*Graph->GetDocument(), UnrealCanvasNodeId, DocumentIndex);
}

bool UUnrealCanvasBoardGraphNode::RestoreToDocument()
{
	UUnrealCanvasBoardGraph* Graph = Cast<UUnrealCanvasBoardGraph>(GetGraph());
	if (!Graph || !Graph->CanEdit())
	{
		return false;
	}

	// NodeJson, not a re-parse of a snapshot. Removing the entry from `nodes` did not destroy it -- this
	// node has held the only other reference the whole time -- so putting that exact pointer back means
	// the node, its widget and its details panel are still looking at the object the document contains.
	// A copy would restore the same values into a different object and quietly split the two.
	return UnrealCanvasBoardEdits::InsertNode(*Graph->GetDocument(), NodeJson, DocumentIndex);
}

void UUnrealCanvasBoardGraphNode::PostEditUndo()
{
	Super::PostEditUndo();

	const UUnrealCanvasBoardGraph* Graph = Cast<UUnrealCanvasBoardGraph>(GetGraph());
	if (Graph && Graph->CanEdit())
	{
		// Presence, not direction. PostEditUndo fires for undo AND redo, and a node cannot tell which it
		// is being asked about -- so it asks the only question with a stable answer: is this node in the
		// graph's node array right now? The transaction system restores every record BEFORE calling
		// PostEditUndo on any of them (FTransaction::Apply), so `Nodes` is already correct here, and it
		// was captured by the graph's own Modify() in BeginStructureEdit.
		//
		// Undoing a delete therefore re-inserts, redoing it removes again, and an undo of anything else
		// finds the node present, re-inserts nothing (InsertNode no-ops on a node already there) and
		// falls through to the position and param restores below.
		if (Graph->Nodes.Contains(this))
		{
			if (RestoreToDocument())
			{
				FUnrealCanvasBoardSaveQueue::Get().Schedule(Graph->GetDocument().ToSharedRef());
			}
		}
		else if (RemoveFromDocument())
		{
			FUnrealCanvasBoardSaveQueue::Get().Schedule(Graph->GetDocument().ToSharedRef());

			// A node that is out of the document has no position or params to restore, and asking would
			// write them back into a document that no longer contains the node.
			return;
		}
	}

	// The transaction buffer has already put NodePosX/Y back; the document has heard nothing. Note the
	// asymmetry with the drag path: there, the engine's transaction wraps the write and this is called
	// inside it, whereas here the transaction is over and this is a fresh edit that happens to restore
	// an old value. Both end at the same place, which is the point of having one commit function.
	CommitPositionToDocument();

	// And the size, which the buffer restored the same way -- NodeWidth/NodeHeight are UPROPERTYs, so
	// the only thing that has not heard about the undo is the document. No-ops for every undo that was
	// not a resize, which is nearly all of them.
	CommitSizeToDocument();

	// And the name, on the same terms -- NodeName is a UPROPERTY, so the buffer restored it and only the
	// document is behind. This is the one commit that can legitimately CLEAR a key: undoing the first
	// rename of a never-named node restores NodeName to empty, and SetNodeName removes the field rather
	// than writing "", so the document comes back exactly as it was rather than gaining a `"name": ""`.
	CommitNameToDocument();

	// Same story one level less directly: the buffer restored the serialised snapshot, and this puts it
	// back into the JSON the snapshot was taken from. Unconditional on purpose -- an undo of a *move*
	// replays a snapshot identical to what the document already holds, which ReplaceNodeParams answers
	// as "nothing changed" and costs no write.
	RestoreParamsFromSnapshot();

	// And the pin surface, for the edits that change one: a bundle member minted by the splice, and a
	// model change re-deriving the whole conditioning set. The EdGraph half needs no help -- UEdGraphNode
	// serialises its own `Pins` (UEdGraphPin::SerializeAsOwningNode), so the transaction restores the
	// node's pin array either way -- and this is only the document catching up, exactly as with params.
	RestorePinsFromSnapshot();

	// The index, though, is NOT transacted, and a model change can remove pins as well as add them. An
	// undone add leaves a stale entry that harmlessly resolves to null; an undone REMOVE brings a pin back
	// with nothing pointing at it, and every edge and details-panel lookup keyed on its id would then miss
	// a pin the user can see. Rebuilding unconditionally costs one pass over a handful of pins and makes
	// the direction of the undo something this function does not have to know.
	RebuildPinIndex();
}

FUnrealCanvasNodeRunState UUnrealCanvasBoardGraphNode::GetRunState() const
{
	const FString CanvasId = GetCanvasId();
	if (!CanvasId.IsEmpty())
	{
		if (const FUnrealCanvasNodeRunState* Live = FUnrealCanvasRunStateStore::Get().Find(FUnrealCanvasRunKey{ CanvasId, UnrealCanvasNodeId }))
		{
			return *Live;
		}
	}
	return DocumentRunState;
}

bool UUnrealCanvasBoardGraphNode::IsChildRunning() const
{
	return !ChildCanvasId.IsEmpty() && FUnrealCanvasRunStateStore::Get().IsCanvasRunning(ChildCanvasId);
}

bool UUnrealCanvasBoardGraphNode::IsEffectivelyRunning() const
{
	return GetRunState().IsRunning() || IsChildRunning();
}

double UUnrealCanvasBoardGraphNode::GetEffectiveRunStartedAtMs() const
{
	// This node's own run wins when it has one. Only then fall through to the subgraph, so a container
	// that is itself running shows its own elapsed time rather than its oldest child's.
	const FUnrealCanvasNodeRunState State = GetRunState();
	if (State.IsRunning() && State.RunStartedAtMs > 0.0)
	{
		return State.RunStartedAtMs;
	}
	return ChildCanvasId.IsEmpty() ? 0.0 : FUnrealCanvasRunStateStore::Get().GetCanvasRunStartedAtMs(ChildCanvasId);
}

FText UUnrealCanvasBoardGraphNode::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
	return NodeName.IsEmpty() ? TitleFallback : FText::FromString(NodeName);
}

bool UUnrealCanvasBoardGraphNode::GetCanRenameNode() const
{
	const UUnrealCanvasBoardGraph* Graph = Cast<UUnrealCanvasBoardGraph>(GetGraph());
	return Graph && Graph->IsLive() && Graph->CanEdit();
}

FLinearColor UUnrealCanvasBoardGraphNode::GetNodeTitleColor() const
{
	return bHasTitleColor ? TitleColor : Super::GetNodeTitleColor();
}

FText UUnrealCanvasBoardGraphNode::GetTooltipText() const
{
	if (bUnknownKind)
	{
		// Named explicitly: "this editor's manifest is older than this canvas" is a fixable
		// situation, and a node that just looks plain gives the user nothing to act on.
		return FText::Format(
			LOCTEXT("UnknownKindTooltip", "{0}\nKind '{1}' is not in this build's node-kind manifest."),
			GetNodeTitle(ENodeTitleType::FullTitle), FText::FromName(UnrealCanvasKind));
	}

	// Discoverability for the one gesture that is not visible on the node: a container looks like any
	// other node until you double-click it. Resolved at init from the document rather than from the
	// kind, so a node that grows a child canvas advertises it with no change here.
	if (!ChildCanvasId.IsEmpty())
	{
		return FText::Format(
			// "its body" and not just "double-click": the title bar's double-click is the rename gesture
			// now, and a tooltip that sends the user there would look broken on the one kind where the
			// two gestures overlap.
			LOCTEXT("ContainerTooltip", "{0}\nKind: {1}\nId: {2}\n\nDouble-click its body to open its canvas."),
			GetNodeTitle(ENodeTitleType::FullTitle), FText::FromName(UnrealCanvasKind), FText::FromString(UnrealCanvasNodeId));
	}

	return FText::Format(LOCTEXT("NodeTooltip", "{0}\nKind: {1}\nId: {2}"),
		GetNodeTitle(ENodeTitleType::FullTitle), FText::FromName(UnrealCanvasKind), FText::FromString(UnrealCanvasNodeId));
}

#undef LOCTEXT_NAMESPACE
