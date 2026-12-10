// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UnrealCanvasParamSpec.h"

class FJsonObject;

/**
 * The service registry: every generation model the server can dispatch to, with the params it
 * accepts, the pins it conditions on, and whether this machine and project may actually run it.
 *
 * Served by GET /api/services/registry. This is the whole source of a details panel -- there is no
 * second endpoint for field definitions. (`/api/services/meta-schema` is a different thing: the
 * JSON-Schema used to AUTHOR a service schema, for the agent tool that writes them. A panel that
 * fetched it would get the shape of the schema file, not the fields of a model.)
 *
 * Three things the server payload does NOT contain, which the web UI derives on the client and this
 * class therefore derives too. Skipping any of them silently gives a different panel than the web's:
 *
 *  1. The "Auto" (match-input) aspect-ratio option. Injected after the fetch, per category, only
 *     for models that accept image input -- ApplyAutoAspectRatioDefaults below.
 *  2. Duration / Resolution / Aspect Ratio / Loop on VIDEO models. Those live in top-level arrays
 *     (`durations`, `resolutions`, `aspectRatios`, `supportsLoop`) because video schemas predate the
 *     ParamSpec shape; a client that renders only `params` drops four controls per video model.
 *     Synthesized by GetLegacyVideoParams and merged by GetEffectiveParams.
 *  3. Availability. A service whose auth profile has no resolvable credential is hidden from the
 *     model picker, and a retired or project-unapproved one is offered but not selectable.
 *
 * The two projections are applied in the order the web applies them -- (1) at parse, before anything
 * can read `AspectRatios`, and (2) lazily on demand -- so their ordering dependency is discharged by
 * construction rather than by remembering to call them in sequence.
 */

// ── Aspect ratio "Auto" ──────────────────────────────────────────────────────

/**
 * "Derive the output aspect from the input" has three spellings across the catalog: `adaptive`
 * (Scenario), `auto` (Fal/GenMedia), and the frontend's own `match` sentinel, injected for models
 * whose provider has no native flavour. Every comparison, clamp and label must treat the three as
 * one value, so the set lives in exactly one place.
 */
namespace UnrealCanvasAspectRatio
{
	/** The frontend sentinel. Resolved to a concrete ratio before dispatch, so a provider never
	 *  receives it -- but a details panel absolutely does, and must render it as "Auto". */
	UNREALCANVASCLIENT_API extern const FString MatchInput;

	UNREALCANVASCLIENT_API bool IsAuto(const FString& Value);

	/** Map an Auto spelling onto the one `Allowed` actually carries. Concrete ratios, values already
	 *  allowed, and Auto values with no Auto flavour in `Allowed` pass through unchanged. */
	UNREALCANVASCLIENT_API FString Harmonize(const FString& Value, const TArray<FString>& Allowed);

	/**
	 * The concrete ratio to put on the wire for `Value`.
	 *
	 * `MatchInput` is OURS -- no provider has ever heard of it, and one that receives it answers
	 * `value "match" not in allowed set [...]`, a 400 the user reads as "the model is broken". The
	 * frontend resolves it before dispatch and so must this; `auto` and `adaptive` are the providers'
	 * own spellings and pass through untouched.
	 *
	 * `Allowed` is the spec's option list, sentinel and all. With an `InputSize` -- the pixel size of
	 * the first input image -- resolution picks the `W:H` option nearest its shape, as the web's
	 * `snapMatchAspectRatio` does. Without one (text-to-image, or an image that could not be read) it
	 * picks `1:1` when the provider offers it -- the web's fallback for an image generator; its video
	 * generators prefer 16:9, which this does not do -- and otherwise the first concrete option, so a
	 * portrait-only or cinematic-only model still gets something it accepts.
	 */
	UNREALCANVASCLIENT_API FString ResolveForDispatch(
		const FString& Value,
		const TArray<FString>& Allowed,
		FIntPoint InputSize = FIntPoint::ZeroValue);
}

// ── Schema parts ─────────────────────────────────────────────────────────────

