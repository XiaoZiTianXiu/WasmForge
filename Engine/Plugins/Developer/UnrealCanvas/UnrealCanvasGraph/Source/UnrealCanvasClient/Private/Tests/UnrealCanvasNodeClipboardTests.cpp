// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasNodeClipboard.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "UnrealCanvasBoardDoc.h"
#include "UnrealCanvasNodeKindManifest.h"
#include "UnrealCanvasTestFlags.h"
#include "Misc/AutomationTest.h"
#include "Tests/UnrealCanvasTestContainer.h"
#include "Tests/UnrealCanvasTestManifest.h"

/**
 * Copy, paste and duplicate: what a selection becomes, where it lands, and which wires survive.
 *
 * Three of the rules here are invisible in a working editor, which is why they are asserted rather
 * than driven.
 *
 * **The per-node pin remap.** Pin ids are unique only *within* a node, so a document can
 * legitimately hold two nodes both carrying the literal id `textinput-output`. A single flat
 * old-id -> new-id map is therefore last-writer-wins, and every remapped edge resolves onto whichever
 * clone happened to be minted last. On screen that is two wires that both terminate somewhere
 * plausible, on a canvas the user then saves.
 *
 * **Absent from the remap means UNCHANGED, not "drop the edge".** Reminted deliberately keeps the pin
 * ids a kind fixes, and reports only what it changed, so a wire between two kind-fixed pins appears
 * in neither remap and must still be a wire. Read the other way round -- absent means unknown, so
 * skip -- a paste silently loses exactly the wires between the most ordinary nodes.
 *
 * **The placement fallbacks.** Paste accepts landing on top of a neighbour as its last resort and
 * duplicate must not, because a copy sitting exactly over its own original is the one outcome a user
 * cannot see happened. The two gestures differ by a single unset `Cursor`, so nothing but a test
 * separates "duplicate placed itself beside the source" from "duplicate probed and got lucky" -- the
 * cases below deliberately block the slot the probe would have chosen and require it to be taken
 * anyway.
 *
 * All of it is headless: a manifest typed into this file and documents in memory, no editor.
 */
namespace UnrealCanvasNodeClipboardTest
{
	// The in-memory document backend, shared by every headless suite in this module.
	using UnrealCanvasTest::FMemoryContainer;

