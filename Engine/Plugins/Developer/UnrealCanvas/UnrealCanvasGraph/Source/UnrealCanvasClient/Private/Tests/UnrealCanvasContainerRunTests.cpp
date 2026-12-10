// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasContainerRun.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "HAL/FileManager.h"
#include "UnrealCanvasBoardDoc.h"
#include "UnrealCanvasNodeKindManifest.h"
#include "UnrealCanvasResultCache.h"
#include "UnrealCanvasRunPlan.h"
#include "UnrealCanvasTestFlags.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Tests/UnrealCanvasTestContainer.h"
#include "Tests/UnrealCanvasTestManifest.h"

/**
 * Running a node whose contents are another canvas -- checked with no server and no editor.
 *
 * Every decision UnrealCanvasContainerRun makes is a decision about a document, which is why the module
 * is shaped as pure functions in the first place. The failure modes here are all quiet ones, and
 * that is what earns them a suite:
 *
 *  - **Targeting the wrong nodes** runs a subgraph's middle and calls it finished, or runs nothing
 *    at all on a canvas visibly full of work.
 *  - **Keying the outputs wrong** produces a container whose downstream wires resolve to nothing --
 *    a run that succeeded, cost money, and delivered its result to a name nobody reads.
 *  - **Appending snapshots instead of refreshing them** mints duplicate version ids, and the web's
 *    own snapshot cleanup deletes the canvas a removed version names, so the second run would arm a
 *    delete of the live child canvas. Nothing about that is visible until it happens.
 *  - **Reporting a run container as empty** makes FUnrealCanvasRunPlan re-run the entire subtree under
 *    whatever the user pressed Run on, which is the expensive one and the one that already nearly
 *    shipped: a snapshot's `files` array is empty in all 252 corpus snapshots, so the ordinary
 *    file-shaped "has content" test says no about every subgraph that has ever run.
 */
namespace UnrealCanvasContainerRunTest
{
	using UnrealCanvasTest::FMemoryContainer;

