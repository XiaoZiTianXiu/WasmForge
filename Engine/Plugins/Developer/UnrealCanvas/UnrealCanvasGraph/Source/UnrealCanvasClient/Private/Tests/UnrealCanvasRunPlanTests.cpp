// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasRunPlan.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "HAL/FileManager.h"
#include "UnrealCanvasBoardContainer.h"
#include "UnrealCanvasBoardDoc.h"
#include "UnrealCanvasNodeKindManifest.h"
#include "UnrealCanvasResultCache.h"
#include "UnrealCanvasTestFlags.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Tests/UnrealCanvasTestContainer.h"
#include "Tests/UnrealCanvasTestManifest.h"

/**
 * What order a graph has to run in, and what it is allowed to skip -- checked with no server.
 *
 * The planner is a pure function for the same reason FUnrealCanvasRunRequest is: the decisions worth
 * getting right here are decisions about a document, and a rule that can only be checked by running
 * four generations is a rule nobody checks twice.
 *
 * The failure mode is not a crash. It is a chain that looks like it worked: a node dispatched before
 * the input it needs exists (so it generates from a stale image, or refuses in a way the user reads
 * as a server problem), an upstream re-run that nobody asked for and that costs four minutes and a
 * provider bill, or a cycle that leaves the editor waiting forever on a node whose turn will never
 * come. Every assertion below is one of those.
 */
namespace UnrealCanvasRunPlanTest
{
	/**
	 * Four kinds and nothing else: one that is not service-backed, and three that are, so a chain can
	 * cross a category and so there is a runnable kind whose output is *text* rather than a file.
	 * Runnability is read from `serviceCategory` and from nothing else, so that is the only field
	 * these have to differ in.
	 */
	const FString PlanManifest = UnrealCanvasTest::AtCurrentSchemaVersion(TEXT(R"JSON(
{
  "schemaVersion": 1,
  "generator": "test fixture",
  "categories": ["Input", "Generate"],
  "dataTypes": [
    { "name": "image", "color": "#4B94E8" },
    { "name": "mesh",  "color": "#E8B44B" },
    { "name": "text",  "color": "#EE6AB9" }
  ],
  "compatibility": {
    "wiring":     { "image": ["image"], "mesh": ["mesh"], "text": ["text"] },
    "suggestion": { "image": ["image"], "mesh": ["mesh"], "text": ["text"] },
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
      "kind": "meshGenerator", "label": "Mesh Generator", "color": "#7cb9e8", "category": "Generate",
      "name": "Mesh Generator",
      "serviceCategory": "mesh-generator",
      "modelParamKey": "modelId",
      "pins": [
        { "name": "image", "dataType": "image", "direction": "input" },
        { "name": "mesh",  "dataType": "mesh",  "direction": "output" }
      ],
      "params": { "modelId": "fixture-mesh" }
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
    }
  ]
}
)JSON"));

