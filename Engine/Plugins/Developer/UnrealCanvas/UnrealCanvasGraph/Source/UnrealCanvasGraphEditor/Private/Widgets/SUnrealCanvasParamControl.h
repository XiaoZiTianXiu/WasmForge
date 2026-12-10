// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UnrealCanvasParamSpec.h"
#include "Styling/SlateColor.h"
#include "Widgets/SCompoundWidget.h"

class FJsonObject;
class FJsonValue;

/**
 * Shared vocabulary for showing a param's value as a user reads it.
 *
 * Lives beside the control rather than inside the details panel because two surfaces ask the same
 * question -- the panel, for params it renders read-only, and the control, for the text a combo box
 * or a tooltip shows. A second copy would drift on exactly the details that make it worth having
 * (whole numbers printing whole, an option's label standing in for its value, Auto reading as Auto).
 */
namespace UnrealCanvasParamDisplay
{
	/** Amber. Every "this is legal but you should know about it" value in the Unreal Canvas panels. */
	extern const FSlateColor WarningColor;

	/** Long values are truncated in place and carried whole in the tooltip: a prompt is routinely
	 *  hundreds of characters, and one param must not push the rest of a panel off screen. */
	FText Truncate(const FString& Value);

	/** A JSON value as a user would read it. Numbers that are whole print whole -- a `count` of 4
	 *  rendered as "4.0" reads like a different type than the one the document holds. */
	FString JsonValueToString(const TSharedPtr<FJsonValue>& Value);

	/** The option label for a value, or the value itself when no option claims it. */
	FString LabelForOption(const FUnrealCanvasParamSpec& Spec, const FString& Value);

	/**
	 * The value a control OPENS at: the document's value if it has one, else what the spec resolves
	 * to. Null only when the param is genuinely unset and the spec declares nothing.
	 *
	 * NumericDefault first, and not just Spec.Default: `number` opens at its floor when it declares
	 * none, and `seed` declares no default at all -- -1 is its resting value, and falling through to
	 * "unset" would hide the fact that a run re-rolls it.
	 */
	TSharedPtr<FJsonValue> ResolveValue(
		const FUnrealCanvasParamSpec& Spec, const TSharedPtr<FJsonObject>& Params, bool& bOutIsDefault);

	/** ResolveValue, formatted for display. */
	FString FormatParamValue(
		const FUnrealCanvasParamSpec& Spec, const TSharedPtr<FJsonObject>& Params, bool& bOutIsDefault);
}

/**
 * How a control reads and writes the one param it edits.
 *
 * A pair of functions rather than a pointer to the node, and that is the whole design. The graph is
 * rebuilt from scratch on every navigation and on every late-arriving fact (the kind manifest, the
 * service registry, the storage roots), so a widget holding a `UUnrealCanvasBoardGraphNode*` would be
 * holding a node from a graph that no longer exists -- the same reason FUnrealCanvasNodeSelected carries
 * no node pointer either. Two closures bound by whoever built the control keep the widget ignorant
 * of documents, save queues and transactions, which is also what lets a workflow face tile reuse it
 * with a completely different write path underneath.
 */
struct FUnrealCanvasParamBinding
{
	/** The document's value for this key right now, or null when the key is absent. */
	TFunction<TSharedPtr<FJsonValue>()> Get;

	/** Write the value, or clear the key when the pointer is null. True when the document changed. */
	TFunction<bool(const TSharedPtr<FJsonValue>&)> Set;

	bool IsValid() const { return static_cast<bool>(Get) && static_cast<bool>(Set); }
};

/**
 * One editable parameter, as the control its ParamSpec asks for.
 *
 * The whole point of the class: which widget a param gets is decided by its **declared type**, never
 * by the node kind or the model that declared it. A new provider schema with a `select` gets a
 * dropdown here with no code change, which is the same capability-not-identity rule the rest of
 * Unreal Canvas is built on -- and the reason the details panel and a workflow face tile can share this
 * instead of growing two dispatch tables that agree until they don't.
 *
 * Every control commits on a **completed** interaction (a chosen option, a committed text edit, a
 * released spinner), never per keystroke or per drag frame. Not a nicety: each commit opens an undo
 * transaction and schedules a canvas write, so a per-keystroke control would put one transaction per
 * character in the buffer and make Ctrl+Z useless on a prompt.
 *
 * A control that cannot be written (a lossily-loaded canvas, a multi-selection) renders **disabled
 * rather than absent**. A panel that silently swaps a dropdown for a text row when the document is
 * read-only teaches the user that the dropdown was never there.
 */