	/**
	 * Two runnable kinds and two that are not, plus the two container kinds.
	 *
	 * The container kinds carry NO `serviceCategory` -- that is the whole point of them, and it is
	 * what makes "runnable" a question about the document rather than about the manifest. If a
	 * fixture gave `subgraph` a service category the suite would pass while asserting nothing.
	 */
	const FString ContainerManifest = UnrealCanvasTest::AtCurrentSchemaVersion(TEXT(R"JSON(
{
  "schemaVersion": 1,
  "generator": "test fixture",
  "categories": ["Input", "Generate", "Organize"],
  "dataTypes": [
    { "name": "image", "color": "#4B94E8" },
    { "name": "text",  "color": "#EE6AB9" }
  ],
  "compatibility": {
    "wiring":     { "image": ["image"], "text": ["text"] },
    "suggestion": { "image": ["image"], "text": ["text"] },
    "bundleRule": "bothBundlesAndExactElementType",
    "objectRefCovariance": "sourceChainMustContainTargetLeaf"
  },
  "kinds": [
    {
      "kind": "textInput", "label": "Text Input", "color": "#fde68a", "category": "Input",
      "name": "Text Input",
      "pins": [ { "name": "text", "dataType": "text", "direction": "output" } ],
      "params": { "text": "" }
    },
    {
      "kind": "imageGenerator", "label": "Image Generator", "color": "#7cb9e8", "category": "Generate",
      "name": "Image Generator",
      "serviceCategory": "image-generator",
      "modelParamKey": "modelId",
      "pins": [
        { "name": "prompt",  "dataType": "text",  "direction": "input" },
        { "name": "Image[]", "dataType": "image", "direction": "input", "bundle": true },
        { "name": "image",   "dataType": "image", "direction": "output" }
      ],
      "params": { "modelId": "fixture-image" }
    },
    {
      "kind": "textGenerator", "label": "Text Generator", "color": "#7cb9e8", "category": "Generate",
      "name": "Text Generator",
      "serviceCategory": "llm",
      "modelParamKey": "modelId",
      "pins": [
        { "name": "prompt", "dataType": "text", "direction": "input" },
        { "name": "text",   "dataType": "text", "direction": "output" }
      ],
      "params": { "modelId": "fixture-llm" }
    },
    {
      "kind": "canvasInput", "label": "Canvas Input", "color": "#a3a3a3", "category": "Organize",
      "name": "Input",
      "pins": [ { "name": "value", "dataType": "any", "direction": "output" } ],
      "params": {}
    },
    {
      "kind": "canvasOutput", "label": "Canvas Output", "color": "#a3a3a3", "category": "Organize",
      "name": "Output",
      "pins": [ { "name": "value", "dataType": "any", "direction": "input" } ],
      "params": {}
    },
    {
      "kind": "subgraph", "label": "Subgraph", "color": "#c4b5fd", "category": "Organize",
      "name": "Subgraph",
      "pins": [],
      "params": {}
    },
    {
      "kind": "workflow", "label": "Workflow", "color": "#c4b5fd", "category": "Organize",
      "name": "Workflow",
      "pins": [],
      "params": {}
    }
  ]
}
)JSON"));

	/**
	 * The inside of a container.
	 *
	 *     in ──► gen1 ──► gen2 ──► out2      (out2 is at x=900)
	 *              └────► out1               (out1 is at x=400, so it sorts FIRST)
	 *     loose ─────────────────────────    (runnable, feeds nothing: a second sink)
	 *     note ──► gen1                       (not runnable: never a sink, never a target)
	 *     out3                                (an output pin nobody wired: counted, not recorded)
	 *
	 * `gen1` is deliberately NOT a sink even though it feeds an output node, because `canvasOutput`
	 * is not runnable and so consumes nothing -- that is the rule that makes "sinks" subsume the
	 * web's two separately-spelled cases, and it only holds if a canvasOutput node genuinely fails
	 * the runnable test. `gen2` and `loose` are the sinks.
	 */
	const TCHAR* const ChildCanvas = TEXT(R"JSON(
{
  "schemaVersion": 1,
  "id": "cnv-child",
  "nodes": [
    {
      "id": "in", "kind": "canvasInput", "name": "Source Image",
      "position": { "x": 0, "y": 0 },
      "pins": [ { "id": "p-parent-in", "name": "value", "dataType": "image", "direction": "output" } ]
    },
    {
      "id": "note", "kind": "textInput", "name": "Style",
      "position": { "x": 0, "y": 200 },
      "params": { "text": "painterly" },
      "pins": [ { "id": "p-note-out", "name": "text", "dataType": "text", "direction": "output" } ]
    },
    {
      "id": "gen1", "kind": "imageGenerator", "name": "Pass One",
      "position": { "x": 300, "y": 0 },
      "params": { "modelId": "fixture-image", "prompt": "one" },
      "pins": [
        { "id": "p-g1-prompt", "name": "prompt",  "dataType": "text",  "direction": "input" },
        { "id": "p-g1-ref",    "name": "Image[]", "dataType": "image", "direction": "input", "bundle": true },
        { "id": "p-g1-out",    "name": "image",   "dataType": "image", "direction": "output" }
      ],
      "versions": [
        {
          "id": "v-g1", "type": "result", "active": true,
          "metadata": { "_outputValues": { "image": "one is done.png" } }
        }
      ]
    },
    {
      "id": "gen2", "kind": "textGenerator", "name": "Describe",
      "position": { "x": 600, "y": 0 },
      "params": { "modelId": "fixture-llm", "prompt": "two" },
      "pins": [
        { "id": "p-g2-prompt", "name": "prompt", "dataType": "text", "direction": "input" },
        { "id": "p-g2-out",    "name": "text",   "dataType": "text", "direction": "output" }
      ],
      "versions": [
        {
          "id": "v-g2", "type": "result", "active": true,
          "metadata": { "_outputValues": { "text": "a tabby, mid-stretch" } }
        }
      ]
    },
    {
      "id": "loose", "kind": "imageGenerator", "name": "Unwired",
      "position": { "x": 300, "y": 400 },
      "params": { "modelId": "fixture-image", "prompt": "loose" },
      "pins": [ { "id": "p-loose-out", "name": "image", "dataType": "image", "direction": "output" } ]
    },
    {
      "id": "out1", "kind": "canvasOutput", "name": "Picture",
      "position": { "x": 400, "y": 0 },
      "pins": [ { "id": "p-parent-outA", "name": "value", "dataType": "image", "direction": "input" } ]
    },
    {
      "id": "out2", "kind": "canvasOutput", "name": "Caption",
      "position": { "x": 900, "y": 0 },
      "pins": [ { "id": "p-child-only", "name": "childName", "dataType": "text", "direction": "input" } ]
    },
    {
      "id": "out3", "kind": "canvasOutput", "name": "Never Wired",
      "position": { "x": 900, "y": 400 },
      "pins": [ { "id": "p-parent-outC", "name": "value", "dataType": "text", "direction": "input" } ]
    }
  ],
  "edges": [
    { "id": "e1", "sourceNodeId": "in",   "sourcePinId": "p-parent-in", "targetNodeId": "gen1", "targetPinId": "p-g1-ref" },
    { "id": "e2", "sourceNodeId": "note", "sourcePinId": "p-note-out",  "targetNodeId": "gen1", "targetPinId": "p-g1-prompt" },
    { "id": "e3", "sourceNodeId": "gen1", "sourcePinId": "p-g1-out",    "targetNodeId": "out1", "targetPinId": "p-parent-outA" },
    { "id": "e4", "sourceNodeId": "gen1", "sourcePinId": "p-g1-out",    "targetNodeId": "gen2", "targetPinId": "p-g2-prompt" },
    { "id": "e5", "sourceNodeId": "gen2", "sourcePinId": "p-g2-out",    "targetNodeId": "out2", "targetPinId": "p-child-only" }
  ]
}
)JSON");

	/**
	 * The canvas the container sits on.
	 *
	 *     feeder ──► box ──► consumer
	 *
	 * `box` declares one input pin (id `p-parent-in`, matching the child's `canvasInput` OUTPUT pin
	 * -- that shared id is the whole external-input mechanism) and two output pins. `Picture` matches
	 * the child's `out1` pin by ID and so renames the key; the child's `out2` pin matches nothing on
	 * the parent and falls back to its own name.
	 *
	 * `emptyBox` points at nothing: a container-shaped node that is not a container.
	 */
	const TCHAR* const ParentCanvas = TEXT(R"JSON(
{
  "schemaVersion": 1,
  "id": "cnv-parent",
  "nodes": [
    {
      "id": "feeder", "kind": "textInput", "name": "Subject",
      "position": { "x": 0, "y": 0 },
      "params": { "text": "a cat on a windowsill" },
      "pins": [ { "id": "p-feed-out", "name": "text", "dataType": "text", "direction": "output" } ]
    },
    {
      "id": "dry", "kind": "imageGenerator", "name": "Never Run",
      "position": { "x": 0, "y": 200 },
      "params": { "modelId": "fixture-image", "prompt": "nothing yet" },
      "pins": [ { "id": "p-dry-out", "name": "image", "dataType": "image", "direction": "output" } ]
    },
    {
      "id": "box", "kind": "subgraph", "name": "The Subgraph",
      "position": { "x": 300, "y": 0 },
      "params": { "subgraphId": "cnv-child" },
      "pins": [
        { "id": "p-parent-in",   "name": "value",   "dataType": "text",  "direction": "input" },
        { "id": "p-parent-outA", "name": "Picture", "dataType": "image", "direction": "output" },
        { "id": "p-parent-outC", "name": "Spare",   "dataType": "text",  "direction": "output" }
      ]
    },
    {
      "id": "emptyBox", "kind": "subgraph", "name": "Points At Nothing",
      "position": { "x": 300, "y": 400 },
      "params": {},
      "pins": []
    },
    {
      "id": "consumer", "kind": "imageGenerator", "name": "After",
      "position": { "x": 700, "y": 0 },
      "params": { "modelId": "fixture-image", "prompt": "after" },
      "pins": [
        { "id": "p-con-ref", "name": "Image[]", "dataType": "image", "direction": "input", "bundle": true },
        { "id": "p-con-out", "name": "image",   "dataType": "image", "direction": "output" }
      ]
    }
  ],
  "edges": [
    { "id": "pe1", "sourceNodeId": "feeder", "sourcePinId": "p-feed-out",    "targetNodeId": "box",      "targetPinId": "p-parent-in" },
    { "id": "pe2", "sourceNodeId": "box",    "sourcePinId": "p-parent-outA", "targetNodeId": "consumer", "targetPinId": "p-con-ref" }
  ]
}
)JSON");

	FUnrealCanvasNodeKindManifest MakeManifest(FAutomationTestBase& Test)
	{
		FUnrealCanvasNodeKindManifest Manifest;
		FText Error;
		if (!Manifest.ParseFromJson(ContainerManifest, Error))
		{
			Test.AddError(FString::Printf(TEXT("fixture manifest did not parse: %s"), *Error.ToString()));
		}
		return Manifest;
	}

	TSharedRef<FUnrealCanvasBoardDoc> LoadDoc(FAutomationTestBase& Test, const TCHAR* Json, const TCHAR* CanvasId)
	{
		const TSharedRef<FMemoryContainer> Container = MakeShared<FMemoryContainer>(FString(Json), FString(CanvasId));
		const TSharedRef<FUnrealCanvasBoardDoc> Doc = MakeShared<FUnrealCanvasBoardDoc>(Container);

		FText Error;
		if (!Doc->Load(Error))
		{
			Test.AddError(FString::Printf(TEXT("fixture canvas '%s' did not load: %s"), CanvasId, *Error.ToString()));
		}
		return Doc;
	}

	FString Join(TArray<FString> Ids)
	{
		// Sorted, because "which nodes" is a set and an assertion that also pins document order would
		// fail for a reason that is not the rule under test.
		Ids.Sort();
		return FString::Join(Ids, TEXT(","));
	}

	/** The versions array of one node, as objects. */
	TArray<TSharedPtr<FJsonObject>> VersionsOf(const FUnrealCanvasBoardDoc& Doc, const TCHAR* NodeId)
	{
		TArray<TSharedPtr<FJsonObject>> Out;

		const TSharedPtr<FJsonObject> Node = Doc.FindNodeById(NodeId);
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (!Node.IsValid() || !Node->TryGetArrayField(TEXT("versions"), Values) || !Values)
		{
			return Out;
		}

		for (const TSharedPtr<FJsonValue>& Value : *Values)
		{
			const TSharedPtr<FJsonObject>* Entry = nullptr;
			if (Value.IsValid() && Value->TryGetObject(Entry) && Entry)
			{
				Out.Add(*Entry);
			}
		}
		return Out;
	}

	/** A version's `metadata._outputValues` block, or null. */
	TSharedPtr<FJsonObject> OutputValuesOf(const TSharedPtr<FJsonObject>& Version)
	{
		const TSharedPtr<FJsonObject>* Metadata = nullptr;
		const TSharedPtr<FJsonObject>* Values = nullptr;
		if (!Version.IsValid()
			|| !Version->TryGetObjectField(TEXT("metadata"), Metadata) || !Metadata
			|| !(*Metadata)->TryGetObjectField(TEXT("_outputValues"), Values) || !Values)
		{
			return nullptr;
		}
		return *Values;
	}

	/**
	 * One string out of an object, or empty.
	 *
	 * Assertions here read one key at a time rather than comparing a flattened dump, because the
	 * flattened form has to be sorted to be stable and **FString's comparison is case-insensitive** --
	 * so `Picture` and `childName` sort in an order that looks wrong to anyone reading the expectation,
	 * and an assertion nobody can check by eye is one that gets "fixed" to match whatever it printed.
	 */
	FString ValueOf(const TSharedPtr<FJsonObject>& Object, const TCHAR* Key)
	{
		FString Value;
		if (Object.IsValid())
		{
			Object->TryGetStringField(Key, Value);
		}
		return Value;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasContainerRunTargetsTest, "UnrealCanvas.ContainerRun.Targets", UnrealCanvasTest::Flags)

bool FUnrealCanvasContainerRunTargetsTest::RunTest(const FString&)
{
	using namespace UnrealCanvasContainerRunTest;

	const FUnrealCanvasNodeKindManifest Manifest = MakeManifest(*this);
	const TSharedRef<FUnrealCanvasBoardDoc> Child = LoadDoc(*this, ChildCanvas, TEXT("cnv-child"));
	const TSharedRef<FUnrealCanvasBoardDoc> Parent = LoadDoc(*this, ParentCanvas, TEXT("cnv-parent"));

	// A container is a node that points at a canvas, and nothing else is.
	TestTrue(TEXT("a subgraph node with params.subgraphId is a container"),
		UnrealCanvasContainerRun::IsContainer(Parent->FindNodeById(TEXT("box"))));
	TestFalse(TEXT("a subgraph node pointing at nothing is not"),
		UnrealCanvasContainerRun::IsContainer(Parent->FindNodeById(TEXT("emptyBox"))));
	TestFalse(TEXT("a generator is not"),
		UnrealCanvasContainerRun::IsContainer(Parent->FindNodeById(TEXT("consumer"))));
	TestFalse(TEXT("and neither is nothing at all"),
		UnrealCanvasContainerRun::IsContainer(nullptr));

	// The sinks, and only the sinks. `gen1` is excluded despite feeding an output node, which is the
	// assertion that a canvasOutput consumes nothing; `note` is excluded for not being runnable at
	// all; `loose` is included because a runnable node with no runnable consumer is a sink whether or
	// not anyone wired it to an output.
	const TArray<FString> Targets = UnrealCanvasContainerRun::ResolveTargets(*Child, Manifest);
	TestEqual(TEXT("targets are the runnable sinks"), Join(Targets), TEXT("gen2,loose"));

	// An empty canvas, and a canvas of nothing but inputs. Both are "nothing to run" and the caller
	// says so; inventing an error here would make an empty subgraph a failure rather than a no-op.
	const TSharedRef<FUnrealCanvasBoardDoc> Bare = LoadDoc(*this,
		TEXT(R"JSON({ "schemaVersion": 1, "id": "cnv-bare", "nodes": [
			{ "id": "only", "kind": "canvasInput", "pins": [] } ], "edges": [] })JSON"),
		TEXT("cnv-bare"));
	TestEqual(TEXT("a canvas of nothing but inputs has no targets"),
		UnrealCanvasContainerRun::ResolveTargets(*Bare, Manifest).Num(), 0);