/**
 * A conditional cap on a variadic family: `Max` applies while `Predicate` holds.
 *
 * Separate from the pin's own `visibleIf` because it answers a different question. Visibility says
 * whether the family is OFFERED; this says how wide it is right now -- and a narrowed max of zero is
 * the schema's way of saying "not in this mode" for a family whose slots must nonetheless survive the
 * mode flip (see UnrealCanvasSchemaPins on why an invisible family keeps its members).
 */
struct FUnrealCanvasVariadicMaxRule
{
	FUnrealCanvasVisibility Predicate;
	int32 Max = 0;
};

/**
 * One conditioning pin a service declares.
 *
 * NOTE the key is `id`, not `name`: a service schema's pin id becomes the NODE pin's name, which is
 * what `visibleIf: {anyPinConnected}` gates match on. Getting this wrong makes every pin-gated param
 * evaluate as disconnected and vanish from the panel.
 */
struct FUnrealCanvasServicePin
{
	FString Id;
	FString Label;
	FName DataType;

	/** Role in the request ("reference", "start_frame", …). Capability, not identity -- this is what
	 *  a client should branch on if it must. */
	FName Semantic;

	/** Key in the provider request body. Present so a client can explain where a pin's value goes;
	 *  request assembly itself is the server's job. */
	FString ApiKey;

	bool bRequired = false;

	/** Collects an ordered set of same-typed sources into one array value. */
	bool bVariadic = false;
	int32 VariadicMin = 0;
	int32 VariadicMax = 1;
	int32 VariadicDefaultCount = 1;

	/**
	 * Each slot of this family carries a paired scalar param (Luma's keyframes carry a frame index).
	 *
	 * Which makes the family **inline-only**: a bound receptacle takes the whole array down one wire,
	 * and there is then no per-slot pin for a per-slot param to hang off. So a client deciding a
	 * family's shape must consult this BEFORE the node's bundle strategy -- a videoGenerator whose
	 * `bundleDefault` is bound would otherwise mint a `keyframe` receptacle the web never mints and
	 * the server cannot fill.
	 */
	bool bPerSlotIndex = false;

	/** Conditional caps, first match wins. Empty for the 32 of 34 live families that declare none. */
	TArray<FUnrealCanvasVariadicMaxRule> MaxWhen;

	FUnrealCanvasVisibility Visibility;

	const FString& GetDisplayName() const { return Label.IsEmpty() ? Id : Label; }

	/** How many inputs this pin can absorb -- a variadic pin contributes its max, not 1. */
	int32 GetCapacity() const { return bVariadic ? FMath::Max(VariadicMax, 1) : 1; }

	/**
	 * The cap that applies right now: the first MaxWhen rule whose predicate holds, else VariadicMax.
	 *
	 * NOT the same as GetCapacity, and the two must not be merged. Capacity is a declaration -- "how
	 * many could this ever take" -- and is what a request builder reserves against; this is a live
	 * answer that depends on the node's params and wiring, and is what decides whether a slot exists.
	 * A run request asking the narrowed question would refuse to send inputs the user can still see.
	 */
	UNREALCANVASCLIENT_API int32 GetEffectiveMax(const FUnrealCanvasVisibilityContext& Context) const;
};

/** A named image input slot (the older declaration style, still used by 25 of 82 live schemas). */
struct FUnrealCanvasImageSlot
{
	FString Key;
	FString Label;
	bool bRequired = false;
};

enum class EUnrealCanvasLifecycleStatus : uint8
{
	Active,
	Deprecated,
	Retired,
};

/** Server-resolved lifecycle (the status is computed against the SERVER's clock, deliberately -- no
 *  date math on any client). Absent from the payload means Active. */
struct FUnrealCanvasLifecycleEntry
{
	EUnrealCanvasLifecycleStatus Status = EUnrealCanvasLifecycleStatus::Active;
	FString RetiresAt;
	TArray<FString> ReplacedBy;
	FString Reason;
};

