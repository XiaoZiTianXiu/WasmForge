// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "EdGraph/EdGraphSchema.h"

#include "UnrealCanvasBoardGraphSchema.generated.h"

/**
 * Wiring rules and pin colours for a Unreal Canvas graph.
 *
 * Every answer this schema gives comes from the node-kind manifest, so the rules cannot drift from
 * the web UI's: pin colours are the manifest's per-data-type colours, and connection legality is
 * the manifest's wiring matrix. There is no data-type enum and no colour table in this file, which
 * is what lets a new Unreal Canvas data type work here without a recompile.
 *
 * `FEdGraphPinType::PinCategory` carries the Unreal Canvas data type name verbatim ("image", "text",
 * "objectRef", ...). That is the mapping the rest of the editor relies on.
 */
UCLASS()
class UNREALCANVASGRAPHEDITOR_API UUnrealCanvasBoardGraphSchema : public UEdGraphSchema
{
	GENERATED_BODY()

public:
	virtual FLinearColor GetPinTypeColor(const FEdGraphPinType& PinType) const override;
	virtual const FPinConnectionResponse CanCreateConnection(const UEdGraphPin* A, const UEdGraphPin* B) const override;
	virtual void GetGraphDisplayInformation(const UEdGraph& Graph, FGraphDisplayInfo& DisplayInfo) const override;

	/**
	 * The node palette: one entry per creatable kind the manifest publishes, in the manifest's own
	 * category order.
	 *
	 * There is no list of kinds here and there must never be one -- this walks the manifest, so a kind
	 * added on the web side appears in this palette with no C++ change, which is the whole contract.
	 * `UnrealCanvasNodeMint::IsCreatable` decides eligibility from three manifest facts (hidden,
	 * manual-only, and the web factory's own failure to build one standalone); container kinds are
	 * additionally withheld, for a reason stated in the body.
	 *
	 * With `ContextMenuBuilder.FromPin` set this is the drag-from-pin connection palette, and the same
	 * walk is filtered to kinds that have a pin the dragged one will actually connect to. The filter
	 * asks the manifest's *suggestion* matrix, which is narrower than the wiring one by design -- see
	 * KindAcceptsWireFrom. Narrower is the safe direction: every kind offered still connects.
	 */
	virtual void GetGraphContextActions(FGraphContextMenuBuilder& ContextMenuBuilder) const override;

	/**
	 * The right-click menu on a node: Unreal Canvas's own view commands, above the engine's.
	 *
	 * Entries rather than bespoke actions, so the menu and the keyboard cannot diverge -- both resolve
	 * the same `FUICommandInfo` against the command list `SGraphEditor` was given via
	 * `.AdditionalCommands`, which means the shortcut is drawn beside the label, the enabling is whatever
	 * the graph view mapped, and clicking the entry runs the identical code path as the key. Nothing here
	 * knows what a compare does.
	 *
	 * Only for the node menu. `Context->Pin` set means the user right-clicked a pin, where a wiring menu
	 * is the whole point and "Compare" would be noise.
	 */
	virtual void GetContextMenuActions(UToolMenu* Menu, UGraphNodeContextMenuContext* Context) const override;

	/**
	 * Make the link, then make the document say so.
	 *
	 * Every one of these overrides has the same three-line shape -- note which INPUT pins are about to
	 * change, let Super do the graph work, write those pins' resulting links into the document -- and
	 * that shape is the point. The engine owns what a gesture means; a drop onto an occupied scalar
	 * input breaks the old wire first (CONNECT_RESPONSE_BREAK_OTHERS above), a link drag does a break
	 * and a make together. Reading the pins afterwards gets all of that for free, where interpreting
	 * the gesture up front would mean re-deriving rules the engine already applied.
	 *
	 * Input pins specifically, because a Unreal Canvas edge is a property of where it LANDS: `targetNodeId` +
	 * `targetPinId` identify it, and one write per affected input reconciles the whole change.
	 */
	virtual bool TryCreateConnection(UEdGraphPin* A, UEdGraphPin* B) const override;

	/**
	 * The bundle splice: a scalar dropped onto a bound reference receptacle puts a feeder node in the
	 * middle, or adds a member to the one already there.
	 *
	 * This is the engine's own hook for exactly this shape, which is why the gesture needs no bespoke
	 * drag handling: CanCreateConnection answers MAKE_WITH_CONVERSION_NODE, UEdGraphSchema::
	 * TryCreateConnection dispatches here, and afterwards it calls PinConnectionListChanged on both
	 * ends. So this runs INSIDE our own TryCreateConnection's transaction and structure edit -- it must
	 * open neither, or one drop would Modify() the graph twice and cost the user two Ctrl+Zs.
	 *
	 * Every decision is UnrealCanvasBundlePorts::PlanScalarDrop's; this override resolves ids to objects,
	 * applies the plan, and reports whether anything changed. The one thing it decides is where the new
	 * node goes, and even that is the web's arithmetic (the midpoint of the two node CENTRES, offset by
	 * half a default Bundle node) so that the same drop in either UI leaves the node in the same place.
	 */
	virtual bool CreateAutomaticConversionNodeAndConnections(UEdGraphPin* A, UEdGraphPin* B) const override;

	/**
	 * The three break paths, all reached from the pin context menu -- SGraphEditorImpl builds "Break
	 * Pin Links", "Break Link To…" and "Break This Link" and calls straight through to the schema, so a
	 * gate on the pin WIDGET does not cover them.
	 *
	 * Each opens its own transaction as its FIRST statement, before touching the graph. The base
	 * UEdGraphSchema opens none of its own -- GraphEd_BreakPinLinks is opened by the derived schemas
	 * (EdGraphSchema_K2, MaterialGraphSchema) and by Alt+LeftClick's caller, not by Super -- so for
	 * Alt-click and the pin context menu this one IS the gesture's transaction. Where a caller does hold
	 * one, a nested FScopedTransaction joins its parent rather than nesting, so one Ctrl+Z undoes the
	 * whole gesture either way. Nothing may run before it: see UUnrealCanvasBoardGraph::BeginStructureEdit.
	 */
	virtual void BreakNodeLinks(UEdGraphNode& TargetNode) const override;
	virtual void BreakPinLinks(UEdGraphPin& TargetPin, bool bSendsNodeNotifcation) const override;
	virtual void BreakSinglePinLink(UEdGraphPin* SourcePin, UEdGraphPin* TargetPin) const override;
};