	// A nested container counts as runnable, which is the whole of what makes containers nest: the
	// sink of a subgraph can be another subgraph, and it gets targeted like anything else. Note the
	// inner box is a sink here and `gen` is not, because the box consumes it.
	const TSharedRef<FUnrealCanvasBoardDoc> Nested = LoadDoc(*this,
		TEXT(R"JSON({ "schemaVersion": 1, "id": "cnv-nested", "nodes": [
			{ "id": "gen", "kind": "imageGenerator", "params": {}, "pins": [
				{ "id": "p-gen-out", "name": "image", "dataType": "image", "direction": "output" } ] },
			{ "id": "innerBox", "kind": "subgraph", "params": { "subgraphId": "cnv-deeper" }, "pins": [
				{ "id": "p-ib-in", "name": "value", "dataType": "image", "direction": "input" } ] } ],
			"edges": [
			{ "id": "e1", "sourceNodeId": "gen", "sourcePinId": "p-gen-out", "targetNodeId": "innerBox", "targetPinId": "p-ib-in" } ] })JSON"),
		TEXT("cnv-nested"));
	TestEqual(TEXT("a nested container is a runnable sink, and consumes its upstream"),
		Join(UnrealCanvasContainerRun::ResolveTargets(*Nested, Manifest)), TEXT("innerBox"));

	// Everything feeds something: a cycle. Returning "nothing to run" about a canvas visibly full of
	// work would strand the user; handing all of them to the planner lets IT name the loop.
	const TSharedRef<FUnrealCanvasBoardDoc> Cyclic = LoadDoc(*this,
		TEXT(R"JSON({ "schemaVersion": 1, "id": "cnv-cyc", "nodes": [
			{ "id": "a", "kind": "imageGenerator", "params": {}, "pins": [
				{ "id": "p-a-in", "name": "Image[]", "dataType": "image", "direction": "input", "bundle": true },
				{ "id": "p-a-out", "name": "image", "dataType": "image", "direction": "output" } ] },
			{ "id": "b", "kind": "imageGenerator", "params": {}, "pins": [
				{ "id": "p-b-in", "name": "Image[]", "dataType": "image", "direction": "input", "bundle": true },
				{ "id": "p-b-out", "name": "image", "dataType": "image", "direction": "output" } ] } ],
			"edges": [
			{ "id": "e1", "sourceNodeId": "a", "sourcePinId": "p-a-out", "targetNodeId": "b", "targetPinId": "p-b-in" },
			{ "id": "e2", "sourceNodeId": "b", "sourcePinId": "p-b-out", "targetNodeId": "a", "targetPinId": "p-a-in" } ] })JSON"),
		TEXT("cnv-cyc"));
	TestEqual(TEXT("a cycle yields every runnable node rather than none"),
		Join(UnrealCanvasContainerRun::ResolveTargets(*Cyclic, Manifest)), TEXT("a,b"));

	// ...and the planner is the one that refuses it, which is what the fallback above is for.
	FUnrealCanvasRunPlan Plan;
	FText PlanError;
	TestFalse(TEXT("and the planner then names the cycle"),
		FUnrealCanvasRunPlan::Build(*Cyclic, TEXT("cnv-cyc"),
			UnrealCanvasContainerRun::ResolveTargets(*Cyclic, Manifest), Manifest, FUnrealCanvasResultCache(), Plan, PlanError));
	AddInfo(FString::Printf(TEXT("cycle refusal reads: %s"), *PlanError.ToString()));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasContainerRunOutputsTest, "UnrealCanvas.ContainerRun.Outputs", UnrealCanvasTest::Flags)