	/**
	 * A manifest with the two pin-id regimes side by side, which is the whole point of it.
	 *
	 * `textInput`'s output declares no `id`, so Reminted re-mints whatever the document stored --
	 * and the wiring fixture stores the SAME literal on two of them, which is the shape a flat pin
	 * remap gets wrong. `imageGenerator.image` and both of `meshGenerator`'s pins declare ids, so
	 * they are kind-fixed and survive re-minting, which is the shape a "missing means drop it" reading
	 * gets wrong. `imageGenerator.prompt` declares none, so one node mixes both regimes.
	 *
	 * Two container kinds rather than one so refusal DEDUPLICATION can be told apart from refusal
	 * suppression: two subgraphs and a workflow must produce two messages, not one and not three.
	 *
	 * Every kind declares 200x100 so the placement arithmetic below is legible, and no fixture node
	 * stores a size -- which also exercises NodeRect's fall-through to the kind default.
	 */
	FUnrealCanvasNodeKindManifest FixtureManifest(FAutomationTestBase& Test)
	{
		const FString Json = UnrealCanvasTest::AtCurrentSchemaVersion(FString(TEXT(R"JSON(
		{
			"schemaVersion": 1,
			"categories": ["test"],
			"dataTypes": [
				{"name":"text","color":"#8B8BE8"},
				{"name":"image","color":"#4B94E8"},
				{"name":"mesh","color":"#E88B4B"}
			],
			"compatibility": {
				"wiring": {"text":["text"],"image":["image"],"mesh":["mesh"]},
				"suggestion": {"text":["text"],"image":["image"],"mesh":["mesh"]},
				"bundleRule": "bothBundlesAndExactElementType",
				"objectRefCovariance": "sourceChainMustContainTargetLeaf"
			},
			"duplicationPolicy": {
				"identity.createdBy": "regenerate",
				"facets.tags": "copy",
				"facets.rating": "clear"
			},
			"kinds": [
				{
					"kind": "textInput", "label": "Text", "category": "test", "width": 200, "height": 100,
					"pins": [{"name":"text","dataType":"text","direction":"output"}]
				},
				{
					"kind": "imageGenerator", "label": "Image", "category": "test", "width": 200, "height": 100,
					"pins": [
						{"name":"prompt","dataType":"text","direction":"input"},
						{"name":"image","id":"imagegenerator-image","dataType":"image","direction":"output"}
					]
				},
				{
					"kind": "meshGenerator", "label": "Mesh", "category": "test", "width": 200, "height": 100,
					"pins": [
						{"name":"image","id":"meshgenerator-image","dataType":"image","direction":"input"},
						{"name":"mesh","id":"meshgenerator-mesh","dataType":"mesh","direction":"output"}
					]
				},
				{
					"kind": "subCanvas", "label": "Subgraph", "category": "test", "width": 200, "height": 100,
					"traits": ["hasChildCanvas"],
					"pins": [{"name":"in","dataType":"image","direction":"input"}]
				},
				{
					"kind": "workflow", "label": "Workflow", "category": "test", "width": 200, "height": 100,
					"traits": ["hasChildCanvas"], "pins": []
				}
			]
		})JSON")));

		FUnrealCanvasNodeKindManifest Manifest;
		FText Error;
		if (!Manifest.ParseFromJson(Json, Error))
		{
			Test.AddError(FString::Printf(TEXT("the fixture manifest does not parse: %ls"), *Error.ToString()));
		}
		return Manifest;
	}

	/**
	 * The wiring fixture.
	 *
	 * `t1` and `t2` both carry the literal pin id `textinput-output` -- not a typo, and not a shape
	 * only a test produces: the web writes literal pin ids for these kinds and the manifest does not
	 * fix this one, so a real canvas holding two text inputs looks exactly like this. Each feeds a
	 * different generator, so a flat pin remap sends BOTH prompts to one clone and the test can see it.
	 *
	 * `e3` runs between two kind-fixed pins, so it appears in neither node's remap -- the "absent
	 * means unchanged" case. `e4` leaves the selection (its target `m2` is never selected), so it is
	 * the "an edge with one end outside is not copied" case. `e5` runs into a container, so it is the
	 * edge that must be dropped when that container is refused.
	 *
	 * `g1` carries a version so a paste can be checked not to have thrown result history away.
	 */
	const TCHAR* const WiringCanvas = TEXT(R"JSON(
	{
		"id": "clip-canvas",
		"version": 3,
		"nodes": [
			{ "id":"t1", "kind":"textInput", "position":{"x":0,"y":0}, "params":{"text":"first"},
			  "pins":[{"id":"textinput-output","name":"text","dataType":"text","direction":"output"}] },
			{ "id":"t2", "kind":"textInput", "position":{"x":0,"y":200}, "params":{"text":"second"},
			  "pins":[{"id":"textinput-output","name":"text","dataType":"text","direction":"output"}] },
			{ "id":"g1", "kind":"imageGenerator", "position":{"x":300,"y":0},
			  "versions":[{"type":"result","timestamp":1750000000000}],
			  "pins":[
				{"id":"pin-g1-prompt","name":"prompt","dataType":"text","direction":"input"},
				{"id":"imagegenerator-image","name":"image","dataType":"image","direction":"output"}] },
			{ "id":"g2", "kind":"imageGenerator", "position":{"x":300,"y":200},
			  "pins":[
				{"id":"pin-g2-prompt","name":"prompt","dataType":"text","direction":"input"},
				{"id":"imagegenerator-image","name":"image","dataType":"image","direction":"output"}] },
			{ "id":"m1", "kind":"meshGenerator", "position":{"x":600,"y":0},
			  "pins":[
				{"id":"meshgenerator-image","name":"image","dataType":"image","direction":"input"},
				{"id":"meshgenerator-mesh","name":"mesh","dataType":"mesh","direction":"output"}] },
			{ "id":"m2", "kind":"meshGenerator", "position":{"x":600,"y":200},
			  "pins":[
				{"id":"meshgenerator-image","name":"image","dataType":"image","direction":"input"},
				{"id":"meshgenerator-mesh","name":"mesh","dataType":"mesh","direction":"output"}] },
			{ "id":"s1", "kind":"subCanvas", "position":{"x":300,"y":400}, "params":{"canvasId":"child-a"},
			  "pins":[{"id":"pin-s1-in","name":"in","dataType":"image","direction":"input"}] },
			{ "id":"s2", "kind":"subCanvas", "position":{"x":300,"y":600}, "params":{"canvasId":"child-b"} },
			{ "id":"w1", "kind":"workflow", "position":{"x":300,"y":800}, "params":{"canvasId":"child-c"} }
		],
		"edges": [
			{ "id":"e1", "sourceNodeId":"t1", "sourcePinId":"textinput-output",
			  "targetNodeId":"g1", "targetPinId":"pin-g1-prompt" },
			{ "id":"e2", "sourceNodeId":"t2", "sourcePinId":"textinput-output",
			  "targetNodeId":"g2", "targetPinId":"pin-g2-prompt" },
			{ "id":"e3", "sourceNodeId":"g1", "sourcePinId":"imagegenerator-image",
			  "targetNodeId":"m1", "targetPinId":"meshgenerator-image" },
			{ "id":"e4", "sourceNodeId":"g2", "sourcePinId":"imagegenerator-image",
			  "targetNodeId":"m2", "targetPinId":"meshgenerator-image" },
			{ "id":"e5", "sourceNodeId":"g1", "sourcePinId":"imagegenerator-image",
			  "targetNodeId":"s1", "targetPinId":"pin-s1-in" }
		]
	}
	)JSON");

	/**
	 * The placement fixture, with the blockers left to the caller.
	 *
	 * `p1` is at (0,0) and `p2` at (100,200), both 200x100 from their kind, so the cluster's bounding
	 * box is (0,0)-(300,300) and every expectation below is arithmetic on PasteMargin and PlaceGap
	 * rather than a number typed twice.
	 *
	 * Blockers go in the DESTINATION document only. The probe excludes the copied nodes by id -- on a
	 * same-canvas paste they are what the cluster is moving away from -- so varying the destination is
	 * the only way to vary what the probe can see.
	 */
	FString PlaceCanvas(const FString& Blockers)
	{
		return FString::Printf(TEXT(R"JSON(
		{
			"id": "place-canvas",
			"version": 3,
			"nodes": [
				{ "id":"p1", "kind":"textInput", "position":{"x":0,"y":0} },
				{ "id":"p2", "kind":"imageGenerator", "position":{"x":100,"y":200} }%s
			],
			"edges": []
		})JSON"), *Blockers);
	}

	/** Occupies (400,100)-(600,200), which overlaps the slot PlaceGap right of the source cluster. */
	const TCHAR* const BlockerRight = TEXT(R"JSON(,
				{ "id":"b1", "kind":"meshGenerator", "position":{"x":400,"y":100} })JSON");

	/** Occupies (100,400)-(300,500), which overlaps the slot PlaceGap below the source cluster. */
	const TCHAR* const BlockerBelow = TEXT(R"JSON(,
				{ "id":"b2", "kind":"meshGenerator", "position":{"x":100,"y":400} })JSON");

	/** Loads a document, reporting a load failure into the test. Null when it did not load. */
	TSharedPtr<FUnrealCanvasBoardDoc> LoadDoc(FAutomationTestBase& Test, const FString& Json, const TCHAR* CanvasId)
	{
		const TSharedRef<FMemoryContainer> Container = MakeShared<FMemoryContainer>(Json, CanvasId, CanvasId);
		const TSharedRef<FUnrealCanvasBoardDoc> Doc = MakeShared<FUnrealCanvasBoardDoc>(Container);

		FText Error;
		if (!Doc->Load(Error))
		{
			Test.AddError(FString::Printf(TEXT("%ls did not load: %ls"), CanvasId, *Error.ToString()));
			return nullptr;
		}
		return Doc;
	}

	/** The payload's node ids, joined -- one string is a far more legible assertion than N. */
	FString PayloadNodeIds(const UnrealCanvasNodeClipboard::FPayload& Payload)
	{
		TArray<FString> Ids;
		for (const TSharedPtr<FJsonObject>& Node : Payload.Nodes)
		{
			Ids.Add(Node.IsValid() ? Node->GetStringField(TEXT("id")) : TEXT("<invalid>"));
		}
		return FString::Join(Ids, TEXT(","));
	}

	/** The payload's edge ids, joined. */
	FString PayloadEdgeIds(const UnrealCanvasNodeClipboard::FPayload& Payload)
	{
		TArray<FString> Ids;
		for (const TSharedPtr<FJsonObject>& Edge : Payload.Edges)
		{
			Ids.Add(Edge.IsValid() ? Edge->GetStringField(TEXT("id")) : TEXT("<invalid>"));
		}
		return FString::Join(Ids, TEXT(","));
	}

	/** A pasted node's stored id for the pin the kind calls `Name`, or empty. */
	FString PinIdByName(const TSharedPtr<FJsonObject>& NodeJson, const TCHAR* Name)
	{
		const TArray<TSharedPtr<FJsonValue>>* Pins = nullptr;
		if (!NodeJson.IsValid() || !NodeJson->TryGetArrayField(TEXT("pins"), Pins) || !Pins)
		{
			return FString();
		}
		for (const TSharedPtr<FJsonValue>& Value : *Pins)
		{
			const TSharedPtr<FJsonObject> Pin = Value.IsValid() ? Value->AsObject() : nullptr;
			if (Pin.IsValid() && Pin->GetStringField(TEXT("name")) == Name)
			{
				return Pin->GetStringField(TEXT("id"));
			}
		}
		return FString();
	}

	/** The pasted node copied from `SourceNodeId`, or null. */
	const UnrealCanvasNodeClipboard::FPastedNode* PastedFrom(
		const UnrealCanvasNodeClipboard::FPasteResult& Result, const TCHAR* SourceNodeId)
	{
		return Result.Nodes.FindByPredicate(
			[SourceNodeId](const UnrealCanvasNodeClipboard::FPastedNode& Node)
			{
				return Node.SourceNodeId == SourceNodeId;
			});
	}

	/** A node's position as one comparable string, so a failure names both axes at once. */
	FString PositionOf(const TSharedPtr<FJsonObject>& NodeJson)
	{
		const TSharedPtr<FJsonObject>* Position = nullptr;
		if (!NodeJson.IsValid() || !NodeJson->TryGetObjectField(TEXT("position"), Position) || !Position)
		{
			return TEXT("<no position>");
		}
		return FString::Printf(TEXT("%d,%d"),
			FMath::RoundToInt32((*Position)->GetNumberField(TEXT("x"))),
			FMath::RoundToInt32((*Position)->GetNumberField(TEXT("y"))));
	}

	FString AnchorOf(const UnrealCanvasNodeClipboard::FPasteResult& Result)
	{
		return FString::Printf(TEXT("%d,%d"), Result.Anchor.X, Result.Anchor.Y);
	}

	/** Every refusal, joined, so a count mismatch shows what was actually said. */
	FString RefusalText(const UnrealCanvasNodeClipboard::FPasteResult& Result)
	{
		TArray<FString> Lines;
		for (const FText& Refusal : Result.Refusals)
		{
			Lines.Add(Refusal.ToString());
		}
		return FString::Join(Lines, TEXT(" | "));
	}
}

// ── Copy ─────────────────────────────────────────────────────────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasClipboardGatherTest, "UnrealCanvas.NodeClipboard.Gather", UnrealCanvasTest::Flags)

bool FUnrealCanvasClipboardGatherTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasNodeClipboardTest;

	const TSharedPtr<FUnrealCanvasBoardDoc> Doc = LoadDoc(*this, FString(WiringCanvas), TEXT("clip-canvas"));
	if (!Doc.IsValid())
	{
		return false;
	}

	// Deliberately includes an id the document does not have: a selection can outlive a node (a delete
	// and a copy in the same frame), and a copy that omits it is the same answer as a copy taken a
	// moment later -- failing the whole gesture is not.
	const TSet<FString> Selection = { TEXT("m1"), TEXT("t1"), TEXT("g1"), TEXT("does-not-exist") };
	const UnrealCanvasNodeClipboard::FPayload Payload = UnrealCanvasNodeClipboard::Gather(*Doc, Selection);

	TestTrue(TEXT("a selection of real nodes gathers"), Payload.IsValid());
	TestEqual(TEXT("an id the document does not have is ignored"), Payload.Nodes.Num(), 3);
	TestEqual(TEXT("the payload names the canvas it came from"), Payload.CanvasId, FString(TEXT("clip-canvas")));

	// DOCUMENT order, not the order the selection iterated -- a TSet's order is arbitrary, and a paste
	// that reshuffles `nodes[]` produces a diff touching every node after the first pasted one.
	TestEqual(TEXT("the nodes come out in document order"), PayloadNodeIds(Payload), FString(TEXT("t1,g1,m1")));

	// e1 (t1 -> g1) and e3 (g1 -> m1) are internal. e2 and e4 have no end in the selection; e5's target
	// s1 is not selected. Nothing about e5 being a container matters here -- Gather does not know.
	TestEqual(TEXT("only edges with both ends inside come across"),
		PayloadEdgeIds(Payload), FString(TEXT("e1,e3")));

	// The payload is a deep copy, so editing the document afterwards must not reach into it. Without
	// this the payload is a live view of nodes the user is still editing, and a copy-then-edit-then-paste
	// pastes the edit.
	if (const TSharedPtr<FJsonObject> Live = Doc->FindNodeById(TEXT("t1")))
	{
		const TSharedPtr<FJsonObject>* Params = nullptr;
		if (TestTrue(TEXT("the live node has params to edit"), Live->TryGetObjectField(TEXT("params"), Params)) && Params != nullptr)
		{
			(*Params)->SetStringField(TEXT("text"), TEXT("edited after the copy"));
		}
	}
	const TSharedPtr<FJsonObject>* CopiedParams = nullptr;
	if (TestTrue(TEXT("the copied node has params"), Payload.Nodes[0]->TryGetObjectField(TEXT("params"), CopiedParams))
		&& CopiedParams != nullptr)
	{
		TestEqual(TEXT("editing the document does not reach into the payload"),
			(*CopiedParams)->GetStringField(TEXT("text")), FString(TEXT("first")));
	}

	// The clipboard is process-global and outlives any one widget by design, so this restores whatever
	// was in it rather than leaving a payload for the next test in the run to trip over.
	const UnrealCanvasNodeClipboard::FPayload Restore = UnrealCanvasNodeClipboard::Get();
	UnrealCanvasNodeClipboard::Set(Payload);
	TestEqual(TEXT("the clipboard holds what was put on it"), UnrealCanvasNodeClipboard::Get().Nodes.Num(), 3);
	UnrealCanvasNodeClipboard::Set(UnrealCanvasNodeClipboard::FPayload());
	TestFalse(TEXT("and an empty payload clears it"), UnrealCanvasNodeClipboard::Get().IsValid());
	UnrealCanvasNodeClipboard::Set(Restore);

	return true;
}

// ── Placement ────────────────────────────────────────────────────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasClipboardPlacementTest, "UnrealCanvas.NodeClipboard.Placement", UnrealCanvasTest::Flags)

bool FUnrealCanvasClipboardPlacementTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasNodeClipboardTest;
	using namespace UnrealCanvasNodeClipboard;

	const FUnrealCanvasNodeKindManifest Manifest = FixtureManifest(*this);
	const TSharedPtr<FUnrealCanvasBoardDoc> Source = LoadDoc(*this, PlaceCanvas(FString()), TEXT("place-canvas"));
	if (!Source.IsValid())
	{
		return false;
	}

	const FPayload Payload = Gather(*Source, { TEXT("p1"), TEXT("p2") });
	if (!TestTrue(TEXT("the placement fixture gathers"), Payload.Nodes.Num() == 2))
	{
		return false;
	}

	// The cluster's bounding box, stated once here so every expectation below is arithmetic on it and
	// on the two published constants rather than a number typed twice.
	const int32 MinX = 0, MinY = 0, MaxX = 300, MaxY = 300;

	const TSharedPtr<FUnrealCanvasBoardDoc> Clear = LoadDoc(*this, PlaceCanvas(FString()), TEXT("place-canvas"));
	const TSharedPtr<FUnrealCanvasBoardDoc> RightBlocked =
		LoadDoc(*this, PlaceCanvas(BlockerRight), TEXT("place-canvas"));
	const TSharedPtr<FUnrealCanvasBoardDoc> BothBlocked =
		LoadDoc(*this, PlaceCanvas(FString(BlockerRight) + BlockerBelow), TEXT("place-canvas"));
	if (!Clear.IsValid() || !RightBlocked.IsValid() || !BothBlocked.IsValid())
	{
		return false;
	}

	// ── Paste, cursor away from the source: the plain case, a diagonal nudge and nothing else.
	{
		const FPasteResult Result = Paste(Payload, *BothBlocked, Manifest, FIntPoint(1000, 1000));
		TestEqual(TEXT("a paste away from the source takes the cursor plus the margin"),
			AnchorOf(Result),
			FString::Printf(TEXT("%d,%d"), 1000 + PasteMargin, 1000 + PasteMargin));
	}

	// ── Paste onto the source, right-hand slot free: reroute right.
	{
		const FPasteResult Result = Paste(Payload, *Clear, Manifest, FIntPoint(MinX, MinY));
		TestEqual(TEXT("a paste that would land on its own source reroutes right"),
			AnchorOf(Result), FString::Printf(TEXT("%d,%d"), MaxX + PlaceGap, MinY));
	}

	// ── Paste onto the source, right-hand slot taken: reroute below.
	{
		const FPasteResult Result = Paste(Payload, *RightBlocked, Manifest, FIntPoint(MinX, MinY));
		TestEqual(TEXT("and below when a neighbour holds the right-hand slot"),
			AnchorOf(Result), FString::Printf(TEXT("%d,%d"), MinX, MaxY + PlaceGap));
	}

	// ── Paste onto the source, both slots taken: land on top rather than hunt.
	// This is the fallback duplicate must NOT inherit, and it is deliberate here: a paste that jumps
	// somewhere far from where the user pointed is worse than one that overlaps.
	{
		const FPasteResult Result = Paste(Payload, *BothBlocked, Manifest, FIntPoint(MinX, MinY));
		TestEqual(TEXT("with neither slot free a paste stays where the user pointed"),
			AnchorOf(Result),
			FString::Printf(TEXT("%d,%d"), MinX + PasteMargin, MinY + PasteMargin));
	}

	// ── Duplicate: an unset cursor takes the right-of-source slot OUTRIGHT.
	// The destination here is the one where the probe would have refused that slot, so an
	// implementation that shared paste's probe would answer "below" and this would fail. That is the
	// only thing separating "duplicate placed itself beside the source" from "duplicate got lucky".
	{
		const FPasteResult Result = Paste(Payload, *RightBlocked, Manifest, TOptional<FIntPoint>());
		TestEqual(TEXT("a duplicate takes the slot beside its source even when a neighbour is there"),
			AnchorOf(Result), FString::Printf(TEXT("%d,%d"), MaxX + PlaceGap, MinY));

		// And with both slots blocked, still the same answer -- there is no probe to fall through.
		const FPasteResult Crowded = Paste(Payload, *BothBlocked, Manifest, TOptional<FIntPoint>());
		TestEqual(TEXT("and does not fall back to below, or to on-top, when the canvas is crowded"),
			AnchorOf(Crowded), FString::Printf(TEXT("%d,%d"), MaxX + PlaceGap, MinY));

		// The cluster moves as a unit: every node keeps its offset from the bounding box's top-left,
		// which is what stops a multi-node paste arriving as a pile.
		if (const FPastedNode* First = PastedFrom(Result, TEXT("p1")))
		{
			TestEqual(TEXT("the first node lands at the anchor"),
				PositionOf(First->NodeJson), FString::Printf(TEXT("%d,%d"), MaxX + PlaceGap, MinY));
		}
		if (const FPastedNode* Second = PastedFrom(Result, TEXT("p2")))
		{
			TestEqual(TEXT("and the second keeps its offset from it"),
				PositionOf(Second->NodeJson),
				FString::Printf(TEXT("%d,%d"), MaxX + PlaceGap + 100, MinY + 200));
		}
	}

	return true;
}

// ── Wires ────────────────────────────────────────────────────────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasClipboardEdgesTest, "UnrealCanvas.NodeClipboard.Edges", UnrealCanvasTest::Flags)

bool FUnrealCanvasClipboardEdgesTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasNodeClipboardTest;
	using namespace UnrealCanvasNodeClipboard;