class SUnrealCanvasParamControl : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SUnrealCanvasParamControl)
		: _bEditable(true)
	{}
		SLATE_ARGUMENT(FUnrealCanvasParamSpec, Spec)
		SLATE_ARGUMENT(FUnrealCanvasParamBinding, Binding)
		SLATE_ARGUMENT(bool, bEditable)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	/**
	 * Which control a spec resolves to: `select`, `number`, `toggle`, `text`, `textArea`, `seed`, or
	 * `readOnly`.
	 *
	 * Static and published on the debug channel, because it is the fact a check actually needs and
	 * the one a widget query cannot answer: a dropdown showing "1024x1024" and a text box showing
	 * "1024x1024" have the same text, so every value assertion passes either way. This is the same
	 * argument that made `canvas.writes` necessary for the write path.
	 */
	static FString ControlKindFor(const FUnrealCanvasParamSpec& Spec);

	/**
	 * Exactly the options a select will offer, in the order it will offer them.
	 *
	 * Static and shared for the same reason ControlKindFor is: BuildSelect uses it to fill the combo,
	 * and the details panel's debug channel uses it to publish what the combo holds. The list is not
	 * simply `Spec.Options` -- a stored value no option claims earns a synthetic entry at the FRONT,
	 * which shifts every index after it. A harness clicking option #2 and a channel that thought the
	 * list started at `Spec.Options[0]` would disagree by one exactly when the interesting case
	 * (a param left behind by a model switch) is on screen.
	 */
	static TArray<FUnrealCanvasParamOption> OptionsFor(const FUnrealCanvasParamSpec& Spec, const TSharedPtr<FJsonValue>& Current);

private:
	TSharedRef<SWidget> BuildControl();

	/**
	 * The widget `UnrealCanvas.Param.<key>` should name, when that is not the one the builder returned.
	 *
	 * A builder is free to wrap its input for layout -- `BuildText` puts an `SBox` around the
	 * multiline box to give it a minimum height -- and the wrapper is what gets returned. Tagging the
	 * wrapper makes the harness's second witness useless exactly where it is worth the most: a gate
	 * asking "is this param a textarea or a text box" was told `SBox`, which is neither, and would
	 * have been told `SBox` just as readily by a control that wrapped nothing at all. So a builder
	 * that wraps nominates the widget the tag belongs on, and `BuildControl` prefers it.
	 */
	TSharedPtr<SWidget> TagTarget;

	TSharedRef<SWidget> BuildSelect();
	TSharedRef<SWidget> BuildToggle();
	TSharedRef<SWidget> BuildNumber();
	TSharedRef<SWidget> BuildSeed();
	TSharedRef<SWidget> BuildText(bool bMultiLine);
	TSharedRef<SWidget> BuildReadOnly();

	/** The value the control displays: the document's, or what the spec opens at. */
	TSharedPtr<FJsonValue> CurrentValue() const;

	/** Commit, if there is anywhere to commit to. Returns whether the document changed. */
	bool Commit(const TSharedPtr<FJsonValue>& Value);

	// ── select ───────────────────────────────────────────────────────────────
	/** Built once at construction, so the combo's item list is stable for its lifetime. Includes a
	 *  synthetic entry for a stored value no option claims -- see BuildSelect. */
	TArray<TSharedPtr<FUnrealCanvasParamOption>> Options;
	TSharedPtr<FUnrealCanvasParamOption> FindOption(const FString& Value) const;
	FText SelectedOptionLabel() const;

	// ── numeric ──────────────────────────────────────────────────────────────
	/** What the spinner shows mid-drag, before the value is committed. Unset when not interacting.
	 *  Without it the spinner would snap back to the document's value on every frame of a drag. */
	TOptional<double> PendingNumber;
	double NumberValue() const;
	void OnNumberChanged(double NewValue);
	void OnNumberCommitted(double NewValue, ETextCommit::Type CommitType);
	/** The JSON a numeric commit writes: integer specs round, everything else writes what it got. */
	TSharedPtr<FJsonValue> MakeNumberValue(double Number) const;

	// ── text ─────────────────────────────────────────────────────────────────
	FText TextValue() const;
	void OnTextCommitted(const FText& NewText, ETextCommit::Type CommitType);

	FUnrealCanvasParamSpec Spec;
	FUnrealCanvasParamBinding Binding;
	bool bEditable = true;
};