bool FUnrealCanvasContainerRunOutputsTest::RunTest(const FString&)
{
	using namespace UnrealCanvasContainerRunTest;

	const TSharedRef<FUnrealCanvasBoardDoc> Child = LoadDoc(*this, ChildCanvas, TEXT("cnv-child"));
	const TSharedRef<FUnrealCanvasBoardDoc> Parent = LoadDoc(*this, ParentCanvas, TEXT("cnv-parent"));

	// Unconfigured deliberately: every value this fixture resolves is text, which is the one thing a
	// wire can carry without a blob on disk. A file-valued output is FUnrealCanvasNodeResult's business and
	// is tested there; mixing the two here would make a failure ambiguous between the two layers.
	const FUnrealCanvasResultCache Cache;

	const UnrealCanvasContainerRun::FContainerOutputs Outputs =
		UnrealCanvasContainerRun::CollectOutputs(Parent->FindNodeById(TEXT("box")), *Child, TEXT("cnv-child"), Cache);

	// Three output pins across three canvasOutput nodes -- including the one nobody wired, which is
	// counted so a caller can say "ran, but this output is not connected" rather than reporting a
	// container with an unwired output as a container with no outputs.
	TestEqual(TEXT("every output pin is walked, wired or not"), Outputs.NumOutputsSeen, 3);

	// `p-parent-outA` matches the parent's pin by ID, so the key is the PARENT's name for it
	// ("Picture"), not the child's ("value") -- that rename is what a wire out of the container looks
	// the value up by.
	TestEqual(TEXT("an output matched by id is keyed by the PARENT's name for it"),
		ValueOf(Outputs.OutputValues, TEXT("Picture")), TEXT("one is done.png"));
	TestFalse(TEXT("and not by the child's"), Outputs.OutputValues->HasField(TEXT("value")));

	// `p-child-only` matches no parent pin and keeps its own name.
	TestEqual(TEXT("an output with no parent pin falls back to the child pin's name"),
		ValueOf(Outputs.OutputValues, TEXT("childName")), TEXT("a tabby, mid-stretch"));

	// `p-parent-outC` matches a parent pin ("Spare") but has no incoming edge, so it is counted above
	// and recorded nowhere: an empty entry would satisfy a downstream lookup and hand a generator a
	// blank input rather than letting the refusal name the real problem.
	TestFalse(TEXT("an unwired output is not recorded empty"), Outputs.OutputValues->HasField(TEXT("Spare")));
	TestEqual(TEXT("so exactly two outputs are recorded"), Outputs.OutputValues->Values.Num(), 2);

	// A container whose child produced nothing at all: an empty block, not a missing one. The caller
	// distinguishes that from "no outputs" using NumOutputsSeen, and HasRecordedOutputs refuses to
	// reuse it -- see the Reuse test.
	const TSharedRef<FUnrealCanvasBoardDoc> Silent = LoadDoc(*this,
		TEXT(R"JSON({ "schemaVersion": 1, "id": "cnv-silent", "nodes": [
			{ "id": "out", "kind": "canvasOutput", "position": { "x": 0, "y": 0 }, "pins": [
				{ "id": "p-out", "name": "value", "dataType": "text", "direction": "input" } ] } ],
			"edges": [] })JSON"),
		TEXT("cnv-silent"));

	const UnrealCanvasContainerRun::FContainerOutputs None =
		UnrealCanvasContainerRun::CollectOutputs(Parent->FindNodeById(TEXT("box")), *Silent, TEXT("cnv-silent"), Cache);
	TestEqual(TEXT("an unwired output is seen"), None.NumOutputsSeen, 1);
	TestTrue(TEXT("and produces an empty block rather than a null one"), None.OutputValues.IsValid());
	TestEqual(TEXT("with nothing in it"), None.OutputValues->Values.Num(), 0);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasContainerRunSnapshotTest, "UnrealCanvas.ContainerRun.Snapshot", UnrealCanvasTest::Flags)