	const FUnrealCanvasNodeKindManifest Manifest = FixtureManifest(*this);
	const TSharedPtr<FUnrealCanvasBoardDoc> Doc = LoadDoc(*this, FString(WiringCanvas), TEXT("clip-canvas"));
	if (!Doc.IsValid())
	{
		return false;
	}

	// Both text inputs, both their generators, and the mesh node -- so the payload carries the two
	// same-pin-id nodes AND a wire between two kind-fixed pins.
	const FPayload Payload = Gather(*Doc, { TEXT("t1"), TEXT("t2"), TEXT("g1"), TEXT("g2"), TEXT("m1") });
	TestEqual(TEXT("five nodes gather"), Payload.Nodes.Num(), 5);
	TestEqual(TEXT("with the three internal edges"), PayloadEdgeIds(Payload), FString(TEXT("e1,e2,e3")));

	const FPasteResult Result = Paste(Payload, *Doc, Manifest, FIntPoint(2000, 2000));
	if (!TestEqual(TEXT("all five paste"), Result.Nodes.Num(), 5))
	{
		AddError(RefusalText(Result));
		return false;
	}
	TestEqual(TEXT("and all three wires come with them"), Result.Links.Num(), 3);

	// A duplicate KEEPS its result history. Asserted at this layer as well as at Reminted's because a
	// "clear the results on paste" change would land here, and a node that lost its versions looks
	// identical to a node that never had any.
	if (const FPastedNode* Generator = PastedFrom(Result, TEXT("g1")))
	{
		const TArray<TSharedPtr<FJsonValue>>* Versions = nullptr;
		TestTrue(TEXT("a pasted node keeps its version history"),
			Generator->NodeJson->TryGetArrayField(TEXT("versions"), Versions) && Versions && Versions->Num() == 1);
	}

