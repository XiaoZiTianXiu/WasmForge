// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UnrealCanvasNodeKindManifest.h"

class FJsonObject;
struct FUnrealCanvasServiceSchema;

/**
 * Which input pins a node should carry, given the model it is set to.
 *
 * A generator's pin surface is not a property of its KIND -- it is a property of the schema its
 * `model` param names. A videoGenerator set to Ray 3 has `start_frame` and `end_frame`; the same
 * node set to Luma Ray 3.2 has those plus `source_video` and a `keyframe_N` family, and only in the
 * modes that declare them. That is the whole of the user report this exists for: "I don't see a way
 * to select the model in video generator (which should update the pins)" -- the picker is half of
 * it, and this is the other half, because a model change that leaves the old model's pins behind
 * silently produces a node whose wires go nowhere the provider reads.
 *
 * **Nothing here names a kind, a model or a pin.** The plan is derived from the schema's own
 * `pins[]` plus the node's document, so a schema that grows a pin next week reconciles with no
 * change here -- the same tripwire the rest of UnrealCanvasGraphEditor is held to.
 *
 * Headless (no Slate, no EdGraph), so the rules are testable without an editor and the widget layer
 * cannot grow a second copy of them.
 *
 * ── Deliberate deviation from the web, stated once ─────────────────────────────────────────────
 * The web protects a wired pin from a model change in TWO narrow cases and no others: a pin whose
 * name is in the kind's semantic-port vocabulary survives `resetConditioningPinsForModelChange`
 * (`portNames.has(p.name) && connectedPinIds.has(p.id)`), and a uniquely-claimed semantic pin
 * survives a `visibleIf` flip. Everything else it drops with its edge -- notably an inline family
 * slot, which is the shape most likely to be carrying the user's actual reference images.
 *
 * This plan protects ALL of them: a pin with an incoming edge is never removed, it is reported as
 * STRANDED. The two outcomes are not symmetric. A stranded pin is visible, reversible and already
 * described by the run request (`FUnrealCanvasRunRequest::UnmappedPins` names it and says the model does
 * not read it), whereas a severed edge is a silent, unundoable-by-inspection loss of the user's
 * wiring on a gesture they made to change ONE dropdown. Where the two clients therefore disagree,
 * this one keeps more than the web does and never less, which is the safe direction for a second
 * client editing documents the first will reopen.
 *
 * The narrowing rules the web DOES apply are mirrored exactly, including the ones that are easy to
 * miss: a scalar whose `visibleIf` closed is gone (a mutually-exclusive input set is expressed that
 * way), and a family slot past its `maxWhen`-narrowed cap is gone (max 0 is how a schema says "not
 * in this mode"). Being more conservative about EDGES is the deviation; being more permissive about
 * pins would be a bug.
 */
namespace UnrealCanvasSchemaPins
{
	/** What a model change should do to one node's input pins. Empty in all three arms = nothing to do. */
	struct FPlan
	{
		/** Pins the newly chosen schema declares that the node does not carry. Ready for
		 *  UnrealCanvasNodeMint::MintPin. */
		TArray<FUnrealCanvasManifestPin> Adds;

		/** Pin IDS to drop: system-managed, unwired, and not declared by the new schema. */
		TArray<FString> RemoveIds;

		/** Pin IDS the new schema does not declare but which are WIRED, so they stay. Reported rather
		 *  than dropped -- see the deviation note above. Callers surface these; nothing acts on them. */
		TArray<FString> StrandedIds;

		bool IsEmpty() const { return Adds.Num() == 0 && RemoveIds.Num() == 0; }
	};

	/**
	 * The plan for one node against one schema.
	 *
	 * `Schema` null means the model does not resolve in this server's registry -- a retired id, or a
	 * server that predates it. The plan is then EMPTY rather than "remove everything": a schema we
	 * cannot read is not evidence that the node's pins are wrong, and stripping a node's inputs
	 * because a registry fetch failed would be the worst possible reading of a transient condition.
	 *
	 * `ConnectedPinIds` are the ids of pins with an incoming edge (UnrealCanvasGraphEdges answers this). An
	 * empty set is legal and means "nothing is wired", so pass the real set -- passing an empty one on
	 * a node that IS wired turns the stranded-pin protection off.
	 */
	UNREALCANVASCLIENT_API FPlan PlanForSchema(
		const TSharedPtr<FJsonObject>& NodeJson,
		const FUnrealCanvasServiceSchema* Schema,
		const TSet<FString>& ConnectedPinIds);

	/**
	 * The pin NAME a schema pin's node-side pin carries.
	 *
	 * The schema's `id`, except that a semantic claimed by exactly one pin of the schema names the pin
	 * instead -- which is how a `start_frame` pin survives a switch between two providers that spell
	 * the id differently (`startImage` vs `start_frame`) but tag the same semantic. Mirrors the web's
	 * `scalarSemanticClaims().pinName`. Variadic families are named by the id and never by the
	 * semantic, because the family root has to round-trip through `<root>_<N>`.
	 */
	UNREALCANVASCLIENT_API FString PinNameForSpec(const FUnrealCanvasServiceSchema& Schema, const FString& PinId);
}