bool FUnrealCanvasContainerRunSnapshotTest::RunTest(const FString&)
{
	using namespace UnrealCanvasContainerRunTest;

	const TSharedRef<FUnrealCanvasBoardDoc> Child = LoadDoc(*this, ChildCanvas, TEXT("cnv-child"));
	const TSharedRef<FUnrealCanvasBoardDoc> Parent = LoadDoc(*this, ParentCanvas, TEXT("cnv-parent"));
	const FUnrealCanvasResultCache Cache;

	// A container that has just failed, so the status clearing has something to clear.
	{
		const TSharedPtr<FJsonObject> Box = Parent->FindNodeById(TEXT("box"));
		Box->SetStringField(TEXT("status"), TEXT("error"));
		Box->SetStringField(TEXT("errorMessage"), TEXT("the provider said no"));
		Box->SetNumberField(TEXT("progress"), 0.4);
		Box->SetStringField(TEXT("statusMessage"), TEXT("Generating..."));
	}

	const UnrealCanvasContainerRun::FContainerOutputs First =
		UnrealCanvasContainerRun::CollectOutputs(Parent->FindNodeById(TEXT("box")), *Child, TEXT("cnv-child"), Cache);

	FText Error;
	TestTrue(TEXT("the first run records a snapshot"),
		UnrealCanvasContainerRun::WriteSnapshotVersion(*Parent, TEXT("box"), TEXT("cnv-child"), First, Error));

	{
		const TArray<TSharedPtr<FJsonObject>> Versions = VersionsOf(*Parent, TEXT("box"));
		TestEqual(TEXT("exactly one version"), Versions.Num(), 1);

		if (Versions.Num() == 1)
		{
			FString Type, Id, CanvasId;
			Versions[0]->TryGetStringField(TEXT("type"), Type);
			Versions[0]->TryGetStringField(TEXT("id"), Id);
			Versions[0]->TryGetStringField(TEXT("canvasId"), CanvasId);

			TestEqual(TEXT("of type snapshot"), Type, TEXT("snapshot"));
			TestEqual(TEXT("whose id is the child canvas id"), Id, TEXT("cnv-child"));
			TestEqual(TEXT("as is its canvasId -- they agree in all 252 corpus snapshots"), CanvasId, TEXT("cnv-child"));

			// Empty `files`, which is the shape that makes the ordinary "has content" test say no. It is
			// asserted rather than merely tolerated because HasRecordedOutputs exists entirely to work
			// around it, and a day when snapshots start carrying files is a day that function is wrong.
			const TArray<TSharedPtr<FJsonValue>>* Files = nullptr;
			TestTrue(TEXT("carrying a files array"), Versions[0]->TryGetArrayField(TEXT("files"), Files));
			TestEqual(TEXT("that is empty"), Files ? Files->Num() : -1, 0);

			const TSharedPtr<FJsonObject>* Metadata = nullptr;
			if (Versions[0]->TryGetObjectField(TEXT("metadata"), Metadata) && Metadata)
			{
				FString Subgraph, Snapshot;
				(*Metadata)->TryGetStringField(TEXT("subgraphId"), Subgraph);
				(*Metadata)->TryGetStringField(TEXT("_snapshotCanvasId"), Snapshot);
				TestEqual(TEXT("metadata.subgraphId names the child"), Subgraph, TEXT("cnv-child"));
				TestEqual(TEXT("and so does metadata._snapshotCanvasId"), Snapshot, TEXT("cnv-child"));

				// Not written, and that is a decision rather than an omission: `_exposedResults` exists
				// because a CLONED child no longer holds the run's results, and running in place leaves
				// them exactly where both UIs' faces look for them.
				TestFalse(TEXT("and _exposedResults is deliberately absent"),
					(*Metadata)->HasField(TEXT("_exposedResults")));
			}
			else
			{
				AddError(TEXT("the snapshot has no metadata block"));
			}

			const TSharedPtr<FJsonObject> Recorded = OutputValuesOf(Versions[0]);
			TestEqual(TEXT("the outputs are on it"), ValueOf(Recorded, TEXT("Picture")), TEXT("one is done.png"));
			TestEqual(TEXT("both of them"), ValueOf(Recorded, TEXT("childName")), TEXT("a tabby, mid-stretch"));
		}

		const TSharedPtr<FJsonObject> Box = Parent->FindNodeById(TEXT("box"));
		double ActiveIndex = -1.0;
		Box->TryGetNumberField(TEXT("activeVersionIndex"), ActiveIndex);
		TestEqual(TEXT("and it is the active version"), (int32)ActiveIndex, 0);

		// The last run's failure is cleared, or the node stays red under a result it just produced.
		FString Status;
		Box->TryGetStringField(TEXT("status"), Status);
		TestEqual(TEXT("the status is reset"), Status, TEXT("idle"));
		TestFalse(TEXT("the error message is gone"), Box->HasField(TEXT("errorMessage")));
		TestFalse(TEXT("as is the progress"), Box->HasField(TEXT("progress")));
		TestFalse(TEXT("and the status message"), Box->HasField(TEXT("statusMessage")));
	}

	// The second run REFRESHES rather than appends. Appending would mint a second version with the
	// same id, and the web's snapshot cleanup deletes the canvas a removed version names -- so a
	// duplicate would arm a delete of the live child canvas out from under the container.
	{
		UnrealCanvasContainerRun::FContainerOutputs Second;
		Second.OutputValues = MakeShared<FJsonObject>();
		Second.OutputValues->SetStringField(TEXT("Picture"), TEXT("second run.png"));

		TestTrue(TEXT("the second run writes"),
			UnrealCanvasContainerRun::WriteSnapshotVersion(*Parent, TEXT("box"), TEXT("cnv-child"), Second, Error));

		const TArray<TSharedPtr<FJsonObject>> Versions = VersionsOf(*Parent, TEXT("box"));
		TestEqual(TEXT("and there is still exactly one version"), Versions.Num(), 1);
		if (Versions.Num() == 1)
		{
			TestEqual(TEXT("holding the new outputs"),
				ValueOf(OutputValuesOf(Versions[0]), TEXT("Picture")), TEXT("second run.png"));
			TestFalse(TEXT("and none of the old ones"),
				OutputValuesOf(Versions[0])->HasField(TEXT("childName")));
		}
	}

	// A DIFFERENT child canvas on the same node does append, because it is a different result rather
	// than a re-run of the same one. This is the case a re-pointed container hits.
	{
		UnrealCanvasContainerRun::FContainerOutputs Other;
		Other.OutputValues = MakeShared<FJsonObject>();
		Other.OutputValues->SetStringField(TEXT("Picture"), TEXT("elsewhere.png"));

		TestTrue(TEXT("a snapshot of another canvas writes"),
			UnrealCanvasContainerRun::WriteSnapshotVersion(*Parent, TEXT("box"), TEXT("cnv-other"), Other, Error));

		const TArray<TSharedPtr<FJsonObject>> Versions = VersionsOf(*Parent, TEXT("box"));
		TestEqual(TEXT("and appends rather than replacing"), Versions.Num(), 2);

		const TSharedPtr<FJsonObject> Box = Parent->FindNodeById(TEXT("box"));
		double ActiveIndex = -1.0;
		Box->TryGetNumberField(TEXT("activeVersionIndex"), ActiveIndex);
		TestEqual(TEXT("the new one being active"), (int32)ActiveIndex, 1);
	}

	// Refusals, both with something to show a user.
	TestFalse(TEXT("a node that is gone is refused"),
		UnrealCanvasContainerRun::WriteSnapshotVersion(*Parent, TEXT("no-such-node"), TEXT("cnv-child"), First, Error));
	TestFalse(TEXT("and says why"), Error.IsEmpty());
	TestFalse(TEXT("a container pointing at nothing is refused"),
		UnrealCanvasContainerRun::WriteSnapshotVersion(*Parent, TEXT("box"), FString(), First, Error));
	TestFalse(TEXT("and says why"), Error.IsEmpty());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasContainerRunReuseTest, "UnrealCanvas.ContainerRun.Reuse", UnrealCanvasTest::Flags)