	// ── The per-node pin remap.
	const FPastedNode* First = PastedFrom(Result, TEXT("t1"));
	const FPastedNode* Second = PastedFrom(Result, TEXT("t2"));
	if (!TestNotNull(TEXT("the first text input pasted"), First) || !TestNotNull(TEXT("the second text input pasted"), Second))
	{
		return false;
	}

	const FString FirstPin = PinIdByName(First->NodeJson, TEXT("text"));
	const FString SecondPin = PinIdByName(Second->NodeJson, TEXT("text"));
	TestFalse(TEXT("the first clone's output pin has an id"), FirstPin.IsEmpty());
	TestNotEqual(TEXT("and it is not the literal the document stored"), FirstPin, FString(TEXT("textinput-output")));
	TestNotEqual(TEXT("the two clones' output pins do not collide"), FirstPin, SecondPin);

	// The assertion a flat old-id -> new-id map cannot pass: both source pins were spelled
	// `textinput-output`, so a single map would name whichever clone was minted last on BOTH wires.
	const FPastedNode* FirstTarget = PastedFrom(Result, TEXT("g1"));
	const FPastedNode* SecondTarget = PastedFrom(Result, TEXT("g2"));
	if (TestNotNull(TEXT("the first generator pasted"), FirstTarget) && TestNotNull(TEXT("the second generator pasted"), SecondTarget))
	{
		const FLink* ToFirst = Result.Links.FindByPredicate(
			[&](const FLink& Link) { return Link.TargetNodeId == FirstTarget->NodeId; });
		const FLink* ToSecond = Result.Links.FindByPredicate(
			[&](const FLink& Link) { return Link.TargetNodeId == SecondTarget->NodeId; });

		if (TestNotNull(TEXT("the first generator is still fed"), ToFirst))
		{
			TestEqual(TEXT("by its OWN text input's re-minted pin"), ToFirst->SourcePinId, FirstPin);
			TestEqual(TEXT("and from its own text input's node"), ToFirst->SourceNodeId, First->NodeId);
		}
		if (TestNotNull(TEXT("the second generator is still fed"), ToSecond))
		{
			TestEqual(TEXT("by its own text input's re-minted pin"), ToSecond->SourcePinId, SecondPin);
			TestEqual(TEXT("and from its own text input's node"), ToSecond->SourceNodeId, Second->NodeId);
		}

		// The input pins were per-node too, so they were re-minted -- and the wire has to follow.
		if (ToFirst)
		{
			TestEqual(TEXT("onto the clone's re-minted input pin, not the original's"),
				ToFirst->TargetPinId, PinIdByName(FirstTarget->NodeJson, TEXT("prompt")));
			TestNotEqual(TEXT("which is not the id the document stored"),
				ToFirst->TargetPinId, FString(TEXT("pin-g1-prompt")));
		}
	}