	/**
	 * The graph, with `{{IMAGE}}` standing in for a file the test writes to disk first.
	 *
	 * The substitution is the point rather than an inconvenience. "Already has a result" is
	 * FUnrealCanvasNodeResult::HasContent, and for an image that means a file that **exists** -- a version
	 * naming a blob that has been deleted draws an empty tile in the node body, and a plan that reused
	 * it would send the generator a path to nothing. So the fixture has to put a real byte on a real
	 * disk or it would be asserting the opposite of what it claims.
	 *
	 *     txt ─────────────► imgA ──┬──► imgB ──► meshX
	 *                               │      ▲
	 *     imgDone ──────────────────┴──────┘   (two edges from imgA, one from imgDone)
	 *     empty ───────────────────────────────► meshX
	 *
	 *  - `txt`     carries text in params: content, nothing to run.
	 *  - `imgDone` carries a version naming the real file: content, nothing to run.
	 *  - `imgA`    has produced nothing: must run, and pulls nothing else in, because both its inputs
	 *              are had.
	 *  - `imgB`    has produced nothing: must run, after imgA.
	 *  - `empty`   is a Text Input with an empty string: no content AND no way to make any.
	 *  - `ghost`   is named by an edge into meshX and does not exist in `nodes`.
	 *
	 * **Every generator here carries a `prompt` param, and that is load-bearing.** It is what a real
	 * generator looks like, and the first version of this fixture left it out -- which let the planner
	 * ship with the reuse rule asking `HasContent()`, whose params fallback reports a prompt as the
	 * node's *content*. Every un-run generator on a real canvas therefore looked finished, so the plan
	 * held only the node the user clicked and the chain refused on the input it exists to fetch. The
	 * fixture agreed, because it had been written by someone who already believed the rule. So imgA and
	 * imgB below assert the difference: with a prompt on each, a planner that confuses a node's input
	 * for its output schedules neither of them.
	 */
	const TCHAR* const PlanCanvasTemplate = TEXT(R"JSON(
{
  "schemaVersion": 1,
  "id": "cnv-plan",
  "nodes": [
    {
      "id": "txt", "kind": "textInput", "name": "Prompt",
      "position": { "x": 0, "y": 0 },
      "params": { "text": "a cat" },
      "pins": [ { "id": "p-txt-out", "name": "text", "dataType": "text", "direction": "output" } ]
    },
    {
      "id": "imgDone", "kind": "imageGenerator", "name": "Reference",
      "position": { "x": 0, "y": 200 },
      "params": { "modelId": "fixture-image", "prompt": "a reference cat" },
      "pins": [ { "id": "p-done-out", "name": "image", "dataType": "image", "direction": "output" } ],
      "versions": [
        {
          "id": "v-done", "type": "result", "active": true,
          "metadata": { "_outputValues": { "image": "{{IMAGE}}" } }
        }
      ]
    },
    {
      "id": "imgA", "kind": "imageGenerator", "name": "First Pass",
      "position": { "x": 300, "y": 0 },
      "params": { "modelId": "fixture-image", "prompt": "a cat, first pass" },
      "pins": [
        { "id": "p-a-prompt", "name": "prompt",  "dataType": "text",  "direction": "input" },
        { "id": "p-a-refs",   "name": "Image[]", "dataType": "image", "direction": "input", "bundle": true },
        { "id": "p-a-out",    "name": "image",   "dataType": "image", "direction": "output" }
      ]
    },
    {
      "id": "imgB", "kind": "imageGenerator", "name": "Second Pass",
      "position": { "x": 600, "y": 0 },
      "params": { "modelId": "fixture-image", "prompt": "a cat, second pass" },
      "pins": [
        { "id": "p-b-ref1", "name": "Image[]", "dataType": "image", "direction": "input", "bundle": true },
        { "id": "p-b-ref2", "name": "Image[]", "dataType": "image", "direction": "input", "bundle": true },
        { "id": "p-b-ref3", "name": "Image[]", "dataType": "image", "direction": "input", "bundle": true },
        { "id": "p-b-out",  "name": "image",   "dataType": "image", "direction": "output" }
      ]
    },
    {
      "id": "meshX", "kind": "meshGenerator", "name": "Mesh",
      "position": { "x": 900, "y": 0 },
      "params": { "modelId": "fixture-mesh" },
      "pins": [
        { "id": "p-m-img",   "name": "image",  "dataType": "image", "direction": "input" },
        { "id": "p-m-extra", "name": "prompt", "dataType": "text",  "direction": "input" },
        { "id": "p-m-ghost", "name": "prompt", "dataType": "text",  "direction": "input" },
        { "id": "p-m-out",   "name": "mesh",   "dataType": "mesh",  "direction": "output" }
      ]
    },
    {
      "id": "empty", "kind": "textInput", "name": "Unset Prompt",
      "position": { "x": 600, "y": 300 },
      "params": { "text": "" },
      "pins": [ { "id": "p-empty-out", "name": "text", "dataType": "text", "direction": "output" } ]
    }
  ],
  "edges": [
    { "id": "e1", "sourceNodeId": "txt",     "sourcePinId": "p-txt-out",  "targetNodeId": "imgA",  "targetPinId": "p-a-prompt" },
    { "id": "e2", "sourceNodeId": "imgDone", "sourcePinId": "p-done-out", "targetNodeId": "imgA",  "targetPinId": "p-a-refs" },
    { "id": "e3", "sourceNodeId": "imgA",    "sourcePinId": "p-a-out",    "targetNodeId": "imgB",  "targetPinId": "p-b-ref1" },
    { "id": "e4", "sourceNodeId": "imgA",    "sourcePinId": "p-a-out",    "targetNodeId": "imgB",  "targetPinId": "p-b-ref2" },
    { "id": "e5", "sourceNodeId": "imgDone", "sourcePinId": "p-done-out", "targetNodeId": "imgB",  "targetPinId": "p-b-ref3" },
    { "id": "e6", "sourceNodeId": "imgB",    "sourcePinId": "p-b-out",    "targetNodeId": "meshX", "targetPinId": "p-m-img" },
    { "id": "e7", "sourceNodeId": "empty",   "sourcePinId": "p-empty-out","targetNodeId": "meshX", "targetPinId": "p-m-extra" },
    { "id": "e8", "sourceNodeId": "ghost",   "sourcePinId": "p-ghost-out","targetNodeId": "meshX", "targetPinId": "p-m-ghost" }
  ]
}
)JSON");