bool FUnrealCanvasContainerRunReuseTest::RunTest(const FString&)
{
	using namespace UnrealCanvasContainerRunTest;

	const FUnrealCanvasNodeKindManifest Manifest = MakeManifest(*this);
	const TSharedRef<FUnrealCanvasBoardDoc> Parent = LoadDoc(*this, ParentCanvas, TEXT("cnv-parent"));
	const FUnrealCanvasResultCache Cache;

	const TSharedPtr<FJsonObject> Box = Parent->FindNodeById(TEXT("box"));

	// A container that has never run.
	TestFalse(TEXT("a container with no versions has recorded nothing"),
		UnrealCanvasContainerRun::HasRecordedOutputs(Box));

	// The plan, before any run: the container is a step, and so is the generator downstream of it.
	// This is the assertion that a container is planned at all -- the manifest says it has no service
	// category, and a planner that believed the manifest would leave every subgraph inert.
	{
		FUnrealCanvasRunPlan Plan;
		FText PlanError;
		TestTrue(TEXT("a chain through a container plans"),
			FUnrealCanvasRunPlan::Build(*Parent, TEXT("cnv-parent"), { TEXT("consumer") }, Manifest, Cache, Plan, PlanError));

		TArray<FString> StepIds;
		bool bContainerStepKnowsItsChild = false;
		for (const FUnrealCanvasRunStep& Step : Plan.Steps)
		{
			StepIds.Add(Step.NodeId);
			if (Step.NodeId == TEXT("box"))
			{
				bContainerStepKnowsItsChild = Step.bIsContainer && Step.ChildCanvasId == TEXT("cnv-child");
			}
		}
		TestEqual(TEXT("and pulls the container in ahead of its consumer"), Join(StepIds), TEXT("box,consumer"));

		// Read once, from the document the plan was built against. An edit between plan and dispatch
		// would otherwise leave one half calling a service and the other waiting on a canvas.
		TestTrue(TEXT("the container step carries its child canvas id"), bContainerStepKnowsItsChild);
	}

	// Now it has run -- and produced nothing. An empty `_outputValues` block is NOT reusable: the
	// block is written whether or not anything came out, and reusing it would feed the next node an
	// input it does not have.
	{
		UnrealCanvasContainerRun::FContainerOutputs Empty;
		Empty.OutputValues = MakeShared<FJsonObject>();

		FText Error;
		UnrealCanvasContainerRun::WriteSnapshotVersion(*Parent, TEXT("box"), TEXT("cnv-child"), Empty, Error);
		TestFalse(TEXT("a snapshot with an empty _outputValues is not a result"),
			UnrealCanvasContainerRun::HasRecordedOutputs(Parent->FindNodeById(TEXT("box"))));
	}

	// And now with something in it.
	{
		UnrealCanvasContainerRun::FContainerOutputs Real;
		Real.OutputValues = MakeShared<FJsonObject>();
		Real.OutputValues->SetStringField(TEXT("Picture"), TEXT("a result.png"));

		FText Error;
		UnrealCanvasContainerRun::WriteSnapshotVersion(*Parent, TEXT("box"), TEXT("cnv-child"), Real, Error);
		TestTrue(TEXT("a snapshot with outputs is"),
			UnrealCanvasContainerRun::HasRecordedOutputs(Parent->FindNodeById(TEXT("box"))));
	}

	// THE expensive bug, asserted directly. With outputs recorded, a Run on the downstream node must
	// REUSE the container rather than re-running the whole canvas inside it. `files` is empty on every
	// snapshot, so the ordinary content test says "nothing here" and the planner would schedule the
	// container, which recurses and re-runs its entire subtree -- minutes and a provider bill, for a
	// result that was already sitting on the node.
	{
		FUnrealCanvasRunPlan Plan;
		FText PlanError;
		TestTrue(TEXT("a chain downstream of a run container plans"),
			FUnrealCanvasRunPlan::Build(*Parent, TEXT("cnv-parent"), { TEXT("consumer") }, Manifest, Cache, Plan, PlanError));

		TArray<FString> StepIds;
		for (const FUnrealCanvasRunStep& Step : Plan.Steps)
		{
			StepIds.Add(Step.NodeId);
		}
		TestEqual(TEXT("and the container is NOT re-run"), Join(StepIds), TEXT("consumer"));

		TArray<FString> ReusedIds;
		for (const FUnrealCanvasRunPlanNote& Note : Plan.Reused)
		{
			ReusedIds.Add(Note.NodeId);
		}
		TestEqual(TEXT("it is reused"), Join(ReusedIds), TEXT("box"));
	}

	// A `result` version is not a snapshot, whatever it carries. A container's result lives in a
	// snapshot and nowhere else, and accepting any version with outputs would make a stale hand-edited
	// document look like a finished run.
	{
		const TSharedRef<FJsonObject> Metadata = MakeShared<FJsonObject>();
		const TSharedRef<FJsonObject> Values = MakeShared<FJsonObject>();
		Values->SetStringField(TEXT("Picture"), TEXT("not from a snapshot.png"));
		Metadata->SetObjectField(TEXT("_outputValues"), Values);

		const TSharedRef<FJsonObject> Version = MakeShared<FJsonObject>();
		Version->SetStringField(TEXT("id"), TEXT("v-odd"));
		Version->SetStringField(TEXT("type"), TEXT("result"));
		Version->SetObjectField(TEXT("metadata"), Metadata);

		TArray<TSharedPtr<FJsonValue>> Versions;
		Versions.Add(MakeShared<FJsonValueObject>(Version));

		const TSharedRef<FJsonObject> Node = MakeShared<FJsonObject>();
		Node->SetArrayField(TEXT("versions"), Versions);

		TestFalse(TEXT("a result version does not count as a container's recorded outputs"),
			UnrealCanvasContainerRun::HasRecordedOutputs(Node));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasContainerRunExternalInputsTest, "UnrealCanvas.ContainerRun.ExternalInputs", UnrealCanvasTest::Flags)

bool FUnrealCanvasContainerRunExternalInputsTest::RunTest(const FString&)
{
	using namespace UnrealCanvasContainerRunTest;

	const TSharedRef<FUnrealCanvasBoardDoc> Parent = LoadDoc(*this, ParentCanvas, TEXT("cnv-parent"));
	const FUnrealCanvasResultCache Cache;

	const FUnrealCanvasExternalInputs External =
		UnrealCanvasContainerRun::ResolveExternalInputs(*Parent, TEXT("cnv-parent"), TEXT("box"), Cache);

	// Keyed by the CONTAINER's input pin id, which by Unreal Canvas's convention is the same id the child's
	// canvasInput node hands out on its output pin -- so an edge inside the child finds the value with
	// no name match at all. Both container input pins in the reference corpus match that way.
	TestEqual(TEXT("one entry per connected input pin"), External.ByPinId.Num(), 1);
	const FString* Value = External.ByPinId.Find(TEXT("p-parent-in"));
	TestTrue(TEXT("keyed by the container's own pin id"), Value != nullptr);
	if (Value)
	{
		TestEqual(TEXT("carrying what the parent wired in"), *Value, TEXT("a cat on a windowsill"));
	}

	// An input wired to a node that has produced nothing is left OUT rather than mapped to "". An
	// empty entry would satisfy the child's lookup and dispatch a generation with a blank path, so a
	// downstream refusal has to be able to name the real problem.
	{
		const TSharedPtr<FJsonObject> Root = Parent->GetRootMutable();
		const TArray<TSharedPtr<FJsonValue>>* Edges = nullptr;
		Root->TryGetArrayField(TEXT("edges"), Edges);

		TArray<TSharedPtr<FJsonValue>> Rewired = Edges ? *Edges : TArray<TSharedPtr<FJsonValue>>();
		const TSharedRef<FJsonObject> DryEdge = MakeShared<FJsonObject>();
		DryEdge->SetStringField(TEXT("id"), TEXT("pe3"));
		DryEdge->SetStringField(TEXT("sourceNodeId"), TEXT("dry"));
		DryEdge->SetStringField(TEXT("sourcePinId"), TEXT("p-dry-out"));
		DryEdge->SetStringField(TEXT("targetNodeId"), TEXT("box"));
		DryEdge->SetStringField(TEXT("targetPinId"), TEXT("p-dry-target"));
		Rewired.Add(MakeShared<FJsonValueObject>(DryEdge));
		Root->SetArrayField(TEXT("edges"), Rewired);

		const TSharedPtr<FJsonObject> Box = Parent->FindNodeById(TEXT("box"));
		const TArray<TSharedPtr<FJsonValue>>* Pins = nullptr;
		Box->TryGetArrayField(TEXT("pins"), Pins);
		TArray<TSharedPtr<FJsonValue>> WithDry = Pins ? *Pins : TArray<TSharedPtr<FJsonValue>>();
		const TSharedRef<FJsonObject> DryPin = MakeShared<FJsonObject>();
		DryPin->SetStringField(TEXT("id"), TEXT("p-dry-target"));
		DryPin->SetStringField(TEXT("name"), TEXT("unmade"));
		DryPin->SetStringField(TEXT("dataType"), TEXT("image"));
		DryPin->SetStringField(TEXT("direction"), TEXT("input"));
		WithDry.Add(MakeShared<FJsonValueObject>(DryPin));
		Box->SetArrayField(TEXT("pins"), WithDry);

		const FUnrealCanvasExternalInputs Partial =
			UnrealCanvasContainerRun::ResolveExternalInputs(*Parent, TEXT("cnv-parent"), TEXT("box"), Cache);
		TestEqual(TEXT("an input whose upstream has nothing is omitted, not blanked"), Partial.ByPinId.Num(), 1);
		TestFalse(TEXT("specifically the unresolvable one"), Partial.ByPinId.Contains(TEXT("p-dry-target")));
	}

	// A node that is not there resolves to nothing rather than crashing: a container deleted between
	// plan and dispatch is an ordinary race, not a bug to assert against.
	const FUnrealCanvasExternalInputs Gone =
		UnrealCanvasContainerRun::ResolveExternalInputs(*Parent, TEXT("cnv-parent"), TEXT("no-such-node"), Cache);
	TestTrue(TEXT("a node that is gone resolves to nothing"), Gone.IsEmpty());

	return true;
}

/**
 * The shape claims in UnrealCanvasContainerRun's header, measured against the real corpus.
 *
 * Every one of them is a number in a comment somewhere -- `files` empty in all 252 snapshots, `id`
 * equal to `canvasId`, both metadata keys present or both absent, 145 output pins matching by id --
 * and a number in a comment is a claim that was true once. This is what keeps them true, and what
 * would tell us the day the web starts writing a shape this reads differently.
 *
 * Opt-in and self-reporting: a skipped corpus must never look like a passed one.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasContainerRunCorpusTest, "UnrealCanvas.ContainerRun.RealCorpus", UnrealCanvasTest::Flags)

bool FUnrealCanvasContainerRunCorpusTest::RunTest(const FString&)
{
	const FString StorageRoot = FPlatformMisc::GetEnvironmentVariable(TEXT("UNREALCANVAS_STORAGE_ROOT"));
	if (StorageRoot.IsEmpty())
	{
		AddInfo(TEXT("SKIP: set UNREALCANVAS_STORAGE_ROOT to a Unreal Canvas storage root to census the real snapshot corpus."));
		return true;
	}

	const FString CanvasDir = FPaths::Combine(StorageRoot, TEXT("canvases"));
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *FPaths::Combine(CanvasDir, TEXT("*.json")), /*Files*/ true, /*Directories*/ false);
	if (Files.IsEmpty())
	{
		AddInfo(FString::Printf(TEXT("SKIP: no canvases found under '%s'."), *CanvasDir));
		return true;
	}

	int32 Snapshots = 0;
	int32 WithFiles = 0;
	int32 IdMatchesCanvasId = 0;
	int32 BothMetadataKeys = 0;
	int32 OneMetadataKeyOnly = 0;
	int32 WithOutputValues = 0;
	int32 NodesWithTwoSnapshotsOfOneCanvas = 0;
	TArray<FString> Duplicates;

	for (const FString& File : Files)
	{
		FString Json;
		if (!FFileHelper::LoadFileToString(Json, *FPaths::Combine(CanvasDir, File)))
		{
			continue;
		}

		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
		{
			continue;
		}

		const TArray<TSharedPtr<FJsonValue>>* Nodes = nullptr;
		if (!Root->TryGetArrayField(TEXT("nodes"), Nodes) || !Nodes)
		{
			continue;
		}

		for (const TSharedPtr<FJsonValue>& NodeValue : *Nodes)
		{
			const TSharedPtr<FJsonObject>* NodeRef = nullptr;
			if (!NodeValue.IsValid() || !NodeValue->TryGetObject(NodeRef) || !NodeRef)
			{
				continue;
			}

			const TArray<TSharedPtr<FJsonValue>>* Versions = nullptr;
			if (!(*NodeRef)->TryGetArrayField(TEXT("versions"), Versions) || !Versions)
			{
				continue;
			}

			TMap<FString, int32> SnapshotsByCanvas;

			for (const TSharedPtr<FJsonValue>& VersionValue : *Versions)
			{
				const TSharedPtr<FJsonObject>* VersionRef = nullptr;
				if (!VersionValue.IsValid() || !VersionValue->TryGetObject(VersionRef) || !VersionRef)
				{
					continue;
				}

				FString Type;
				if (!(*VersionRef)->TryGetStringField(TEXT("type"), Type) || Type != TEXT("snapshot"))
				{
					continue;
				}

				++Snapshots;

				FString Id, CanvasId;
				(*VersionRef)->TryGetStringField(TEXT("id"), Id);
				(*VersionRef)->TryGetStringField(TEXT("canvasId"), CanvasId);
				if (!Id.IsEmpty() && Id == CanvasId)
				{
					++IdMatchesCanvasId;
				}
				if (!CanvasId.IsEmpty())
				{
					++SnapshotsByCanvas.FindOrAdd(CanvasId);
				}

				const TArray<TSharedPtr<FJsonValue>>* SnapshotFiles = nullptr;
				if ((*VersionRef)->TryGetArrayField(TEXT("files"), SnapshotFiles) && SnapshotFiles && SnapshotFiles->Num() > 0)
				{
					++WithFiles;
				}

				const TSharedPtr<FJsonObject>* Metadata = nullptr;
				if (!(*VersionRef)->TryGetObjectField(TEXT("metadata"), Metadata) || !Metadata)
				{
					continue;
				}

				const bool bSubgraph = (*Metadata)->HasField(TEXT("subgraphId"));
				const bool bSnapshotCanvas = (*Metadata)->HasField(TEXT("_snapshotCanvasId"));
				if (bSubgraph && bSnapshotCanvas)
				{
					++BothMetadataKeys;
				}
				else if (bSubgraph || bSnapshotCanvas)
				{
					++OneMetadataKeyOnly;
				}

				const TSharedPtr<FJsonObject>* OutputValues = nullptr;
				if ((*Metadata)->TryGetObjectField(TEXT("_outputValues"), OutputValues) && OutputValues
					&& (*OutputValues)->Values.Num() > 0)
				{
					++WithOutputValues;
				}
			}

			for (const TPair<FString, int32>& Pair : SnapshotsByCanvas)
			{
				if (Pair.Value > 1)
				{
					++NodesWithTwoSnapshotsOfOneCanvas;

					FString NodeId;
					(*NodeRef)->TryGetStringField(TEXT("id"), NodeId);
					Duplicates.Add(FString::Printf(TEXT("%s node %s: %d snapshots of child canvas %s"),
						*FPaths::GetBaseFilename(File), *NodeId, Pair.Value, *Pair.Key));
				}
			}
		}
	}

	if (Snapshots == 0)
	{
		AddInfo(FString::Printf(TEXT("SKIP: swept %d canvases and found no snapshot versions."), Files.Num()));
		return true;
	}

	AddInfo(FString::Printf(
		TEXT("swept %d canvases: %d snapshots, %d with a non-empty files array, %d whose id == canvasId, ")
		TEXT("%d carrying both metadata keys (%d carrying only one), %d with non-empty _outputValues, ")
		TEXT("%d nodes carrying two snapshots of one canvas."),
		Files.Num(), Snapshots, WithFiles, IdMatchesCanvasId,
		BothMetadataKeys, OneMetadataKeyOnly, WithOutputValues, NodesWithTwoSnapshotsOfOneCanvas));

	// The claim WriteSnapshotVersion is built on, and the one HasRecordedOutputs exists because of.
	TestEqual(TEXT("no snapshot in the corpus carries files -- which is why a file-shaped content test "
		"reports every run subgraph as empty"), WithFiles, 0);

	TestEqual(TEXT("every snapshot's id is its canvasId"), IdMatchesCanvasId, Snapshots);

	// If this ever fails, the two keys have drifted apart in the web and writing both is no longer
	// reproducing a shape it produces.
	TestEqual(TEXT("no snapshot carries one of the two canvas-id metadata keys without the other"),
		OneMetadataKeyOnly, 0);

	// Refresh-in-place produces one snapshot per child canvas per node, which is the shape this editor
	// is responsible for and which UnrealCanvas.ContainerRun.Snapshot asserts outright. The corpus is a
	// different question -- other people's documents -- so this WARNS rather than failing.
	//
	// It found one on the first run, and it is worth keeping visible: a subgraph node carrying TWO
	// snapshot versions with the same `id` (which for a snapshot is the child canvas id). Deleting
	// either one arms the web's snapshot cleanup against a canvas the survivor still points at. A hard
	// assertion here would leave the suite permanently red over a document this editor did not write
	// and cannot fix, which is the fastest way to teach everyone to ignore it.
	for (const FString& Duplicate : Duplicates)
	{
		AddWarning(FString::Printf(
			TEXT("two snapshots name one child canvas, so removing either arms a delete of the canvas the ")
			TEXT("other still points at -- %s"), *Duplicate));
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