	// ── Absent from the remap means UNCHANGED.
	// e3 runs between two kind-fixed pins, so neither end appears in any remap. Read as "unknown pin,
	// skip the edge" this wire vanishes -- and it is the most ordinary wire on the canvas.
	const FPastedNode* Mesh = PastedFrom(Result, TEXT("m1"));
	if (TestNotNull(TEXT("the mesh node pasted"), Mesh) && FirstTarget != nullptr)
	{
		const FLink* Fixed = Result.Links.FindByPredicate(
			[&](const FLink& Link) { return Link.TargetNodeId == Mesh->NodeId; });
		if (TestNotNull(TEXT("a wire between two kind-fixed pins survives the paste"), Fixed))
		{
			TestEqual(TEXT("keeping the source pin id the kind fixes"),
				Fixed->SourcePinId, FString(TEXT("imagegenerator-image")));
			TestEqual(TEXT("and the target pin id the kind fixes"),
				Fixed->TargetPinId, FString(TEXT("meshgenerator-image")));
			TestEqual(TEXT("while naming the freshly minted nodes"), Fixed->SourceNodeId, FirstTarget->NodeId);
		}
	}

	// Every wire names a node this paste actually produced. A link naming a node id from the source
	// document would wire the copy back into the original, which reads as a working paste until the
	// user moves one of them.
	TSet<FString> Produced;
	for (const FPastedNode& Node : Result.Nodes)
	{
		Produced.Add(Node.NodeId);
	}
	for (const FLink& Link : Result.Links)
	{
		TestTrue(TEXT("a wire's source is a node this paste produced"), Produced.Contains(Link.SourceNodeId));
		TestTrue(TEXT("a wire's target is a node this paste produced"), Produced.Contains(Link.TargetNodeId));
	}

