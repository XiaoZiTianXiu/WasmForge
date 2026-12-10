// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonValue.h"

class FJsonObject;

/**
 * ParamSpec: the declarative description of ONE editable parameter on a generation node.
 *
 * A service schema in the registry carries `params: ParamSpec[]`, and those entries are the whole
 * contract for what a details panel shows -- which control, what range, what options, when it is
 * even relevant. The server passes them through verbatim (`ParamSpec is owned by the frontend
 * DSL` is literally the comment on the Rust field), so this file is the C++ reader of a DSL whose
 * authority is `src/lib/paramSpec/assemble.ts` in the Unreal Canvas git repo.
 *
 * Two things are deliberately NOT here, both because they belong to a caller:
 *  - `apiTransform` is a *function* in the TS DSL and cannot travel in JSON, so it never reaches
 *    this side. It matters only when assembling a request body; a panel does not need it.
 *  - display labels for the types that declare none (`aspectRatio`, `count`, `seed`,
 *    `negativePrompt`). The web hardcodes those in its renderer, not in the DSL, and so do we --
 *    keeping the split identical is what stops the two from drifting into two vocabularies.
 *
 * An unrecognised `type` is NOT an error and must not be dropped. Agent-authored schemas do get the
 * discriminator wrong (`"integer"` instead of `"number"`), and the web answers that with a labelled
 * row plus a visible warning rather than an empty gap. `EUnrealCanvasParamType::Unknown` + `RawType`
 * carries exactly enough for a client to do the same.
 */

// ── Types ────────────────────────────────────────────────────────────────────

enum class EUnrealCanvasParamType : uint8
{
	AspectRatio,
	Resolution,
	Count,
	Slider,
	Number,
	Seed,
	NegativePrompt,
	Toggle,
	Select,
	Text,
	TextArea,

	/** The discriminator was absent or is not one of the above. See the class comment. */
	Unknown,
};

/** One choice in a `select` / `resolution` / `aspectRatio` list. `aspectRatio` declares its options
 *  as bare strings, so Value == Label there; the others declare `{value,label}` pairs. */
struct FUnrealCanvasParamOption
{
	FString Value;
	FString Label;
};

/**
 * `visibleIf`: whether a param is relevant given the node's current params and wiring.
 *
 * Five forms, one of which (`Always`) is the absence of the key. Ported rather than approximated
 * because it decides whether a control is on screen at all -- a wrong answer here hides a param the
 * user needs, or shows one the provider will reject.
 *
 * NOTE `ParamEquals` compares with JS `===` semantics on the web, i.e. no type coercion: a param
 * stored as the string "2" does NOT satisfy a gate on the number 2. `Matches` reproduces that,
 * which is why the comparison runs on `FJsonValue` rather than on stringified forms.
 */
struct UNREALCANVASCLIENT_API FUnrealCanvasVisibility
{
	enum class EOp : uint8
	{
		/** No `visibleIf` key: always visible. */
		Always,
		AnyPinConnected,
		ParamEquals,
		And,
		Or,
		Not,
	};

	EOp Op = EOp::Always;

	/** AnyPinConnected: pin NAMES (and slot-family roots), never pin ids. */
	TArray<FString> PinNames;

	/** ParamEquals. */
	FString ParamKey;
	TSharedPtr<FJsonValue> ParamValue;

	/** And / Or / Not (Not uses exactly one). */
	TArray<FUnrealCanvasVisibility> Children;

	/** Parse from a `visibleIf` value. An unrecognised shape yields Always -- a param whose gate we
	 *  cannot read is shown, because hiding a control on a misread is the worse failure. */
	static FUnrealCanvasVisibility Parse(const TSharedPtr<FJsonValue>& Value);
};

/** What a visibility gate is evaluated against. */
struct FUnrealCanvasVisibilityContext
{
	/** Pin NAMES with an incoming edge. */
	TSet<FString> ConnectedPinNames;

	/** The node's params, with declared defaults filled in -- see FillParamSpecDefaults for why that
	 *  is not optional. */
	TSharedPtr<FJsonObject> Params;
};

