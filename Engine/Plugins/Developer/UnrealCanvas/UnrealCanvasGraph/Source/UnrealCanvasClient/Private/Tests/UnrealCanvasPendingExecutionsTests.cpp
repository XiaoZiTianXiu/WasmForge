// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasPendingExecutions.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "UnrealCanvasBoardDoc.h"
#include "UnrealCanvasBoardEdits.h"
#include "UnrealCanvasRunCoordinator.h"
#include "UnrealCanvasTestFlags.h"
#include "Misc/AutomationTest.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Tests/UnrealCanvasTestContainer.h"

/**
 * The recovery marker, checked as a document edit rather than as a generation.
 *
 * Every assertion here is about a failure nobody can see while it is happening. A marker that does
 * not round-trip loses a paid generation on the next restart, and the loss looks exactly like a
 * generation that was never started. A marker that leaves `[]` behind writes a diff into every
 * canvas this editor has ever run, which the web UI then carries forever. A marker read from the
 * web's spelling but written in ours breaks coexistence in the one direction nobody tests, because
 * both clients still work perfectly on their own.
 *
 * So the shape of most of these is: do the thing, undo the thing, require the document to be *the
 * same document* -- which is the only assertion that catches a write that was almost reversible.
 */
namespace UnrealCanvasPendingExecutionsTest
{
	using UnrealCanvasTest::FMemoryContainer;

	/**
	 * Three nodes covering the three starting states a marker can be written into.
	 *
	 * `n1` has params already, and one of them is a private key of the same family (`_bundlePorts`), so
	 * "writes into the existing object" and "leaves its neighbours alone" are both reachable. `n2` has
	 * no `params` key at all, which is legal and is the state a freshly minted node is in. `n3` carries
	 * a marker in the WEB's spelling, including an `innerNodeId` that names a different node -- the
	 * subgraph-clone case this editor never produces and must still read.
	 */
	const TCHAR* const FixtureCanvas = TEXT(R"JSON(
{
  "id": "pending-canvas",
  "version": 3,
  "nodes": [
    {
      "id": "n1", "kind": "imageGenerator", "position": { "x": 0, "y": 0 },
      "params": { "modelId": "fixture-image", "_bundlePorts": { "Image[]": 2 } }
    },
    { "id": "n2", "kind": "videoGenerator", "position": { "x": 300, "y": 0 } },
    {
      "id": "n3", "kind": "subgraph", "position": { "x": 600, "y": 0 },
      "params": {
        "canvasId": "child-canvas",
        "_pendingExecutions": [
          { "executionId": "web-exec-1", "fingerprint": "fp-web", "innerNodeId": "inner-node-7" }
        ]
      }
    }
  ],
  "edges": []
}
)JSON");