	/**
	 * Four upstreams that all report text or a file, wired into one target, differing only in WHERE the
	 * content came from. This is the fixture for the rule the graph above cannot state, because every
	 * node up there is either plainly finished or plainly empty.
	 *
	 *     note ────┐
	 *     llmDone ─┼──► target
	 *     llmAsked ┘
	 *     deadImg ─┘
	 *
	 *  - `note`     is a Text Input: not runnable, so its param IS its output. Reused.
	 *  - `llmDone`  is a Text Generator that ran: its text is in `_outputValues`. Reused -- re-asking a
	 *               model that already answered costs money and changes the answer.
	 *  - `llmAsked` is a Text Generator that has NOT run: the only text on it is the prompt someone
	 *               typed. Must run. Same document shape as `llmDone` to a reader that only asks
	 *               "is there text", which is why provenance has to be recorded rather than inferred.
	 *  - `deadImg`  ran, and the blob its version names has since been deleted. Must run again: the
	 *               alternative is handing the target a path to nothing.
	 */
	const TCHAR* const ContentSourceCanvas = TEXT(R"JSON(
{
  "schemaVersion": 1,
  "id": "cnv-source",
  "nodes": [
    {
      "id": "note", "kind": "textInput", "name": "Note",
      "params": { "text": "keep it painterly" },
      "pins": [ { "id": "p-note-out", "name": "text", "dataType": "text", "direction": "output" } ]
    },
    {
      "id": "llmDone", "kind": "textGenerator", "name": "Described",
      "params": { "modelId": "fixture-llm", "prompt": "describe a cat" },
      "pins": [ { "id": "p-done-out", "name": "text", "dataType": "text", "direction": "output" } ],
      "versions": [
        {
          "id": "v-llm", "type": "result", "active": true,
          "metadata": { "_outputValues": { "text": "a tabby, mid-stretch" } }
        }
      ]
    },
    {
      "id": "llmAsked", "kind": "textGenerator", "name": "Not Yet Asked",
      "params": { "modelId": "fixture-llm", "prompt": "describe a dog" },
      "pins": [ { "id": "p-asked-out", "name": "text", "dataType": "text", "direction": "output" } ]
    },
    {
      "id": "deadImg", "kind": "imageGenerator", "name": "Gone",
      "params": { "modelId": "fixture-image", "prompt": "a cat that was" },
      "pins": [ { "id": "p-dead-out", "name": "image", "dataType": "image", "direction": "output" } ],
      "versions": [
        {
          "id": "v-dead", "type": "result", "active": true,
          "metadata": { "_outputValues": { "image": "D:/nowhere/deleted-by-the-user.png" } }
        }
      ]
    },
    {
      "id": "target", "kind": "imageGenerator", "name": "Target",
      "params": { "modelId": "fixture-image" },
      "pins": [
        { "id": "p-t-p1",  "name": "prompt",  "dataType": "text",  "direction": "input" },
        { "id": "p-t-p2",  "name": "prompt",  "dataType": "text",  "direction": "input" },
        { "id": "p-t-p3",  "name": "prompt",  "dataType": "text",  "direction": "input" },
        { "id": "p-t-ref", "name": "Image[]", "dataType": "image", "direction": "input", "bundle": true },
        { "id": "p-t-out", "name": "image",   "dataType": "image", "direction": "output" }
      ]
    }
  ],
  "edges": [
    { "id": "e1", "sourceNodeId": "note",     "sourcePinId": "p-note-out",  "targetNodeId": "target", "targetPinId": "p-t-p1" },
    { "id": "e2", "sourceNodeId": "llmDone",  "sourcePinId": "p-done-out",  "targetNodeId": "target", "targetPinId": "p-t-p2" },
    { "id": "e3", "sourceNodeId": "llmAsked", "sourcePinId": "p-asked-out", "targetNodeId": "target", "targetPinId": "p-t-p3" },
    { "id": "e4", "sourceNodeId": "deadImg",  "sourcePinId": "p-dead-out",  "targetNodeId": "target", "targetPinId": "p-t-ref" }
  ]
}
)JSON");