/**
 * One parameter's declaration.
 *
 * Numeric bounds are `TOptional` rather than sentinel-valued because `min` genuinely means
 * "unbounded below" when absent, and a 0 default is a real, common value. `Default` is a
 * `FJsonValue` for the same reason: the DSL's default is typed by the param, and collapsing it to a
 * string would lose the number/bool distinction the document round-trip depends on.
 */
struct UNREALCANVASCLIENT_API FUnrealCanvasParamSpec
{
	/** The canonical key in `node.params`. */
	FString Key;

	EUnrealCanvasParamType Type = EUnrealCanvasParamType::Unknown;

	/** The `type` string exactly as the schema spelled it. Only interesting for Unknown, where it is
	 *  what a client shows the user so a broken schema is identifiable. */
	FString RawType;

	/** As declared. Empty for the types whose label the renderer owns. */
	FString Label;

	/** One-sentence help text, if declared. */
	FString Tooltip;
	FString Placeholder;

	TArray<FUnrealCanvasParamOption> Options;

	TOptional<double> Min;
	TOptional<double> Max;
	TOptional<double> Step;

	TSharedPtr<FJsonValue> Default;

	/** `number` only, and EXPLICIT: nothing is inferred from `step`, because a float param with a
	 *  whole-number step would then be silently rounded. */
	bool bInteger = false;

	/** `select` only: the value must reach the provider as a JSON number even though the control
	 *  deals in strings.
	 *
	 *  Set from the schema's `numeric` flag, and ALSO inferred when every declared option `value`
	 *  is itself a JSON number. The web never needed a flag in that case -- it stores the option's
	 *  native value, so a number-valued option is already a number by the time the transport
	 *  template renders it. The flag exists only for the other spelling, a numeric choice written
	 *  with quoted values. Reading both here is what stops a schema that used the unflagged
	 *  spelling (`genmedia-fal-triposplat`'s `numGaussians`) from reaching the provider quoted. */
	bool bNumericSelect = false;

	/** `textArea` only. 0 when undeclared. */
	int32 Rows = 0;
	int32 MinHeight = 0;

	FUnrealCanvasVisibility Visibility;

	/** Parse one entry. Returns false only when the entry is not an object or declares no `key` --
	 *  an unreadable TYPE still parses (as Unknown), because that must reach the user. */
	static bool Parse(const TSharedPtr<FJsonValue>& Value, FUnrealCanvasParamSpec& Out);

	/** Whether this param's value must be a JSON number on the wire. */
	bool IsNumeric() const;

	/**
	 * The number a numeric control DISPLAYS when the param is unset, which is not always the
	 * declared default: `number` opens at its floor when it declares none, and `seed` declares no
	 * default at all -- -1 (re-roll every run) is its resting value, and resolving it to 0 instead
	 * would pin the seed to a fixed 0. Unset for non-numeric types.
	 */
	TOptional<double> NumericDefault() const;

	bool IsVisible(const FUnrealCanvasVisibilityContext& Context) const;
};

/** Seed value meaning "unset / re-roll every run". Omitted from request bodies by the web's seed
 *  transform, and therefore the value a seed control must show for an unset param. */
constexpr int32 UnrealCanvasSeedRandomSentinel = -1;

namespace UnrealCanvasParamSpec
{
	/** Parse a `params` array, skipping only entries with no key. */
	UNREALCANVASCLIENT_API TArray<FUnrealCanvasParamSpec> ParseArray(const TArray<TSharedPtr<FJsonValue>>& Array);

	/**
	 * Evaluate a gate on its own, for the visibility keys that are NOT on a param spec.
	 *
	 * A service's conditioning PINS carry the same `visibleIf` grammar and the same meaning -- a Luma
	 * model exposes `start_frame` only in `generate` mode -- so the evaluator has to be reachable
	 * without a `FUnrealCanvasParamSpec` wrapped around it. `FUnrealCanvasParamSpec::IsVisible` is now this
	 * function applied to the spec's own gate, rather than a second copy of the recursion: two
	 * readings of one grammar is precisely how a pin ends up hidden on a rule a param is shown by.
	 */
	UNREALCANVASCLIENT_API bool Evaluate(const FUnrealCanvasVisibility& Visibility, const FUnrealCanvasVisibilityContext& Context);