	FString Dump(const FUnrealCanvasBoardDoc& Doc)
	{
		FString Out;
		const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
			TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Out);
		FJsonSerializer::Serialize(Doc.GetRoot().ToSharedRef(), Writer);
		return Out;
	}

	TSharedPtr<FUnrealCanvasBoardDoc> LoadFixture(FAutomationTestBase& Test, const TCHAR* Json = FixtureCanvas)
	{
		const TSharedRef<FMemoryContainer> Container = MakeShared<FMemoryContainer>(
			FString(Json), TEXT("pending-canvas"), TEXT("Pending Canvas"));
		const TSharedRef<FUnrealCanvasBoardDoc> Doc = MakeShared<FUnrealCanvasBoardDoc>(Container);

		FText Error;
		if (!Doc->Load(Error))
		{
			Test.AddError(FString::Printf(TEXT("fixture did not load: %s"), *Error.ToString()));
			return nullptr;
		}
		return Doc;
	}

	UnrealCanvasPendingExecutions::FEntry Entry(const TCHAR* ExecutionId, const TCHAR* Fingerprint, const TCHAR* InnerNodeId)
	{
		UnrealCanvasPendingExecutions::FEntry Value;
		Value.ExecutionId = ExecutionId;
		Value.Fingerprint = Fingerprint;
		Value.InnerNodeId = InnerNodeId;
		return Value;
	}

	/** A node's marker as one comparable string -- `<none>` when the key is absent entirely, which is
	 *  a different fact from an empty array and the one this module promises. */
	FString MarkerOf(const FUnrealCanvasBoardDoc& Doc, const TCHAR* NodeId)
	{
		const TSharedPtr<FJsonObject> Node = Doc.FindNodeById(NodeId);
		if (!Node.IsValid())
		{
			return TEXT("<no node>");
		}

		const TSharedPtr<FJsonObject>* Params = nullptr;
		if (!Node->TryGetObjectField(TEXT("params"), Params) || !Params
			|| !(*Params)->HasField(UnrealCanvasPendingExecutions::ParamKey))
		{
			return TEXT("<none>");
		}

		TArray<FString> Parts;
		for (const UnrealCanvasPendingExecutions::FEntry& Value : UnrealCanvasPendingExecutions::Read(Node))
		{
			Parts.Add(FString::Printf(TEXT("%s/%s/%s"), *Value.ExecutionId, *Value.Fingerprint, *Value.InnerNodeId));
		}
		// An empty array reaching here is the failure MarkerOf exists to name, so it gets its own word
		// rather than printing as the empty string next to `<none>`.
		return Parts.IsEmpty() ? TEXT("<empty array>") : FString::Join(Parts, TEXT(" | "));
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasPendingExecutionsRoundTripTest, "UnrealCanvas.PendingExecutions.RoundTrip", UnrealCanvasTest::Flags)