	// ── A duplicate wire normalises to one.
	// The web's edge array is a list, so nothing stops the same wire appearing in it twice, and the real
	// corpus has a canvas that does. The engine's pin model is a set: `UEdGraphPin::MakeLinkTo` opens
	// with `if (!LinkedTo.Contains(ToPin))`, and the document is written from `LinkedTo`, so the second
	// copy cannot land however hard the plan tries. Planning two would make `Result.Links` -- the number
	// the status line reports and a checker asserts -- a claim about something that did not happen.
	{
		FPayload Doubled = Payload;
		Doubled.Edges.Add(Payload.Edges[0]);
		TestEqual(TEXT("the payload really does carry the wire twice"), Doubled.Edges.Num(), Payload.Edges.Num() + 1);

		const FPasteResult Normalised = Paste(Doubled, *Doc, Manifest, FIntPoint(3000, 3000));
		TestEqual(TEXT("but a duplicate wire is planned once"), Normalised.Links.Num(), Result.Links.Num());
	}

	return true;
}

// ── Containers ───────────────────────────────────────────────────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasClipboardContainerTest, "UnrealCanvas.NodeClipboard.Containers", UnrealCanvasTest::Flags)

bool FUnrealCanvasClipboardContainerTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasNodeClipboardTest;
	using namespace UnrealCanvasNodeClipboard;

	const FUnrealCanvasNodeKindManifest Manifest = FixtureManifest(*this);
	const TSharedPtr<FUnrealCanvasBoardDoc> Doc = LoadDoc(*this, FString(WiringCanvas), TEXT("clip-canvas"));
	if (!Doc.IsValid())
	{
		return false;
	}

	// Two subgraphs, a workflow, and two ordinary nodes with a wire between them.
	const FPayload Payload = Gather(*Doc,
		{ TEXT("g1"), TEXT("m1"), TEXT("s1"), TEXT("s2"), TEXT("w1") });
	TestEqual(TEXT("the mixed selection gathers whole"), Payload.Nodes.Num(), 5);
	TestEqual(TEXT("including the wire into the container"), PayloadEdgeIds(Payload), FString(TEXT("e3,e5")));

	const FPasteResult Result = Paste(Payload, *Doc, Manifest, FIntPoint(2000, 2000));

	// The PARTIAL case, which is the normal one: some of the selection is refused and the rest lands.
	// A paste that refused the whole gesture because one node in it was a subgraph would make copying
	// any real canvas impossible.
	TestTrue(TEXT("a partly refused paste is still a paste"), Result.IsValid());
	TestEqual(TEXT("the two ordinary nodes land"), Result.Nodes.Num(), 2);
	TestNotNull(TEXT("the generator among them"), PastedFrom(Result, TEXT("g1")));
	TestNotNull(TEXT("and the mesh node"), PastedFrom(Result, TEXT("m1")));
	TestNull(TEXT("and no container sneaks through"), PastedFrom(Result, TEXT("s1")));

	// TWO messages, not one and not three: identical sentences are deduplicated (three subgraphs
	// reading as three different problems is the failure this guards) but two genuinely different
	// kinds have two genuinely different things to say.
	if (!TestEqual(TEXT("two refusals for two container kinds"), Result.Refusals.Num(), 2))
	{
		AddError(RefusalText(Result));
	}
	else
	{
		const FString Said = RefusalText(Result);
		TestTrue(TEXT("one refusal names the subgraph kind"), Said.Contains(TEXT("Subgraph")));
		TestTrue(TEXT("the other names the workflow kind"), Said.Contains(TEXT("Workflow")));
	}

	// e5 ran into the refused container, so it cannot be a wire; e3 ran between the two survivors, so
	// it must be. A paste that kept e5 would hand the caller a link naming a node that was never
	// created.
	TestEqual(TEXT("only the wire between the survivors comes across"), Result.Links.Num(), 1);
	if (Result.Links.Num() == 1)
	{
		TestEqual(TEXT("and it is the one between two kind-fixed pins"),
			Result.Links[0].TargetPinId, FString(TEXT("meshgenerator-image")));
	}

	// A selection of nothing BUT containers still has to say why nothing happened. Silence here is the
	// worst outcome: the user pressed Ctrl+D, the canvas did not change, and no reason was given.
	const FPayload OnlyContainers = Gather(*Doc, { TEXT("s1"), TEXT("w1") });
	const FPasteResult Nothing = Paste(OnlyContainers, *Doc, Manifest, TOptional<FIntPoint>());
	TestFalse(TEXT("an all-container selection pastes nothing"), Nothing.IsValid());
	TestEqual(TEXT("and still reports both reasons"), Nothing.Refusals.Num(), 2);
	TestEqual(TEXT("with no wires left dangling"), Nothing.Links.Num(), 0);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