	/**
	 * Params for visibility evaluation: a select/toggle sitting at its default is NOT written to
	 * `node.params` until the user changes it, so a `paramEquals` gate on such a param would read
	 * undefined and hide a control that should be showing. Fills DECLARED defaults only.
	 */
	UNREALCANVASCLIENT_API TSharedPtr<FJsonObject> FillDefaults(
		const TArray<FUnrealCanvasParamSpec>& Specs,
		const TSharedPtr<FJsonObject>& Params);

	/** The specs a client should actually render, in declaration order. */
	UNREALCANVASCLIENT_API TArray<FUnrealCanvasParamSpec> FilterVisible(
		const TArray<FUnrealCanvasParamSpec>& Specs,
		const FUnrealCanvasVisibilityContext& Context);

	/** JS `===` on two JSON values: same type and same value, no coercion. Null and null are equal;
	 *  a missing value (null pointer) equals nothing, including null -- `undefined === null` is false. */
	UNREALCANVASCLIENT_API bool Matches(const TSharedPtr<FJsonValue>& A, const TSharedPtr<FJsonValue>& B);

	/** Type name for logs and test failures. */
	UNREALCANVASCLIENT_API const TCHAR* ToString(EUnrealCanvasParamType Type);

	/**
	 * The family root of a pin a variadic port minted (`referenceImages_2` -> `referenceImages`), or
	 * empty for a pin that is not one.
	 *
	 * Mirrors `VARIADIC_PIN_RE = /^(.+?)_(\d+)$/` in the web's `lib/nodes/variadicPins.ts`. The lazy
	 * first group plus the end anchor makes it "the LAST underscore followed by digits to the end",
	 * which is what is implemented here -- `image_2_10` roots at `image_2`, not at `image`.
	 *
	 * Needed because the web has TWO builders of the connected-pin set and they disagree: its details
	 * panel passes plain pin names, its adapters pass names plus family roots. A gate names a PORT, and
	 * a wired port shows up in the document only as its minted pins, so the roots are what make
	 * `anyPinConnected` true for a variadic port -- which is why this side takes the superset. A
	 * superset can only reveal a param the run would accept, never hide one.
	 */
	UNREALCANVASCLIENT_API FString VariadicFamilyRoot(const FString& PinName);

	/**
	 * A spec for a param NOTHING declares, inferred from the value sitting there. False when the value
	 * cannot yield an editor at all.
	 *
	 * The last resort, and it exists because a details panel that renders only declared params renders
	 * a Text Input entirely read-only: a `textInput` has no `serviceCategory`, so no schema declares
	 * `markdown`, `mode`, `fontSize` or `color`, and the user's own text becomes a static label. The
	 * caller is expected to prefer a resolved spec (`UnrealCanvasPinControlSpec::ResolveEditorSpec`, which
	 * knows placeholders, bounds and option lists) and to fall back here only for the remainder.
	 *
	 * Two decisions worth keeping:
	 *  - a number infers as a FLOAT (`bInteger = false`). The alternative -- integer when the value has
	 *    no fractional part -- would put a float param that happens to sit at `1` behind a spinner that
	 *    rounds every subsequent edit. Nothing is lost by being wide: UE's JSON writer prints a whole
	 *    double as `14` (`JsonPrintPolicy.h`'s `%.17g`), and JS has one number type, so the document
	 *    reads identically to the web either way.
	 *  - array / object / null return FALSE rather than an `Unknown` spec. `SUnrealCanvasParamControl` renders
	 *    Unknown as a read-only row that appends "-- unrecognised type ''", which would accuse the
	 *    document of a defect it does not have; the caller's existing read-only row is the honest
	 *    presentation for a value this build cannot edit.
	 */
	UNREALCANVASCLIENT_API bool InferSpecFromValue(
		const FString& Key,
		const TSharedPtr<FJsonValue>& Value,
		FUnrealCanvasParamSpec& Out);
}