/** Why a model cannot be run. Distinguished rather than collapsed to a bool because the three read
 *  very differently to a user: gone, retired, or blocked by this project's policy. */
enum class EUnrealCanvasExecutability : uint8
{
	Allowed,
	SchemaNotAvailable,
	SchemaRetired,
	SchemaNotApproved,
};

/** One service schema. */
struct UNREALCANVASCLIENT_API FUnrealCanvasServiceSchema
{
	FString Id;
	FString Label;
	FName Category;
	FString Provider;

	/** The authored Model identity this binding points at. Several bindings can share one -- the same
	 *  model reached through different providers. */
	FString ModelId;

	/** Auth profile id; the key into the registry's availability map. */
	FString AuthId;

	/** Declared ParamSpecs, exactly as the schema carries them. Use GetEffectiveParams to render. */
	TArray<FUnrealCanvasParamSpec> Params;

	/** Legacy video enum fields. Empty for non-video schemas. */
	TArray<FString> Durations;
	TArray<FString> Resolutions;
	TArray<FString> AspectRatios;
	bool bSupportsLoop = false;

	TArray<FUnrealCanvasImageSlot> ImageSlots;
	int32 MaxImageSlots = 0;
	TArray<FUnrealCanvasServicePin> Pins;

	/** The unmodelled remainder, verbatim: media requirements, capability transports, prompt grammar,
	 *  provider quirks. Kept so a client can surface something this class has not learned to read
	 *  yet without the schema having to be re-parsed. */
	TSharedPtr<FJsonObject> Raw;

	const FString& GetDisplayLabel() const { return Label.IsEmpty() ? Id : Label; }

	/** Does this model take image input at all, however it declares it? Also the gate on offering the
	 *  "Auto" aspect ratio -- "match the reference" is meaningless with nothing to match. */
	bool AcceptsImageInput() const;

	/** Max reference/source images, across all three declaration styles. A variadic image pin
	 *  contributes its `variadic.max`. 0 when the model takes no image input. */
	int32 GetMaxReferenceImages() const;

	/** The four legacy video enum fields as synthesized specs, in render order. Empty for a schema
	 *  that declares none. Synthesizing them (rather than rendering them bespoke, as the web's video
	 *  editor still does) is what gets them the same rows, defaults and pin typing as every other
	 *  param -- the web added this synthesizer for exactly that reason. */
	TArray<FUnrealCanvasParamSpec> GetLegacyVideoParams() const;

	/**
	 * The specs a panel renders, in order: legacy video params first, then declared ones. A declared
	 * spec with a legacy key REPLACES the synthesized entry in place -- keeping the position but
	 * taking the declared definition -- so a schema that migrates `duration` into `params` renders
	 * once, not twice. No live schema does that yet; the merge is the guard that lets one start.
	 */
	TArray<FUnrealCanvasParamSpec> GetEffectiveParams() const;
};

/** One row of a model picker, ready to render: ordering, labelling and selectability already
 *  resolved, so a widget contains no policy logic of its own. */
struct FUnrealCanvasModelPickerEntry
{
	FString Id;
	FString Label;

	/** "Approved" / "Limited Use" / "Unreviewed" -- this project's effective policy for the model.
	 *  Carried so a picker CAN group by it; see the grouping note on GetModelPickerEntries. */
	FName ApprovalStatus;

	/** Offered but not selectable. A retired model still appears, because a node already on it must
	 *  show what it is set to. */
	bool bSelectable = true;

	/** Short, user-facing reason a non-selectable entry cannot be chosen. */
	FString UnselectableReason;

	/** The default a freshly created node of this kind would land on. */
	bool bRecommended = false;
};

// ── Registry ─────────────────────────────────────────────────────────────────

class UNREALCANVASCLIENT_API FUnrealCanvasServiceRegistry
{
public:
	/** Parse a registry payload. Returns false and fills OutError only on a structurally unusable
	 *  document; an individual schema that fails to parse is skipped and logged, because one broken
	 *  agent-authored schema must not blank out the other 81. */
	bool ParseFromJson(const FString& Json, FText& OutError);