	/** A graph that feeds itself: a -> b -> c -> a, with `entry` outside the loop wired into it so a
	 *  walk that starts somewhere legitimate still reaches the cycle. */
	const TCHAR* const CyclicCanvas = TEXT(R"JSON(
{
  "schemaVersion": 1,
  "id": "cnv-cycle",
  "nodes": [
    { "id": "a", "kind": "imageGenerator", "params": {}, "pins": [
        { "id": "p-a-in", "name": "Image[]", "dataType": "image", "direction": "input", "bundle": true },
        { "id": "p-a-out", "name": "image", "dataType": "image", "direction": "output" } ] },
    { "id": "b", "kind": "imageGenerator", "params": {}, "pins": [
        { "id": "p-b-in", "name": "Image[]", "dataType": "image", "direction": "input", "bundle": true },
        { "id": "p-b-out", "name": "image", "dataType": "image", "direction": "output" } ] },
    { "id": "c", "kind": "imageGenerator", "params": {}, "pins": [
        { "id": "p-c-in", "name": "Image[]", "dataType": "image", "direction": "input", "bundle": true },
        { "id": "p-c-out", "name": "image", "dataType": "image", "direction": "output" } ] }
  ],
  "edges": [
    { "id": "e1", "sourceNodeId": "a", "sourcePinId": "p-a-out", "targetNodeId": "b", "targetPinId": "p-b-in" },
    { "id": "e2", "sourceNodeId": "b", "sourcePinId": "p-b-out", "targetNodeId": "c", "targetPinId": "p-c-in" },
    { "id": "e3", "sourceNodeId": "c", "sourcePinId": "p-c-out", "targetNodeId": "a", "targetPinId": "p-a-in" }
  ]
}
)JSON");

	/** A canvas held in a string -- nothing here may touch a disk except the one blob the reuse rule
	 *  is genuinely about. */
	// The in-memory document backend, shared by every headless suite in this module. Was a copy here,
	// and in four other test files; see UnrealCanvasTestContainer.h on why five of them accumulated.
	using UnrealCanvasTest::FMemoryContainer;

	/** Step ids in plan order, as one string, so an ordering assertion reads as one line rather than
	 *  as four index lookups that each pass for the wrong reason when the array is short. */
	FString StepOrder(const FUnrealCanvasRunPlan& Plan)
	{
		TArray<FString> Ids;
		for (const FUnrealCanvasRunStep& Step : Plan.Steps)
		{
			Ids.Add(Step.NodeId);
		}
		return FString::Join(Ids, TEXT(","));
	}

	FString Join(const TArray<FString>& Ids)
	{
		return FString::Join(Ids, TEXT(","));
	}

	FString JoinNotes(const TArray<FUnrealCanvasRunPlanNote>& Notes)
	{
		TArray<FString> Ids;
		for (const FUnrealCanvasRunPlanNote& Note : Notes)
		{
			Ids.Add(Note.NodeId);
		}
		Ids.Sort();
		return FString::Join(Ids, TEXT(","));
	}
}

