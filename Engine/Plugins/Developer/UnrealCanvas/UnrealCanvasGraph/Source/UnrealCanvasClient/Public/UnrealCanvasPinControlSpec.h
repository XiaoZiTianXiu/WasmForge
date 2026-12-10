// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UnrealCanvasParamSpec.h"

class FJsonObject;
class FJsonValue;
class FUnrealCanvasBoardDoc;
class FUnrealCanvasNodeKindManifest;
class FUnrealCanvasServiceRegistry;
struct FUnrealCanvasServiceSchema;

/**
 * What control a STATIC VALUE SOURCE's output pin should offer, resolved from the pins it FEEDS.
 *
 * A `constant` node has no schema of its own -- it is a value with a wire, and its widget is
 * whatever the thing on the other end of that wire needs. Wire one into an image generator's
 * `modelId` pin and it is a model picker; into `aspectRatio` and it is that model's ratio dropdown;
 * into `prompt` and it is a text box. Nothing about the constant says which, so every one of those
 * answers has to be read off the TARGET.
 *
 * This is a port of `src/lib/nodes/pinControlSpec.ts` in the Unreal Canvas git repo, and it is a port
 * rather than a fresh design because the web's answer is the one already stored in the corpus: 63
 * of the ~90 input tiles on the reference project's 35 workflow faces are exactly this shape -- a
 * `constant` whose output pin is `choice` and which declares NO options of its own. A client that
 * cannot resolve a target's option list renders every one of them as a dead label, which is what
 * the native editor did before this existed.
 *
 * Everything keys off the TARGET pin's NAME, never the source pin's. A schema's pin id becomes the
 * node pin's name, and a schema pin is named after the param key it fills, so the target pin's name
 * IS the param key by construction -- which is why a source pin called "value" feeding a
 * generator's model pin still resolves the model picker.
 *
 * Headless: no Slate, no widget vocabulary. What a resolved spec is DRAWN as is
 * `SUnrealCanvasParamControl`'s business, and keeping the two apart is what lets a workflow face tile and
 * a details-panel row reach the same answer through different write paths.
 */

/** One (target node, target pin) pair fed by an output pin. */
struct FUnrealCanvasPinTarget
{
	/** The target node's JSON, for reading its `params` (its currently-selected model, chiefly). */
	TSharedPtr<FJsonObject> NodeJson;

	FString NodeId;
	FName Kind;

	FString PinId;

	/** The param key, by construction. See the file comment. */
	FString PinName;

	FName PinDataType;
};

enum class EUnrealCanvasPinControlKind : uint8
{
	/** Every target's pin is that target's model-id pin: a model picker for `Category`. */
	Model,

	/** Targets are model pins of DIFFERENT categories. There is no one control for that. */
	Conflict,

	/** A resolved schema param spec -- the target's selected model, or the category-wide union. */
	Spec,

	/** Nothing resolved: fall back to a plain editor for `DataType`. */
	Fallback,
};

struct UNREALCANVASCLIENT_API FUnrealCanvasPinControl
{
	EUnrealCanvasPinControlKind Kind = EUnrealCanvasPinControlKind::Fallback;

	/** Model only. */
	FName Category;

	/** Conflict only: user-facing, already formatted. */
	FString Message;

	/** Spec only. */
	FUnrealCanvasParamSpec Spec;

	/** Fallback only: the SOURCE pin's own data type. */
	FName DataType;
};

/**
 * The two process-wide facts every resolution needs, passed in rather than reached for.
 *
 * `FromCaches()` is the one-liner every editor caller wants, but the functions take the context by
 * reference so the whole module is testable against a hand-built manifest and registry -- which is
 * the only way to gate the fan-out and union rules without standing up a server.
 */
struct UNREALCANVASCLIENT_API FUnrealCanvasPinControlContext
{
	const FUnrealCanvasNodeKindManifest* Manifest = nullptr;
	const FUnrealCanvasServiceRegistry* Registry = nullptr;

	/** From the project config; only GetModelPickerEntries reads it. */
	bool bStrictApproval = false;

	/** The process singletons (FUnrealCanvasManifestCache / FUnrealCanvasServiceRegistryCache). Their pointers are
	 *  always non-null; `IsValid` is about whether the fetches have LANDED. */
	static FUnrealCanvasPinControlContext FromCaches();

	bool IsValid() const { return Manifest != nullptr && Registry != nullptr; }
};

namespace UnrealCanvasPinControlSpec
{
	// ── Reading the source node ──────────────────────────────────────────────

	/** A node's first OUTPUT pin. False when it has none -- which a static source never does, but a
	 *  face tile can point at any inner node. */
	UNREALCANVASCLIENT_API bool FindOutputPin(
		const TSharedPtr<FJsonObject>& NodeJson, FString& OutPinId, FString& OutPinName, FName& OutDataType);

	// ── Targets ──────────────────────────────────────────────────────────────