	bool IsValid() const { return Services.Num() > 0; }
	int32 Num() const { return Services.Num(); }

	const FUnrealCanvasServiceSchema* FindService(const FString& Id) const;

	/** Every schema, in parse order. For sweeps that are about the CATALOGUE rather than about a
	 *  picker: a category-by-category walk silently omits any schema whose category this build does not
	 *  recognise, which is exactly the schema most likely to be the broken one. */
	const TArray<FUnrealCanvasServiceSchema>& GetAllServices() const { return Services; }

	/**
	 * Services in a category, sorted by display label then id -- NOT in payload order. UE's JSON DOM
	 * is a TMap, so payload order is not even recoverable here, and the web's own picker sorts the
	 * same way for the same reason: the map it iterates has no meaningful order either.
	 *
	 * Unavailable services (auth credential unresolved on the server) are omitted unless asked for,
	 * matching the web's selector: offering a model whose credential is missing produces a run that
	 * can only fail.
	 */
	TArray<const FUnrealCanvasServiceSchema*> GetServicesInCategory(FName Category, bool bIncludeUnavailable = false) const;

	/** True when the auth profile's credential resolves server-side. Unknown profiles default to
	 *  TRUE -- an older server that does not send `authStatus` must not read as "nothing works". */
	bool IsAuthAvailable(const FString& AuthId) const;

	/** Resolved lifecycle for a schema id; Active when the payload has no entry. */
	FUnrealCanvasLifecycleEntry GetLifecycle(const FString& Id) const;

	/** First entry of `replacedBy` that still exists AND shares the deprecated schema's category.
	 *  Empty when nothing qualifies. */
	FString ResolveReplacement(const FString& Id) const;

	/** This project's effective approval status for an id. "Unreviewed" when unstated -- the
	 *  server-side cascade default, not an optimistic guess. */
	FName GetApprovalStatus(const FString& Id) const;

	/**
	 * May this model be run? `bStrictApproval` comes from the project config (`strictApproval` on
	 * GET /api/project); when it is false, approval status is advisory and only lifecycle blocks.
	 */
	EUnrealCanvasExecutability GetExecutability(const FString& Id, bool bStrictApproval) const;

	/** User-facing text for a non-Allowed executability. Empty for Allowed. */
	static FString DescribeExecutability(EUnrealCanvasExecutability Code);

	/**
	 * A ready-to-render model list for a category.
	 *
	 * DEFERRED, deliberately: the web groups this list into optgroups by approval status and then by
	 * provider family. Slate's combo box has no optgroup, so reproducing it needs a sectioned list
	 * widget rather than a data change -- and every entry already carries its ApprovalStatus, so that
	 * is a widget change later, not a re-derivation.
	 */
	TArray<FUnrealCanvasModelPickerEntry> GetModelPickerEntries(
		FName Category,
		bool bStrictApproval,
		const FString& RecommendedId = FString()) const;

private:
	/**
	 * Offer + default the "Auto" (match-input) aspect ratio wherever the web does.
	 *
	 * Image generators get it injected into their `aspectRatio` spec's options and made the default;
	 * video generators get it prepended to the top-level `aspectRatios` array. Both skip models that
	 * take no image input, and video skips a list that already carries a provider-native Auto so the
	 * sentinel is not stacked next to `auto`/`adaptive`.
	 *
	 * Called at the END of parsing, which is the load-bearing part: GetLegacyVideoParams reads
	 * `AspectRatios` to synthesize the video aspect-ratio spec, so an injection that ran afterwards
	 * would leave video models offering an option list the web does not show.
	 */
	void ApplyAutoAspectRatioDefaults();

	TArray<FUnrealCanvasServiceSchema> Services;
	TMap<FString, int32> ServiceIndex;

	TMap<FString, bool> AuthAvailable;
	TMap<FString, FUnrealCanvasLifecycleEntry> Lifecycle;
	TMap<FString, FName> ApprovalStatus;
};
