// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "UnrealCanvasParamSpec.h"
#include "Widgets/SUnrealCanvasGraphView.h"

class SVerticalBox;

/**
 * What the selected node IS: its identity, the model it dispatches to, the parameters that model
 * accepts with the values this node holds, and the pins the graph drew.
 *
 * Schema-driven, from GET /api/services/registry and nothing else -- there is no second endpoint for
 * field definitions, and `/api/services/meta-schema` is a different artifact entirely (the JSON-Schema
 * used to AUTHOR a service schema; a panel fetching it would render the shape of the schema file
 * rather than the fields of a model). The kind manifest supplies the two facts the registry cannot:
 * which registry category a kind's model comes from, and which param key holds the model id -- and
 * that key is NOT uniform across kinds, so it is the one thing a details panel must never guess.
 *
 * PARAMS AND THE MODEL ARE BOTH EDITABLE, and the model is a param -- it commits through the same
 * FUnrealCanvasNodeSelected::CommitParam, under the same transaction, built by the same BuildParamControl.
 * That is not a shortcut: the key it writes is the kind manifest's ModelParamKey, which is exactly
 * what makes a second, bespoke model widget unnecessary and a second set of numeric/undo/rebuild
 * rules impossible.
 *
 * What a model write does that a param write does not is RE-DERIVE THE NODE'S INPUT PINS, because a
 * generator's pin surface is a property of the schema its model names and not of its kind. The
 * document layer owns that (UnrealCanvasSchemaPins plans it, the graph node applies it) and it happens
 * inside the commit's own transaction, so the switch and the pins it caused are one Ctrl+Z. A wired
 * pin the new model does not declare is KEPT rather than silently disconnected.
 *
 * The alternatives list below the picker predates it and is kept on purpose, collapsed: a Slate combo
 * has no optgroup and no disabled rows, so the picker flattens approval status into a label suffix,
 * and the list is where the category can still be read whole.
 *
 * Editability is read from ONE place: whether CommitParam is bound. The graph view binds it only for
 * a single node on a live, writable canvas, so a lossily-loaded document disables every control here
 * without this file knowing what "lossily loaded" means.
 *
 * Every value is tagged for the automation harness (`UnrealCanvas.Details.*`), because a panel whose
 * correctness can only be judged by looking at it is a panel nothing can regression-test.
 */
class SUnrealCanvasDetailsPanel : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SUnrealCanvasDetailsPanel) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	/** Describe this selection. Safe with an empty one -- 0 and >1 selected are distinct states and
	 *  both say so, rather than leaving the previous node's details on screen. */
	void SetSelection(const FUnrealCanvasNodeSelected& InSelection);

private:
	/** Rebuild the whole read-out from Selection. Cheap enough to do wholesale: a details panel is a
	 *  few dozen text rows, and rebuilding removes the entire class of "this row still shows the last
	 *  node's value because its update path was missed". */
	void Rebuild();

	/** Kick the registry fetch, and rebuild when it lands -- a node selected before the registry
	 *  arrives would otherwise stay described as if it had no schema. */
	void FetchRegistry();

	TSharedRef<SWidget> BuildNodeSection() const;

	/** Empty widget when the kind declares no service category -- a text node has no model, and a
	 *  section reading "Model: none" would imply it should have had one. */
	/** Non-const because the Model row is a real picker now, and a picker is a BuildParamControl. */
	TSharedRef<SWidget> BuildModelSection();

	/** Not const, unlike its siblings: the param controls capture a weak pointer back here so a commit
	 *  can queue a rebuild, and SharedThis in a const method yields a pointer to const. */
	TSharedRef<SWidget> BuildParamSection();
	TSharedRef<SWidget> BuildPinSection() const;

	/** One editable control for one declared param, bound to the document through CommitParam. */
	TSharedRef<SWidget> BuildParamControl(const FUnrealCanvasParamSpec& Spec);

	/**
	 * Rebuild on the next tick.
	 *
	 * Never inline from a control's own callback. A commit can change which params are visible (a
	 * `visibleIf` gate keyed on the param just written), so the rebuild destroys the widget tree the
	 * callback is running inside -- and destroying a combo box from within its own OnSelectionChanged
	 * is a crash, not a leak. One tick of latency buys the entire class of problem away.
	 */
	void RequestRebuild();
	EActiveTimerReturnType RebuildOnTick(double InCurrentTime, float InDeltaTime);

	/**
	 * Publish what this panel is showing on the `details` debug channel.
	 *
	 * The control KIND is the fact worth publishing and the one a widget query cannot answer: a
	 * dropdown reading "1024x1024" and a text box reading "1024x1024" have identical text, so an
	 * assertion about the value passes either way and the user's actual complaint -- "workflows show a
	 * text field instead of a selection dropdown" -- would stay invisible to every check we have. Same
	 * argument that made FUnrealCanvasBoardSaveQueue count its writes.
	 */
	void PublishDebugState(const FString& Event) const;

	/** The pin NAMES `anyPinConnected` gates evaluate against: every wired input, plus the variadic
	 *  family root of each -- see UnrealCanvasParamSpec::VariadicFamilyRoot for why the roots belong here. */
	TSet<FString> BuildConnectedPinNames() const;

	/** Where the sections are mounted, so the scroll box and chrome survive a selection change. */
	TSharedPtr<SVerticalBox> Content;

	FUnrealCanvasNodeSelected Selection;

	/** Empty while the registry is loading or once it has loaded; otherwise why it is not here. Kept
	 *  because "no model information" and "no registry" look identical on screen and are not the same
	 *  problem. */
	FText RegistryError;
	bool bRegistryPending = true;

	/** A rebuild is already queued for the next tick; further commits in the same frame fold into it. */
	bool bRebuildQueued = false;

	/** What the last BuildParamSection actually put on screen, for the debug channel. Recorded there
	 *  rather than re-derived here, so the published state cannot describe a panel that was never
	 *  built -- which is the failure mode of every debug read-out that recomputes its own answer. */
	TArray<FUnrealCanvasParamSpec> RenderedSpecs;
	int32 RenderedHiddenCount = 0;
	FString RenderedModelId;

	/**
	 * What the Model row says and what kind of row it is.
	 *
	 * Recorded for the same reason the param rows publish `control`: the row became a combo box, and a
	 * widget query returns the empty string for a combo, so every check that read the Model row off the
	 * screen started passing nothing rather than failing loudly. The label is the panel's own display
	 * string, and `bRenderedModelPicker` is the one fact no value assertion can reach -- "the user can
	 * actually change this", which is the entire substance of the report this row was rebuilt for.
	 */
	FString RenderedModelLabel;
	bool bRenderedModelKnown = false;
	bool bRenderedModelPicker = false;

	/**
	 * The spec the Model combo was built from, kept so the debug channel can publish the SAME option
	 * list the popup will show -- from the same OptionsFor call, not a re-derivation.
	 *
	 * Index agreement is the whole reason. The popup tags its rows `UnrealCanvas.ParamOption.<key>.<index>`,
	 * and a harness clicks row N and then asserts on the value the channel published at N. If the two
	 * lists were computed separately they would diverge the first time OptionsFor synthesised its
	 * "not offered by this model" entry into one of them -- and the harness would go on passing, having
	 * quietly tested a different model than the one it named.
	 */
	FUnrealCanvasParamSpec RenderedModelSpec;
};