	/**
	 * Every (node, pin) pair directly fed by one output pin.
	 *
	 * Edges from a DIFFERENT pin on the same source node are ignored: a multi-output source's pins
	 * resolve independently, and merging them would let one pin's target decide another's widget.
	 */
	UNREALCANVASCLIENT_API TArray<FUnrealCanvasPinTarget> ResolvePinTargets(
		const FUnrealCanvasBoardDoc& Doc, const FString& SourceNodeId, const FString& OutPinId);

	enum class EUnrealCanvasPinModelCategory : uint8
	{
		None,
		Category,
		Conflict,
	};

	struct FUnrealCanvasPinModelCategoryResult
	{
		EUnrealCanvasPinModelCategory Kind = EUnrealCanvasPinModelCategory::None;

		/** Category only. */
		FName Category;

		/** Conflict only, in first-seen order. */
		TArray<FName> Categories;
	};

	/**
	 * The single service category shared by every model-key target, or a conflict.
	 *
	 * ALL-or-nothing, deliberately: the pin counts as a model pin only when EVERY target's own pin is
	 * that target's model-param key. One target wired to something else and the pin is not a model pin
	 * for any of them -- a picker that wrote a model id into a `prompt` would be worse than no picker.
	 */
	UNREALCANVASCLIENT_API FUnrealCanvasPinModelCategoryResult ResolveModelCategoryForTargets(
		const FUnrealCanvasPinControlContext& Context, const TArray<FUnrealCanvasPinTarget>& Targets);

	// ── Per-target schema lookup ─────────────────────────────────────────────

	/** The target's CURRENTLY-SELECTED model schema: kind -> model param key -> the id in its params ->
	 *  the registry, checked against the kind's category. Null when any link is missing. */
	UNREALCANVASCLIENT_API const FUnrealCanvasServiceSchema* ResolveTargetSchema(
		const FUnrealCanvasPinControlContext& Context, const FUnrealCanvasPinTarget& Target);

	/**
	 * The target's selected model's spec for `Key` (defaulting to the target pin's name).
	 *
	 * Searches `GetEffectiveParams()` rather than the declared array, so the four LEGACY VIDEO enum
	 * fields (duration / resolution / aspectRatio / loop) resolve. They live in top-level schema arrays
	 * because video schemas predate the ParamSpec shape, and a lookup that misses them reports "this
	 * model has no such param" for the very controls a video workflow face is made of.
	 */
	UNREALCANVASCLIENT_API bool ResolveTargetParamSpec(
		const FUnrealCanvasPinControlContext& Context,
		const FUnrealCanvasPinTarget& Target,
		const FString& Key,
		FUnrealCanvasParamSpec& OutSpec);

	/**
	 * The category-wide UNION fallback: the first model in the target's category that declares the
	 * target pin's key with a spec whose pin data type matches the target pin.
	 *
	 * Superset param pins are offered from that union, so a promoted pin can legitimately name a key
	 * the target's CURRENT model does not declare -- and without this it would degrade to a raw value
	 * editor even though the option list it wants is one model away. Mirrors how the pin was minted
	 * (its type is `PinDataTypeForSpec` of the first offering spelling), so the resolved control is
	 * guaranteed to fit the pin the value flows into.
	 *
	 * Deliberately NOT folded into ResolveTargetParamSpec: fan-out conflict reporting must stay
	 * selected-model-only, because a target whose model lacks the param simply ignores the value.
	 */
	UNREALCANVASCLIENT_API bool ResolveCategoryUnionParamSpec(
		const FUnrealCanvasPinControlContext& Context, const FUnrealCanvasPinTarget& Target, FUnrealCanvasParamSpec& OutSpec);

	// ── The answer ───────────────────────────────────────────────────────────

	/** Resolve from already-gathered targets. `OutPinDataType` is only read for the Fallback arm. */
	UNREALCANVASCLIENT_API FUnrealCanvasPinControl ResolveFromTargets(
		const FUnrealCanvasPinControlContext& Context,
		const TArray<FUnrealCanvasPinTarget>& Targets,
		FName OutPinDataType);

	/** Gather-and-resolve for a source node's output pin. */
	UNREALCANVASCLIENT_API FUnrealCanvasPinControl Resolve(
		const FUnrealCanvasPinControlContext& Context,
		const FUnrealCanvasBoardDoc& Doc,
		const FString& SourceNodeId,
		const FString& OutPinId,
		FName OutPinDataType);

	// ── Derived surfaces ─────────────────────────────────────────────────────

	/**
	 * The pin data type a param spec's control mints as. Mirrors `pinDataTypeForSpec`.
	 *
	 * Only the union fallback needs it today, but it is the mint-side rule and belongs beside the
	 * resolve-side rule -- a second copy is how the two stop agreeing.
	 */
	UNREALCANVASCLIENT_API FName PinDataTypeForSpec(const FUnrealCanvasParamSpec& Spec);