// ── Planning a chain ─────────────────────────────────────────────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasRunPlanBuildTest, "UnrealCanvas.RunPlan.Build", UnrealCanvasTest::Flags)

bool FUnrealCanvasRunPlanBuildTest::RunTest(const FString&)
{
	using namespace UnrealCanvasRunPlanTest;

	FUnrealCanvasNodeKindManifest Manifest;
	FText Error;
	if (!TestTrue(TEXT("fixture manifest parses"), Manifest.ParseFromJson(PlanManifest, Error)))
	{
		AddError(Error.ToString());
		return false;
	}

	// The one real file, and it has to be real: the reuse rule requires the blob to EXIST, so a fixture
	// that only *named* one would be asserting that a node with a dead reference is reused -- the
	// opposite of the rule. UnrealCanvas.RunPlan.ContentSource takes the other side of that.
	const FString ImagePath = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("UnrealCanvasTests"), TEXT("run-plan-reference.png"));
	if (!TestTrue(TEXT("the reference blob is written"), FFileHelper::SaveStringToFile(TEXT("not really a png"), *ImagePath)))
	{
		return false;
	}
	ON_SCOPE_EXIT
	{
		IFileManager::Get().Delete(*ImagePath);
	};

	FString CanvasJson = PlanCanvasTemplate;
	CanvasJson.ReplaceInline(TEXT("{{IMAGE}}"), *ImagePath.Replace(TEXT("\\"), TEXT("/")));

	FUnrealCanvasBoardDoc Doc(MakeShared<FMemoryContainer>(CanvasJson, FString(TEXT("cnv-plan"))));
	if (!TestTrue(TEXT("fixture canvas parses"), Doc.Load(Error)))
	{
		AddError(Error.ToString());
		return false;
	}

	// Unconfigured, like the run-request tests: every value the fixture depends on is in the document
	// or on the path it names, so a planner that needed the cache to answer would fail all of this.
	const FUnrealCanvasResultCache Cache{};

	// ── One target, one unmet dependency ──
	{
		FUnrealCanvasRunPlan Plan;
		if (!TestTrue(TEXT("imgB plans"),
			FUnrealCanvasRunPlan::Build(Doc, TEXT("cnv-plan"), { TEXT("imgB") }, Manifest, Cache, Plan, Error)))
		{
			AddError(Error.ToString());
			return false;
		}

		// The whole point of the phase: pressing Run on imgB used to refuse, because imgA has no image
		// for it to reference. Now imgA is scheduled first.
		TestEqual(TEXT("dependencies come before dependents"), StepOrder(Plan), TEXT("imgA,imgB"));

		// Said again as its own claim, because it is the one that shipped wrong: imgA holds a prompt and
		// nothing else, and a prompt is what a node is about to make something FROM, never something it
		// has made. A planner that reads it as content schedules neither of these.
		TestFalse(TEXT("a generator holding only a prompt is not treated as finished"),
			JoinNotes(Plan.Reused).Contains(TEXT("imgA")));

		const FUnrealCanvasRunStep* StepB = Plan.FindStep(TEXT("imgB"));
		const FUnrealCanvasRunStep* StepA = Plan.FindStep(TEXT("imgA"));
		if (!TestNotNull(TEXT("imgB is a step"), StepB) || !TestNotNull(TEXT("imgA is a step"), StepA))
		{
			return false;
		}

		// Two edges run from imgA into imgB. It is still ONE thing to wait for -- a dependency counted
		// twice is a step whose readiness test can never be satisfied by a single completion.
		TestEqual(TEXT("a doubly-wired upstream is one dependency"), Join(StepB->DependsOn), TEXT("imgA"));

		// imgDone feeds imgB too, and is NOT a dependency: it has a result, so there is nothing to wait
		// for. Recording it would deadlock the chain on a node that will never report.
		TestFalse(TEXT("a reused upstream is not depended on"), StepB->DependsOn.Contains(TEXT("imgDone")));

		// imgA's own inputs are both had -- text in params, and a version naming a file that exists --
		// so the walk stops there rather than dragging the whole canvas in.
		TestEqual(TEXT("an upstream whose inputs are all had waits for nothing"), Join(StepA->DependsOn), TEXT(""));

		TestTrue(TEXT("the node the user asked for is the target"), StepB->bIsTarget);
		TestFalse(TEXT("the one pulled in to serve it is not"), StepA->bIsTarget);

		TestEqual(TEXT("both nodes that already have content are reused"), JoinNotes(Plan.Reused), TEXT("imgDone,txt"));
		TestEqual(TEXT("and nothing was reported unrunnable"), JoinNotes(Plan.Unrunnable), TEXT(""));

		TestEqual(TEXT("the plan describes itself"), Plan.Describe().ToString(), TEXT("2 to run, 2 reused"));
	}

	// ── Readiness is a filter, not a cursor ──
	{
		FUnrealCanvasRunPlan Plan;
		FUnrealCanvasRunPlan::Build(Doc, TEXT("cnv-plan"), { TEXT("imgB") }, Manifest, Cache, Plan, Error);

		TestEqual(TEXT("only the step with no unmet dependency starts"),
			Join(Plan.ReadySteps(TSet<FString>(), TSet<FString>())), TEXT("imgA"));

		// In flight is not done. Without this the pump would dispatch imgA a second time on the next
		// completion of anything else -- the one bug a cursor-based scheduler cannot have and a
		// filter-based one can.
		TestEqual(TEXT("a step already going is not offered again"),
			Join(Plan.ReadySteps(TSet<FString>(), TSet<FString>{ TEXT("imgA") })), TEXT(""));

		TestEqual(TEXT("finishing the dependency releases the dependent"),
			Join(Plan.ReadySteps(TSet<FString>{ TEXT("imgA") }, TSet<FString>())), TEXT("imgB"));

		TestEqual(TEXT("nothing is left when everything is done"),
			Join(Plan.ReadySteps(TSet<FString>{ TEXT("imgA"), TEXT("imgB") }, TSet<FString>())), TEXT(""));
	}

	// ── A target always runs, even holding a result ──
	{
		FUnrealCanvasRunPlan Plan;
		if (!TestTrue(TEXT("imgDone plans"),
			FUnrealCanvasRunPlan::Build(Doc, TEXT("cnv-plan"), { TEXT("imgDone") }, Manifest, Cache, Plan, Error)))
		{
			AddError(Error.ToString());
			return false;
		}

		// Pressing Run on a node that already has an image means "make me another one". A planner that
		// reused it here would make Run do nothing at all, silently.
		TestEqual(TEXT("a target with a result is still scheduled"), StepOrder(Plan), TEXT("imgDone"));
		TestEqual(TEXT("and is not listed as reused"), JoinNotes(Plan.Reused), TEXT(""));
	}

	// ── Several targets, one of them upstream of another ──
	{
		FUnrealCanvasRunPlan Plan;
		if (!TestTrue(TEXT("imgB and imgA together plan"),
			FUnrealCanvasRunPlan::Build(Doc, TEXT("cnv-plan"), { TEXT("imgB"), TEXT("imgA") }, Manifest, Cache, Plan, Error)))
		{
			AddError(Error.ToString());
			return false;
		}

		// Named second, still ordered first, and scheduled once. Whether a node is a target has to be
		// decided before the walk for this to hold -- otherwise reaching imgA as imgB's upstream first
		// would classify it by the reuse rule and the later target would find it already settled.
		TestEqual(TEXT("selection order does not beat dependency order"), StepOrder(Plan), TEXT("imgA,imgB"));

		const FUnrealCanvasRunStep* StepA = Plan.FindStep(TEXT("imgA"));
		if (TestNotNull(TEXT("imgA is a step"), StepA))
		{
			TestTrue(TEXT("a node named by the user is a target however it was reached"), StepA->bIsTarget);
		}
	}

	// ── Nodes the plan can neither run nor use ──
	{
		FUnrealCanvasRunPlan Plan;
		if (!TestTrue(TEXT("meshX plans"),
			FUnrealCanvasRunPlan::Build(Doc, TEXT("cnv-plan"), { TEXT("meshX") }, Manifest, Cache, Plan, Error)))
		{
			AddError(Error.ToString());
			return false;
		}

		TestEqual(TEXT("the whole chain is ordered"), StepOrder(Plan), TEXT("imgA,imgB,meshX"));

		// An empty Text Input and an edge to a node that is gone. Neither is a reason to refuse the
		// plan: FUnrealCanvasRunRequest::Build owns whether meshX can be built without them, and it says so
		// in better words than a guess made here. Both are reported so the caller can.
		TestEqual(TEXT("what could not be run or used is named"), JoinNotes(Plan.Unrunnable), TEXT("empty,ghost"));

		// One failure, and everything downstream of it is accounted for -- so a stopped chain can say
		// what it abandoned instead of leaving the user to infer it from which nodes stayed grey.
		TestEqual(TEXT("a failure blocks everything downstream, transitively"),
			Join(Plan.BlockedBy(TEXT("imgA"))), TEXT("imgB,meshX"));
		TestEqual(TEXT("and only what is downstream"), Join(Plan.BlockedBy(TEXT("imgB"))), TEXT("meshX"));
		TestEqual(TEXT("a failure at the end blocks nothing"), Join(Plan.BlockedBy(TEXT("meshX"))), TEXT(""));
	}

	return true;
}