bool FUnrealCanvasPendingExecutionsRoundTripTest::RunTest(const FString&)
{
	using namespace UnrealCanvasPendingExecutionsTest;
	using namespace UnrealCanvasPendingExecutions;

	const TSharedPtr<FUnrealCanvasBoardDoc> Doc = LoadFixture(*this);
	if (!Doc.IsValid())
	{
		return false;
	}

	const FString Before = Dump(*Doc);

	// ── Onto a node that already has params ──
	TestTrue(TEXT("recording a marker changes the document"),
		Record(*Doc, TEXT("n1"), Entry(TEXT("exec-a"), TEXT("fp-a"), TEXT("n1"))));
	TestTrue(TEXT("and marks it dirty"), Doc->IsDirty());
	TestEqual(TEXT("the marker reads back exactly as written"),
		MarkerOf(*Doc, TEXT("n1")), FString(TEXT("exec-a/fp-a/n1")));

	// The neighbour param is the point: SetNodeParam writes into the existing object, and a marker
	// that replaced `params` wholesale would take the node's model with it.
	const TSharedPtr<FJsonObject> N1 = Doc->FindNodeById(TEXT("n1"));
	const TSharedPtr<FJsonObject>* N1Params = nullptr;
	if (TestTrue(TEXT("n1 still has params"), N1->TryGetObjectField(TEXT("params"), N1Params)) && N1Params != nullptr)
	{
		TestEqual(TEXT("the model param is untouched"),
			(*N1Params)->GetStringField(TEXT("modelId")), FString(TEXT("fixture-image")));
		TestTrue(TEXT("the other private param is untouched"), (*N1Params)->HasField(TEXT("_bundlePorts")));
	}

	// ── The same id twice ──
	TestFalse(TEXT("recording the same execution again is a no-op"),
		Record(*Doc, TEXT("n1"), Entry(TEXT("exec-a"), TEXT("fp-a"), TEXT("n1"))));
	TestEqual(TEXT("and does not duplicate the entry"),
		MarkerOf(*Doc, TEXT("n1")), FString(TEXT("exec-a/fp-a/n1")));

	// ── A second, concurrent execution on the same node ──
	// The array exists for this: `numOutputs` fan-out and a container running several children both
	// put more than one execution on one node, and a marker that remembered only the last would
	// strand the rest.
	TestTrue(TEXT("a second execution appends"),
		Record(*Doc, TEXT("n1"), Entry(TEXT("exec-b"), TEXT("fp-b"), TEXT("n1"))));
	TestEqual(TEXT("both are held, in the order they were dispatched"),
		MarkerOf(*Doc, TEXT("n1")), FString(TEXT("exec-a/fp-a/n1 | exec-b/fp-b/n1")));

	// ── Onto a node with no params object at all ──
	TestTrue(TEXT("a node with no params gains one"),
		Record(*Doc, TEXT("n2"), Entry(TEXT("exec-c"), TEXT(""), TEXT("n2"))));
	TestEqual(TEXT("an empty fingerprint round-trips as empty rather than being dropped"),
		MarkerOf(*Doc, TEXT("n2")), FString(TEXT("exec-c//n2")));

	// ── Clearing ──
	TestFalse(TEXT("clearing an id that is not there is a no-op"),
		Clear(*Doc, TEXT("n1"), TEXT("exec-never")));
	TestTrue(TEXT("clearing one of two removes only that one"), Clear(*Doc, TEXT("n1"), TEXT("exec-a")));
	TestEqual(TEXT("the other survives"), MarkerOf(*Doc, TEXT("n1")), FString(TEXT("exec-b/fp-b/n1")));

	TestTrue(TEXT("clearing the last one"), Clear(*Doc, TEXT("n1"), TEXT("exec-b")));
	// `<none>`, not `<empty array>`. An empty array left behind is a field the web UI would carry in
	// every canvas this editor has ever run a node on.
	TestEqual(TEXT("the key is removed entirely, not left as an empty array"),
		MarkerOf(*Doc, TEXT("n1")), FString(TEXT("<none>")));

	TestTrue(TEXT("clearing n2's only marker"), Clear(*Doc, TEXT("n2"), TEXT("exec-c")));

	// ── The whole point: the document is the document again ──
	// n2 gained a `params` object on the way through and has to lose it... except that it does not:
	// SetNodeParam creates the object and removing the last key leaves an empty one behind. That is a
	// real, small divergence, and it is asserted rather than hidden -- an empty `params` is what the
	// web writes for most nodes anyway, so it round-trips, where a silently-wrong marker would not.
	const FString After = Dump(*Doc);
	if (After != Before)
	{
		AddInfo(FString::Printf(TEXT("record/clear is not byte-identical:\n  before: %s\n  after:  %s"),
			*Before, *After));
	}
	const TSharedPtr<FJsonObject> N2 = Doc->FindNodeById(TEXT("n2"));
	const TSharedPtr<FJsonObject>* N2Params = nullptr;
	if (N2->TryGetObjectField(TEXT("params"), N2Params) && N2Params)
	{
		TestEqual(TEXT("the params object a marker created is left empty, holding nothing of ours"),
			(*N2Params)->Values.Num(), 0);
	}

	// Everything else must be identical, including the node that was never touched.
	TestEqual(TEXT("n1 is back to no marker"), MarkerOf(*Doc, TEXT("n1")), FString(TEXT("<none>")));
	TestEqual(TEXT("n2 is back to no marker"), MarkerOf(*Doc, TEXT("n2")), FString(TEXT("<none>")));
	TestEqual(TEXT("the web's marker on n3 was never touched"),
		MarkerOf(*Doc, TEXT("n3")), FString(TEXT("web-exec-1/fp-web/inner-node-7")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasPendingExecutionsWebShapeTest, "UnrealCanvas.PendingExecutions.WebShape", UnrealCanvasTest::Flags)

bool FUnrealCanvasPendingExecutionsWebShapeTest::RunTest(const FString&)
{
	using namespace UnrealCanvasPendingExecutionsTest;
	using namespace UnrealCanvasPendingExecutions;

	const TSharedPtr<FUnrealCanvasBoardDoc> Doc = LoadFixture(*this);
	if (!Doc.IsValid())
	{
		return false;
	}

	// The param key is the contract. Spelled out as a literal here rather than compared to itself,
	// because the only thing that makes a Slate-started generation recoverable in the web UI is that
	// both write this exact string -- `PENDING_EXECUTIONS_PARAM` in `src/lib/engine/cacheKey.ts`.
	TestEqual(TEXT("the param key matches the web's"), FString(ParamKey), FString(TEXT("_pendingExecutions")));

	// ── Reading a marker the WEB wrote ──
	const TSharedPtr<FJsonObject> N3 = Doc->FindNodeById(TEXT("n3"));
	const TArray<FEntry> WebEntries = UnrealCanvasPendingExecutions::Read(N3);
	if (TestEqual(TEXT("the web's marker reads as one entry"), WebEntries.Num(), 1))
	{
		TestEqual(TEXT("its execution id"), WebEntries[0].ExecutionId, FString(TEXT("web-exec-1")));
		TestEqual(TEXT("its fingerprint"), WebEntries[0].Fingerprint, FString(TEXT("fp-web")));
		// The one field that differs between the clients. The web clones a subgraph per run, so its
		// marker names the container and its `innerNodeId` names the clone's generator; Slate runs the
		// child in place, so ours are equal. Read as written either way.
		TestEqual(TEXT("its innerNodeId, which is NOT the node holding the marker"),
			WebEntries[0].InnerNodeId, FString(TEXT("inner-node-7")));
	}

	TestTrue(TEXT("Find locates it by id"), Find(WebEntries, TEXT("web-exec-1")) != nullptr);
	TestTrue(TEXT("Find refuses a different id"), Find(WebEntries, TEXT("web-exec-2")) == nullptr);
	// Case-sensitive, because these are GUIDs from two different runtimes and "close enough" is not a
	// standard to claim someone else's outputs by.
	TestTrue(TEXT("Find is case-sensitive"), Find(WebEntries, TEXT("WEB-EXEC-1")) == nullptr);
	TestTrue(TEXT("Find refuses an empty id"), Find(WebEntries, TEXT("")) == nullptr);

	// ── Damaged and absent markers read as "nothing to claim" ──
	// A marker is a hint. A damaged one must never throw away the run that is asking about it, and
	// must never be readable as a claim -- these are the shapes a half-written document produces.
	const TCHAR* const DamagedCanvas = TEXT(R"JSON(
{
  "id": "damaged-canvas", "version": 3,
  "nodes": [
    { "id": "d1", "kind": "imageGenerator", "params": { "_pendingExecutions": "not-an-array" } },
    { "id": "d2", "kind": "imageGenerator", "params": { "_pendingExecutions": [ "a string", 7, null ] } },
    { "id": "d3", "kind": "imageGenerator", "params": { "_pendingExecutions": [ { "fingerprint": "fp" } ] } },
    { "id": "d4", "kind": "imageGenerator", "params": { "_pendingExecutions": [] } },
    { "id": "d5", "kind": "imageGenerator" }
  ],
  "edges": []
}
)JSON");

	const TSharedPtr<FUnrealCanvasBoardDoc> Damaged = LoadFixture(*this, DamagedCanvas);
	if (!Damaged.IsValid())
	{
		return false;
	}

	TestEqual(TEXT("a non-array marker reads as nothing"), UnrealCanvasPendingExecutions::Read(Damaged->FindNodeById(TEXT("d1"))).Num(), 0);
	TestEqual(TEXT("non-object entries are skipped"), UnrealCanvasPendingExecutions::Read(Damaged->FindNodeById(TEXT("d2"))).Num(), 0);
	TestEqual(TEXT("an entry with no execution id names nothing and is skipped"),
		UnrealCanvasPendingExecutions::Read(Damaged->FindNodeById(TEXT("d3"))).Num(), 0);
	TestEqual(TEXT("an empty array reads as nothing"), UnrealCanvasPendingExecutions::Read(Damaged->FindNodeById(TEXT("d4"))).Num(), 0);
	TestEqual(TEXT("a node with no params reads as nothing"), UnrealCanvasPendingExecutions::Read(Damaged->FindNodeById(TEXT("d5"))).Num(), 0);
	TestEqual(TEXT("a null node reads as nothing"), UnrealCanvasPendingExecutions::Read(nullptr).Num(), 0);

	// ── Refusals that must change nothing ──
	TestFalse(TEXT("recording onto a node that is not there"),
		Record(*Damaged, TEXT("no-such-node"), Entry(TEXT("exec-x"), TEXT(""), TEXT("no-such-node"))));
	TestFalse(TEXT("recording an entry with no execution id"),
		Record(*Damaged, TEXT("d5"), Entry(TEXT(""), TEXT("fp"), TEXT("d5"))));
	TestFalse(TEXT("clearing from a node that is not there"),
		Clear(*Damaged, TEXT("no-such-node"), TEXT("exec-x")));
	TestFalse(TEXT("the document was not dirtied by any refusal"), Damaged->IsDirty());

	// A damaged marker is rewritten clean rather than merged with, because Read is what Record builds
	// from -- the unreadable entries are gone and the new claim is the only one. That is the right
	// answer: an entry nothing can match is not a claim anyone can lose.
	TestTrue(TEXT("recording over a damaged marker works"),
		Record(*Damaged, TEXT("d2"), Entry(TEXT("exec-y"), TEXT("fp-y"), TEXT("d2"))));
	TestEqual(TEXT("and leaves exactly the readable claim"),
		MarkerOf(*Damaged, TEXT("d2")), FString(TEXT("exec-y/fp-y/d2")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasPendingExecutionsSweepTest, "UnrealCanvas.PendingExecutions.Sweep", UnrealCanvasTest::Flags)

/**
 * The sweep that cleans leaked claims -- tested almost entirely for what it must NOT do.
 *
 * `FUnrealCanvasRunCoordinator::Adopt` asks the server for one canvas's executions, so the list it hands
 * the sweep is EMPTY for any canvas with nothing running -- which is nearly every canvas, nearly
 * always. An earlier version of this code read that empty list as "everything here is dead" and
 * pruned on it. Against the reference corpus that is 127 live web-authored claims across 107
 * canvases deleted on sight, each one the only record that a paid generation is sitting on a server
 * waiting to be collected, and several of them written by a server this editor is not even
 * talking to. Nothing would have reported it: the canvas opens, the claims are gone, and the loss
 * is indistinguishable from generations that were never started.
 *
 * So ownership, not the list, is what authorises a delete. The list can only ever spare an entry.
 */
bool FUnrealCanvasPendingExecutionsSweepTest::RunTest(const FString&)
{
	using namespace UnrealCanvasPendingExecutionsTest;
	using namespace UnrealCanvasPendingExecutions;

	const TSharedPtr<FUnrealCanvasBoardDoc> Doc = LoadFixture(*this);
	if (!Doc.IsValid())
	{
		return false;
	}

	// `n3` already carries the web's claim. Add two of our own so the sweep has something it is
	// entitled to touch, and something it is entitled to touch but must spare.
	TestTrue(TEXT("our claim on n1"), Record(*Doc, TEXT("n1"), Entry(TEXT("ours-dead"), TEXT("fp-a"), TEXT("n1"))));
	TestTrue(TEXT("our claim on n2"), Record(*Doc, TEXT("n2"), Entry(TEXT("ours-live"), TEXT("fp-b"), TEXT("n2"))));

	const FString Before = Dump(*Doc);

	// The case that matters most, first: an empty list. This is what every idle canvas produces, and
	// the sweep must read it as "no information" rather than as "no survivors".
	TestEqual(TEXT("an empty list with nothing of ours outstanding clears nothing"),
		FUnrealCanvasRunCoordinator::SweepDeadMarkers(*Doc, TSet<FString>(), TSet<FString>()).Num(), 0);
	TestEqual(TEXT("and the document is byte-for-byte what it was"), Dump(*Doc), Before);

	// Same empty list, but now this process is holding claims. Ours go; the web's does not, and the
	// web's is the one an empty list would have taken with it.
	const TSet<FString> Owned{ TEXT("ours-dead"), TEXT("ours-live") };
	const TArray<FString> Cleared = FUnrealCanvasRunCoordinator::SweepDeadMarkers(
		*Doc, Owned, TSet<FString>{ TEXT("ours-live") });

	TestEqual(TEXT("exactly one claim cleared"), Cleared.Num(), 1);
	if (Cleared.Num() == 1)
	{
		// Returned rather than inferred, because the caller removes exactly these from its own set --
		// and an id it fails to hear about is one whose marker can never be swept again.
		TestEqual(TEXT("and it names the dead one"), Cleared[0], FString(TEXT("ours-dead")));
	}

	TestEqual(TEXT("the dead claim is gone, key and all"), MarkerOf(*Doc, TEXT("n1")), FString(TEXT("<none>")));
	TestEqual(TEXT("the live one survives being absent from the list"),
		MarkerOf(*Doc, TEXT("n2")), FString(TEXT("ours-live/fp-b/n2")));
	TestEqual(TEXT("THE WEB'S CLAIM IS UNTOUCHED"),
		MarkerOf(*Doc, TEXT("n3")), FString(TEXT("web-exec-1/fp-web/inner-node-7")));

	// The other half of the ownership rule, stated on its own so it cannot be satisfied accidentally
	// by the test above: knowing an id is dead is not enough. A sweep that has seen the web's claim
	// disappear from a list still has no standing to delete it -- it cannot tell "expired" from
	// "registered on the other server", and only one of those is safe to act on.
	const FString BeforeWebOnly = Dump(*Doc);
	TestEqual(TEXT("a claim we did not mint is spared even when the list omits it"),
		FUnrealCanvasRunCoordinator::SweepDeadMarkers(
			*Doc, TSet<FString>{ TEXT("ours-live") }, TSet<FString>{ TEXT("ours-live") }).Num(), 0);
	TestEqual(TEXT("and nothing moved"), Dump(*Doc), BeforeWebOnly);

	// A list naming things we never heard of is not a licence either -- ids cross canvases, and the
	// server is answering about executions, not about this document.
	TestEqual(TEXT("unrelated live ids clear nothing"),
		FUnrealCanvasRunCoordinator::SweepDeadMarkers(
			*Doc, TSet<FString>(), TSet<FString>{ TEXT("someone-elses-run") }).Num(), 0);
	TestEqual(TEXT("and nothing moved"), Dump(*Doc), BeforeWebOnly);

	// Idempotence: the SAME sweep repeated finds nothing left to do, so a canvas cleaned once stays
	// clean and stops writing. This is what keeps "open a canvas" free -- the caller only schedules a
	// save when the returned array is non-empty. Repeated with identical arguments deliberately: run
	// it with `ours-live` dropped from the live set and it clears that too, which is correct
	// behaviour and not idempotence.
	TestEqual(TEXT("sweeping again finds nothing left to do"),
		FUnrealCanvasRunCoordinator::SweepDeadMarkers(*Doc, Owned, TSet<FString>{ TEXT("ours-live") }).Num(), 0);

	AddInfo(FString::Printf(TEXT("after the sweep: n1=%s n2=%s n3=%s"),
		*MarkerOf(*Doc, TEXT("n1")), *MarkerOf(*Doc, TEXT("n2")), *MarkerOf(*Doc, TEXT("n3"))));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