	/**
	 * A synthetic `select` spec whose options are a category's model picker, so a model pin renders
	 * through the same control as every other dropdown instead of growing a second widget.
	 *
	 * `Allowlist` is the source node's authored `params.modelAllowlist` (empty = no restriction).
	 * Non-selectable entries (retired, unapproved) are OFFERED with the reason in their label, because
	 * a node already set to one has to be able to show what it is set to.
	 */
	UNREALCANVASCLIENT_API FUnrealCanvasParamSpec MakeModelSpec(
		const FUnrealCanvasPinControlContext& Context,
		FName Category,
		const FString& Key,
		const TArray<FString>& Allowlist);

	/** `params.modelAllowlist`, read defensively -- it is user- and collab-editable. */
	UNREALCANVASCLIENT_API TArray<FString> ReadModelAllowlist(const TSharedPtr<FJsonObject>& NodeJson);

	/**
	 * The options a choice-valued static source should OFFER: the resolved spec's list when it has one,
	 * else the node's own authored `params.options`.
	 *
	 * The borrow is display-time only. The authored list is never overwritten, so unwiring (or the
	 * target losing the param on a model switch) reverts to exactly what the author built.
	 */
	UNREALCANVASCLIENT_API TArray<FUnrealCanvasParamOption> EffectiveChoiceOptions(
		const TSharedPtr<FJsonObject>& SourceNodeJson, const FUnrealCanvasPinControl& Control, bool& bOutFromSpec);

	/**
	 * Which of the SOURCE node's OWN params an editor writes, or false when its output carries no
	 * inline editor at all.
	 *
	 * Almost always `value`, and the exception is the reason this is a function: a text-typed source
	 * that is not a constant (a Text Input node, a markdown note) keeps its string under whichever of
	 * `markdown` / `text` / `value` it happens to carry, so the key has to be probed. That probe is on
	 * PRESENCE, matching `WorkflowCell.tsx`'s -- a node carrying none of the three gets no editor,
	 * which is a real wart (a round trip that dropped an unset key takes the editor with it) but is
	 * what the web does today, and one client silently inventing a key the other never reads would be
	 * worse than sharing the wart.
	 *
	 * Media and audio sources answer false: their content is acquired (picked, dropped, pasted), not
	 * typed, and their tile keeps the preview.
	 */
	UNREALCANVASCLIENT_API bool ResolveValueParamKey(
		const FUnrealCanvasPinControlContext& Context,
		const TSharedPtr<FJsonObject>& SourceNodeJson,
		FName Kind,
		FName OutPinDataType,
		FString& OutKey);

	/**
	 * The complete spec an editor for a static value source is drawn from: the target-resolved control,
	 * re-keyed onto the source's own param, with the target-resolved default baked in.
	 *
	 * Re-keying is the crux. `Resolve` answers with the TARGET's spec -- `aspectRatio`, `modelId`,
	 * `duration` -- and everything about how that control looks is right, but the value it edits lives
	 * on the SOURCE, under a key of the source's own. A control handed the target's key would tag
	 * itself for a param that node does not have and, worse, would let any future spec-keyed write path
	 * put the value on the wrong node.
	 *
	 * The default is baked in rather than left to the caller because a control with no stored value
	 * falls back to `Spec.Default`, and the spec's default is the TARGET's ("what this model does with
	 * an unset aspect ratio") while the tile must show what the WIRE will carry (ResolveDefaultValue).
	 * Those agree for most params and disagree for exactly the ones worth getting right -- a model pin,
	 * whose spec has no default at all and whose wire carries the first offered model.
	 *
	 * Presentation the FACE authors (a slider instead of a spinner, hint text, per-tile bounds) is not
	 * applied here: `TileSettings` is a fact about one tile, not about the pin, and a source shown on
	 * two faces would otherwise have to resolve differently for each.
	 */
	UNREALCANVASCLIENT_API FUnrealCanvasParamSpec ResolveEditorSpec(
		const FUnrealCanvasPinControlContext& Context,
		const TSharedPtr<FJsonObject>& SourceNodeJson,
		const FUnrealCanvasPinControl& Control,
		const FString& Key,
		FName OutPinDataType);

	/**
	 * The value a static source resolves to with nothing stored -- what its control must DISPLAY, and
	 * what the wire carries, so a tile can never show a value the run would not use.
	 *
	 * Model pins land on the first offered model; a resolved spec on its declared (or numeric) default;
	 * a choice-valued source on its first option; and the numeric/boolean pin types on the zero their
	 * adapters emit. Null when the source is genuinely unset with nothing to fall back to.
	 *
	 * One documented gap against the web: it consults the user's Settings default model FIRST, and that
	 * setting is browser-local (`useSettingsStore`), so it is not reachable from here. A native picker
	 * therefore opens on the registry's first offer where the web might open on the user's preference.
	 */
	UNREALCANVASCLIENT_API TSharedPtr<FJsonValue> ResolveDefaultValue(
		const FUnrealCanvasPinControlContext& Context,
		const TSharedPtr<FJsonObject>& SourceNodeJson,
		const FUnrealCanvasPinControl& Control,
		FName OutPinDataType);
}