// ── Where the content came from ──────────────────────────────────────────────

/**
 * "Has something to show" and "has something to give" are different questions, and the planner is
 * the only caller that has to tell them apart.
 *
 * Everything a node body draws goes through FUnrealCanvasNodeResult, which falls back to the node's own
 * params when no version answered -- deliberately, because a prompt node's param IS its output and
 * without the fallback a canvas of prompts renders as empty boxes. Ask that same object the
 * scheduling question and every generator that has ever been typed into looks finished.
 *
 * The four upstreams below are indistinguishable to a reader that only asks "is there text or a
 * file". Two must be reused, two must run.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasRunPlanContentSourceTest, "UnrealCanvas.RunPlan.ContentSource", UnrealCanvasTest::Flags)

bool FUnrealCanvasRunPlanContentSourceTest::RunTest(const FString&)
{
	using namespace UnrealCanvasRunPlanTest;

	FUnrealCanvasNodeKindManifest Manifest;
	FText Error;
	if (!TestTrue(TEXT("fixture manifest parses"), Manifest.ParseFromJson(PlanManifest, Error)))
	{
		AddError(Error.ToString());
		return false;
	}

	FUnrealCanvasBoardDoc Doc(MakeShared<FMemoryContainer>(FString(ContentSourceCanvas), FString(TEXT("cnv-source"))));
	if (!TestTrue(TEXT("fixture canvas parses"), Doc.Load(Error)))
	{
		AddError(Error.ToString());
		return false;
	}

	// Nothing is configured and nothing is written: the one path this fixture names on disk is named
	// precisely because it is not there.
	const FUnrealCanvasResultCache Cache{};

	FUnrealCanvasRunPlan Plan;
	if (!TestTrue(TEXT("the target plans"),
		FUnrealCanvasRunPlan::Build(Doc, TEXT("cnv-source"), { TEXT("target") }, Manifest, Cache, Plan, Error)))
	{
		AddError(Error.ToString());
		return false;
	}

	// Both unfinished upstreams first, in the order their edges are walked, then the node the user
	// clicked. A planner that reads params as content produces "target" alone here, and the run then
	// refuses on the very inputs it was asked to go and fetch.
	TestEqual(TEXT("only the upstreams that have produced nothing are scheduled"),
		StepOrder(Plan), TEXT("llmAsked,deadImg,target"));

	// A model that has already answered is not asked again -- that costs money and returns a different
	// answer, so a chain that re-ran it would be non-deterministic as well as expensive.
	TestEqual(TEXT("text from a version is content, text from a param is not"),
		JoinNotes(Plan.Reused), TEXT("llmDone,note"));

	const FUnrealCanvasRunStep* Target = Plan.FindStep(TEXT("target"));
	if (TestNotNull(TEXT("the target is a step"), Target))
	{
		// The reused pair must be absent from DependsOn as well as present in Reused: a dependency on a
		// node that will never be dispatched is a chain that waits forever.
		TestEqual(TEXT("the target waits only on what is actually going to run"),
			Join(Target->DependsOn), TEXT("llmAsked,deadImg"));
	}

	// A version naming a blob that has been deleted is not content. FUnrealCanvasNodeResult::Resolve already
	// checks the file is really there; the point here is that the planner honours that answer instead
	// of trusting `versions[]` on its own, because the alternative is sending a path to nothing
	// downstream and blaming the provider for what comes back.
	TestFalse(TEXT("a version whose blob is gone is not reused"),
		JoinNotes(Plan.Reused).Contains(TEXT("deadImg")));

	return true;
}

// ── Refusals ─────────────────────────────────────────────────────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasRunPlanRefusalTest, "UnrealCanvas.RunPlan.Refusals", UnrealCanvasTest::Flags)

bool FUnrealCanvasRunPlanRefusalTest::RunTest(const FString&)
{
	using namespace UnrealCanvasRunPlanTest;

	FUnrealCanvasNodeKindManifest Manifest;
	FText Error;
	if (!TestTrue(TEXT("fixture manifest parses"), Manifest.ParseFromJson(PlanManifest, Error)))
	{
		AddError(Error.ToString());
		return false;
	}

	const FUnrealCanvasResultCache Cache{};

	// ── A graph that feeds itself ──
	{
		FUnrealCanvasBoardDoc Doc(MakeShared<FMemoryContainer>(FString(CyclicCanvas), FString(TEXT("cnv-cycle"))));
		if (!TestTrue(TEXT("cyclic fixture parses"), Doc.Load(Error)))
		{
			AddError(Error.ToString());
			return false;
		}

		FUnrealCanvasRunPlan Plan;
		FText CycleError;
		TestFalse(TEXT("a cycle is refused, not broken"),
			FUnrealCanvasRunPlan::Build(Doc, TEXT("cnv-cycle"), { TEXT("c") }, Manifest, Cache, Plan, CycleError));

		// Refused rather than resolved by dropping an edge, because there is no correct order to pick
		// and running the wrong one silently produces a result generated from a stale input.
		TestEqual(TEXT("and nothing is scheduled"), Plan.NumSteps(), 0);

		// The loop itself, not the fact of one -- otherwise the user is left reading every wire on the
		// canvas. Starting from `c`, the walk descends c -> b -> a and meets c again.
		TestTrue(TEXT("the message names the loop"), CycleError.ToString().Contains(TEXT("c -> b -> a -> c")));
	}

	// ── Targets that are not there ──
	{
		FUnrealCanvasBoardDoc Doc(MakeShared<FMemoryContainer>(FString(CyclicCanvas), FString(TEXT("cnv-cycle"))));
		Doc.Load(Error);

		FUnrealCanvasRunPlan Plan;
		FText Refusal;
		TestFalse(TEXT("an unknown target is refused"),
			FUnrealCanvasRunPlan::Build(Doc, TEXT("cnv-cycle"), { TEXT("nope") }, Manifest, Cache, Plan, Refusal));
		TestTrue(TEXT("and it is named"), Refusal.ToString().Contains(TEXT("nope")));

		// Checked before any target is walked, so one bad id in a five-node selection does not leave a
		// partly-built plan behind for a caller to run anyway.
		TestFalse(TEXT("one bad id refuses the whole selection"),
			FUnrealCanvasRunPlan::Build(Doc, TEXT("cnv-cycle"), { TEXT("a"), TEXT("nope") }, Manifest, Cache, Plan, Refusal));
		TestEqual(TEXT("and schedules nothing"), Plan.NumSteps(), 0);

		TestFalse(TEXT("an empty selection is refused"),
			FUnrealCanvasRunPlan::Build(Doc, TEXT("cnv-cycle"), {}, Manifest, Cache, Plan, Refusal));
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
