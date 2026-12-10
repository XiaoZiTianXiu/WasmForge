// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasBoardEdits.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "UnrealCanvasBoardContainer.h"
#include "UnrealCanvasBoardDoc.h"
#include "UnrealCanvasGraphEdges.h"
#include "UnrealCanvasTestFlags.h"
#include "Tests/UnrealCanvasTestContainer.h"
#include "Misc/AutomationTest.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

/**
 * The wiring and node-removal half of the document edits.
 *
 * These are the primitives the graph editor calls on every drag from a pin, every Alt+click break and
 * every Delete, and each of them has a failure mode that a working editor does not show you. A
 * reconcile that mints a fresh edge instead of reusing the one already there silently drops the
 * `data.waypoints` the web wrote for a hand-routed wire. A reconcile that reports "changed" for a
 * no-op costs a PUT per mouse-up. A delete that leaves an edge behind produces the dangling wire
 * FUnrealCanvasRunPlan warns about, on a canvas this editor damaged. And the undo tape is the one thing no
 * amount of driving the UI proves, because an undo that restores *almost* the previous wiring looks
 * exactly like an undo that worked.
 *
 * So the assertions here are mostly of one shape: perform a gesture, reverse it, and require the
 * document to be **the same document** -- type for type, value for value, ids included.
 */
namespace UnrealCanvasBoardEditsTest
{
	/** A container over an in-memory string. Test-local, so no assertion here touches a disk. */
	// The in-memory document backend, shared by every headless suite in this module. Was a copy here,
	// and in four other test files; see UnrealCanvasTestContainer.h on why five of them accumulated.
	using UnrealCanvasTest::FMemoryContainer;

	/**
	 * A canvas with the four wiring shapes that matter.
	 *
	 * `e1` carries `data.waypoints` and a field this editor has never heard of, because the point of
	 * reusing an existing edge object is that both survive a reconcile. `n3` has a scalar input
	 * (`prompt`) and a bundle input (`images`) so replace-vs-collect can be told apart, and `e3` leaves
	 * `n3` so a delete has an edge on each end to clean up.
	 *
	 * `n2` is sized, and sized *fractionally* -- 240.5 is what a web UI writes and what an editor with
	 * integer sizes has to leave alone. `n1` is deliberately unsized, so "gains a size" and "goes back to
	 * having none" are both reachable.
	 */
	const TCHAR* const FixtureCanvas = TEXT(R"JSON(
{
  "id": "edits-canvas",
  "version": 3,
  "nodes": [
    { "id": "n1", "kind": "textInput", "position": { "x": -400, "y": 0 }, "params": { "text": "a leaf" } },
    { "id": "n2", "kind": "imageInput", "position": { "x": -400, "y": 200 }, "width": 240.5, "height": 180 },
    { "id": "n3", "kind": "imageGenerator", "position": { "x": 0, "y": 0 }, "params": { "modelId": "gemini-3-1-flash-image" } },
    { "id": "n4", "kind": "meshGenerator", "position": { "x": 400, "y": 0 }, "unmodelledNodeField": { "keptVerbatim": true } }
  ],
  "edges": [
    {
      "id": "e1",
      "sourceNodeId": "n1", "sourcePinId": "text",
      "targetNodeId": "n3", "targetPinId": "prompt",
      "data": { "waypoints": [ { "x": -200, "y": 40 } ] },
      "unmodelledEdgeField": "survives"
    },
    { "id": "e2", "sourceNodeId": "n2", "sourcePinId": "image", "targetNodeId": "n3", "targetPinId": "images" },
    { "id": "e3", "sourceNodeId": "n3", "sourcePinId": "image", "targetNodeId": "n4", "targetPinId": "image" }
  ],
  "annotations": [ { "id": "a1", "kind": "mask" } ],
  "notARealField": "survives"
}
)JSON");

	/** The whole document, condensed. Used as a snapshot to compare against, and to report a failure. */
	FString Dump(const FUnrealCanvasBoardDoc& Doc)
	{
		FString Out;
		const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
			TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Out);
		FJsonSerializer::Serialize(Doc.GetRoot().ToSharedRef(), Writer);
		return Out;
	}

	TSharedPtr<FJsonObject> Parse(const FString& Json)
	{
		TSharedPtr<FJsonObject> Object;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
		return (FJsonSerializer::Deserialize(Reader, Object) && Object.IsValid()) ? Object : nullptr;
	}

	/**
	 * "The document is unchanged", compared the way the *file* would be.
	 *
	 * UnrealCanvasBoardEdits::JsonValuesEqual rather than a string compare: two documents holding the same
	 * values can serialise with their keys in a different order, and that is not a difference the round
	 * trip cares about. The dumps go into the failure message, since "not equal" on its own is not
	 * actionable.
	 */
	bool ExpectSameDocument(FAutomationTestBase& Test, const TCHAR* Label, const FString& Before, const FString& After)
	{
		const TSharedPtr<FJsonObject> BeforeObject = Parse(Before);
		const TSharedPtr<FJsonObject> AfterObject = Parse(After);
		if (!BeforeObject.IsValid() || !AfterObject.IsValid())
		{
			Test.AddError(FString::Printf(TEXT("%s: a snapshot did not parse"), Label));
			return false;
		}

		if (UnrealCanvasBoardEdits::JsonValuesEqual(
			MakeShared<FJsonValueObject>(BeforeObject), MakeShared<FJsonValueObject>(AfterObject)))
		{
			return true;
		}

		Test.AddError(FString::Printf(TEXT("%s: the document changed.\n  before: %s\n  after:  %s"),
			Label, *Before, *After));
		return false;
	}

	/** The document's edges, in document order. Empty when it has none. */
	TArray<TSharedPtr<FJsonObject>> Edges(const FUnrealCanvasBoardDoc& Doc)
	{
		TArray<TSharedPtr<FJsonObject>> Out;
		const TArray<TSharedPtr<FJsonValue>>* Array = nullptr;
		if (Doc.IsLoaded() && Doc.GetRoot()->TryGetArrayField(TEXT("edges"), Array) && Array)
		{
			for (const TSharedPtr<FJsonValue>& Value : *Array)
			{
				Out.Add(Value.IsValid() ? Value->AsObject() : nullptr);
			}
		}
		return Out;
	}

	/** The edge ids in document order, joined -- one string is a far more legible assertion than N. */
	FString EdgeIds(const FUnrealCanvasBoardDoc& Doc)
	{
		TArray<FString> Ids;
		for (const TSharedPtr<FJsonObject>& Edge : Edges(Doc))
		{
			Ids.Add(Edge.IsValid() ? Edge->GetStringField(TEXT("id")) : TEXT("<invalid>"));
		}
		return FString::Join(Ids, TEXT(","));
	}

	/** `source>target` for every edge, in document order: what is wired, without the ids. */
	FString EdgeWiring(const FUnrealCanvasBoardDoc& Doc)
	{
		TArray<FString> Wires;
		for (const TSharedPtr<FJsonObject>& Edge : Edges(Doc))
		{
			if (!Edge.IsValid())
			{
				Wires.Add(TEXT("<invalid>"));
				continue;
			}
			Wires.Add(FString::Printf(TEXT("%s.%s>%s.%s"),
				*Edge->GetStringField(TEXT("sourceNodeId")), *Edge->GetStringField(TEXT("sourcePinId")),
				*Edge->GetStringField(TEXT("targetNodeId")), *Edge->GetStringField(TEXT("targetPinId"))));
		}
		return FString::Join(Wires, TEXT(","));
	}

	/** The node ids in document order. */
	FString NodeIds(const FUnrealCanvasBoardDoc& Doc)
	{
		TArray<FString> Ids;
		const TArray<TSharedPtr<FJsonValue>>* Array = nullptr;
		if (Doc.IsLoaded() && Doc.GetRoot()->TryGetArrayField(TEXT("nodes"), Array) && Array)
		{
			for (const TSharedPtr<FJsonValue>& Value : *Array)
			{
				const TSharedPtr<FJsonObject> Node = Value.IsValid() ? Value->AsObject() : nullptr;
				Ids.Add(Node.IsValid() ? Node->GetStringField(TEXT("id")) : TEXT("<invalid>"));
			}
		}
		return FString::Join(Ids, TEXT(","));
	}

	/** Loads the fixture, reporting a load failure into the test. Null when it did not load. */
	TSharedPtr<FUnrealCanvasBoardDoc> LoadFixture(FAutomationTestBase& Test)
	{
		const TSharedRef<FMemoryContainer> Container = MakeShared<FMemoryContainer>(
			FString(FixtureCanvas), TEXT("edits-canvas"), TEXT("Edits Canvas"));
		const TSharedRef<FUnrealCanvasBoardDoc> Doc = MakeShared<FUnrealCanvasBoardDoc>(Container);

		FText Error;
		if (!Doc->Load(Error))
		{
			Test.AddError(FString::Printf(TEXT("fixture did not load: %s"), *Error.ToString()));
			return nullptr;
		}
		return Doc;
	}

	FUnrealCanvasEdgeEnd End(const TCHAR* NodeId, const TCHAR* PinId)
	{
		FUnrealCanvasEdgeEnd Value;
		Value.NodeId = NodeId;
		Value.PinId = PinId;
		return Value;
	}

	/**
	 * A node's stored size as one comparable string, with an absent axis spelled `unset`.
	 *
	 * `unset` rather than `0` because that distinction is the whole of SetNodeSize's contract: a node with
	 * no `width` is content-sized in both UIs, and a node with `width: 0` is one the web draws as a
	 * sliver. An assertion that printed both as 0 could not tell the two apart, which is exactly the bug
	 * worth catching. The value is printed rather than compared numerically so a fraction the editor was
	 * supposed to leave alone shows up in the failure message instead of being rounded away by it.
	 */
	FString SizeOf(const FUnrealCanvasBoardDoc& Doc, const TCHAR* NodeId)
	{
		const TSharedPtr<FJsonObject> Node = Doc.FindNodeById(NodeId);
		if (!Node.IsValid())
		{
			return TEXT("<no node>");
		}

		auto Axis = [&Node](const TCHAR* Field)
		{
			double Value = 0.0;
			return Node->TryGetNumberField(Field, Value) ? FString::SanitizeFloat(Value) : FString(TEXT("unset"));
		};

		return FString::Printf(TEXT("%s x %s"), *Axis(TEXT("width")), *Axis(TEXT("height")));
	}

	/** A node's `name`, or the literal "unset" when it has no such key. The distinction between "unset"
	 *  and "" is the whole subject of the NodeName test, so the helper has to be able to say both. */
	FString NameOf(const FUnrealCanvasBoardDoc& Doc, const TCHAR* NodeId)
	{
		const TSharedPtr<FJsonObject> Node = Doc.FindNodeById(NodeId);
		if (!Node.IsValid())
		{
			return TEXT("<no node>");
		}

		FString Name;
		return Node->TryGetStringField(TEXT("name"), Name) ? FString::Printf(TEXT("\"%s\""), *Name) : FString(TEXT("unset"));
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasBoardEditsPinEdgesTest, "UnrealCanvas.CanvasEdits.PinEdges", UnrealCanvasTest::Flags)

bool FUnrealCanvasBoardEditsPinEdgesTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasBoardEditsTest;
	using namespace UnrealCanvasBoardEdits;

	const TSharedPtr<FUnrealCanvasBoardDoc> Doc = LoadFixture(*this);
	if (!Doc.IsValid())
	{
		return false;
	}

	// A reconcile that asks for what is already there is not an edit. This is the common case by a wide
	// margin -- every connection gesture commits BOTH ends, and the output end never has edges of its
	// own -- so a false "changed" here is a PUT on every drag that did nothing.
	const FString Untouched = Dump(*Doc);
	TestFalse(TEXT("reconciling a pin to the wiring it already has reports no change"),
		SetPinEdges(*Doc, TEXT("n3"), TEXT("prompt"), { End(TEXT("n1"), TEXT("text")) }));
	ExpectSameDocument(*this, TEXT("no-op reconcile"), Untouched, Dump(*Doc));

	// The scalar-input replace: the graph editor has already broken the old link by the time this runs,
	// so what arrives is simply a different single source.
	TestTrue(TEXT("replacing a scalar input's source reports a change"),
		SetPinEdges(*Doc, TEXT("n3"), TEXT("prompt"), { End(TEXT("n2"), TEXT("image")) }));
	TestEqual(TEXT("the edge count is unchanged by a replace"), Edges(*Doc).Num(), 3);
	TestEqual(TEXT("the untouched edges keep their order and the new one is appended"),
		EdgeWiring(*Doc), TEXT("n2.image>n3.images,n3.image>n4.image,n2.image>n3.prompt"));

	const TArray<TSharedPtr<FJsonObject>> AfterReplace = Edges(*Doc);
	const TSharedPtr<FJsonObject> Minted = AfterReplace.Last();
	if (TestTrue(TEXT("the replacement edge is an object"), Minted.IsValid()))
	{
		// A fresh id, not the id of the edge it replaced: this is a different wire, and a document where
		// two wires have shared an id over time is one where nothing can be keyed by it.
		const FString MintedId = Minted->GetStringField(TEXT("id"));
		TestTrue(TEXT("the replacement edge carries a fresh id"), !MintedId.IsEmpty() && MintedId != TEXT("e1"));

		// Shape matters as well as freshness: the web mints edge ids with uuidv4(), so a Slate-authored
		// wire has to be indistinguishable from a web-authored one in the file.
		FGuid Parsed;
		TestTrue(TEXT("the fresh id is a lowercase digits-with-hyphens guid"),
			FGuid::Parse(MintedId, Parsed) && MintedId.Len() == 36 && MintedId == MintedId.ToLower());
		TestEqual(TEXT("the replacement edge names its target pin"),
			Minted->GetStringField(TEXT("targetPinId")), TEXT("prompt"));
		TestFalse(TEXT("the replacement edge invents no data it was not given"),
			Minted->HasField(TEXT("data")));
	}

	// The bundle case, which is the one that proves reuse. Two sources arrive, one of which is already
	// wired: the wired one must keep its own object, and the other must be minted.
	TestTrue(TEXT("adding a second source to a bundle input reports a change"),
		SetPinEdges(*Doc, TEXT("n3"), TEXT("images"),
			{ End(TEXT("n2"), TEXT("image")), End(TEXT("n1"), TEXT("text")) }));
	TestEqual(TEXT("the bundle collects both sources, in the order it was given them"),
		EdgeWiring(*Doc), TEXT("n3.image>n4.image,n2.image>n3.prompt,n2.image>n3.images,n1.text>n3.images"));
	TestTrue(TEXT("the already-wired bundle source keeps its own edge object"),
		EdgeIds(*Doc).Contains(TEXT("e2")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasBoardEditsEdgeReuseTest, "UnrealCanvas.CanvasEdits.EdgeReuse", UnrealCanvasTest::Flags)

bool FUnrealCanvasBoardEditsEdgeReuseTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasBoardEditsTest;
	using namespace UnrealCanvasBoardEdits;

	const TSharedPtr<FUnrealCanvasBoardDoc> Doc = LoadFixture(*this);
	if (!Doc.IsValid())
	{
		return false;
	}

	// The reuse contract, stated where it can fail: a reconcile that keeps a source keeps its EDGE, so
	// everything hanging off that edge survives. `data.waypoints` is the real case -- the web writes
	// them when a user hand-routes a wire -- and `unmodelledEdgeField` stands in for whatever the web
	// grows next. Minting a replacement instead would look identical in the graph and lose both.
	TestTrue(TEXT("adding a bundle source alongside an existing one reports a change"),
		SetPinEdges(*Doc, TEXT("n3"), TEXT("images"),
			{ End(TEXT("n2"), TEXT("image")), End(TEXT("n1"), TEXT("text")) }));

	// Reconciling the *other* pin must not have disturbed e1 either -- SetPinEdges is scoped to one
	// receptacle, and an implementation that rebuilt the whole array would pass every count assertion
	// above while quietly re-minting every wire on the canvas.
	bool bFoundE1 = false;
	for (const TSharedPtr<FJsonObject>& Edge : Edges(*Doc))
	{
		if (!Edge.IsValid() || Edge->GetStringField(TEXT("id")) != TEXT("e1"))
		{
			continue;
		}
		bFoundE1 = true;

		const TSharedPtr<FJsonObject>* Data = nullptr;
		if (TestTrue(TEXT("e1 keeps its data object"), Edge->TryGetObjectField(TEXT("data"), Data)) && Data != nullptr)
		{
			const TArray<TSharedPtr<FJsonValue>>* Waypoints = nullptr;
			TestTrue(TEXT("e1 keeps its hand-routed waypoints"),
				(*Data)->TryGetArrayField(TEXT("waypoints"), Waypoints) && Waypoints && Waypoints->Num() == 1);
		}
		TestEqual(TEXT("e1 keeps the field this editor does not model"),
			Edge->GetStringField(TEXT("unmodelledEdgeField")), TEXT("survives"));
	}
	TestTrue(TEXT("e1 is still on the canvas"), bFoundE1);

	// The break: an empty source list is how a disconnect arrives, since the pin it describes has no
	// links left. Only this pin's wires go.
	TestTrue(TEXT("clearing a pin's sources reports a change"),
		SetPinEdges(*Doc, TEXT("n3"), TEXT("images"), {}));
	TestEqual(TEXT("only the cleared pin's wires are gone"),
		EdgeWiring(*Doc), TEXT("n1.text>n3.prompt,n3.image>n4.image"));

	// And clearing a pin that has nothing on it is not an edit. The Break* schema overrides fire for
	// pins with no links at all (a marquee delete asks every pin on the node), so this is not academic.
	const FString Cleared = Dump(*Doc);
	TestFalse(TEXT("clearing a pin that has no wires reports no change"),
		SetPinEdges(*Doc, TEXT("n3"), TEXT("images"), {}));
	ExpectSameDocument(*this, TEXT("clearing an unwired pin"), Cleared, Dump(*Doc));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasBoardEditsEdgeTapeTest, "UnrealCanvas.CanvasEdits.EdgeTape", UnrealCanvasTest::Flags)

bool FUnrealCanvasBoardEditsEdgeTapeTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasBoardEditsTest;
	using namespace UnrealCanvasBoardEdits;

	const TSharedPtr<FUnrealCanvasBoardDoc> Doc = LoadFixture(*this);
	if (!Doc.IsValid())
	{
		return false;
	}

	// The undo tape. UUnrealCanvasBoardGraph records this in Modify(), the transaction buffer carries it
	// across, and PostEditUndo replays it -- so if a round trip through it is anything less than exact,
	// every Ctrl+Z on this editor quietly rewrites the user's wiring.
	const FString Original = Dump(*Doc);
	const FString Tape = SerializeEdges(*Doc);
	TestTrue(TEXT("a canvas with wires produces a tape"), !Tape.IsEmpty());

	TestTrue(TEXT("the edit reports a change"),
		SetPinEdges(*Doc, TEXT("n3"), TEXT("prompt"), { End(TEXT("n2"), TEXT("image")) }));
	TestTrue(TEXT("replaying the tape reports a change"), ReplaceEdges(*Doc, Tape));
	ExpectSameDocument(*this, TEXT("undo of a rewire"), Original, Dump(*Doc));

	// Replaying it twice is a no-op, which is what makes PostEditUndo safe to call for transactions
	// that had nothing to do with wiring -- and it fires for every one of them.
	TestFalse(TEXT("replaying the same tape again reports no change"), ReplaceEdges(*Doc, Tape));

	// A delete removes edges, and undoing it has to bring them back -- including edges the deleted node
	// SOURCED, which no pin reconcile could restore because the pin they land on is on another node.
	int32 Index = INDEX_NONE;
	TestTrue(TEXT("the node is removed"), RemoveNode(*Doc, TEXT("n3"), Index));
	TestEqual(TEXT("every edge touching the node is gone"), Edges(*Doc).Num(), 0);
	TestTrue(TEXT("replaying the tape restores them"), ReplaceEdges(*Doc, Tape));
	TestEqual(TEXT("all three edges are back, in document order, with their ids"),
		EdgeIds(*Doc), TEXT("e1,e2,e3"));

	// An emptied canvas: the tape is empty, and replaying it must leave `edges` present-but-empty rather
	// than removing the key, or a canvas whose last wire was undone would round-trip as a diff.
	TestTrue(TEXT("clearing every edge reports a change"), ReplaceEdges(*Doc, TEXT("[]")));
	TestTrue(TEXT("the emptied canvas keeps its edges key"), Doc->GetRoot()->HasField(TEXT("edges")));
	TestEqual(TEXT("and it is empty"), Edges(*Doc).Num(), 0);

	TestEqual(TEXT("an edgeless canvas produces an empty tape"), SerializeEdges(*Doc), FString());
	TestFalse(TEXT("replaying an empty tape over an empty array reports no change"),
		ReplaceEdges(*Doc, FString()));
	TestTrue(TEXT("and the key is still there"), Doc->GetRoot()->HasField(TEXT("edges")));

	// A tape this editor cannot read back is a bug in this editor. Applying part of it would leave the
	// document in a state no gesture produced, so it is refused whole.
	const FString Empty = Dump(*Doc);
	TestFalse(TEXT("an unparseable tape is refused"), ReplaceEdges(*Doc, TEXT("[ not json")));
	ExpectSameDocument(*this, TEXT("refused tape"), Empty, Dump(*Doc));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasBoardEditsRemoveNodeTest, "UnrealCanvas.CanvasEdits.RemoveNode", UnrealCanvasTest::Flags)

bool FUnrealCanvasBoardEditsRemoveNodeTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasBoardEditsTest;
	using namespace UnrealCanvasBoardEdits;

	const TSharedPtr<FUnrealCanvasBoardDoc> Doc = LoadFixture(*this);
	if (!Doc.IsValid())
	{
		return false;
	}

	const FString Original = Dump(*Doc);

	int32 Missing = 0;
	TestFalse(TEXT("removing a node that is not there reports nothing"),
		RemoveNode(*Doc, TEXT("nope"), Missing));
	TestEqual(TEXT("and reports no index"), Missing, static_cast<int32>(INDEX_NONE));
	ExpectSameDocument(*this, TEXT("removing an absent node"), Original, Dump(*Doc));

	// The node the fixture wires on both ends: n3 receives two edges and sources a third.
	const TSharedPtr<FJsonObject> Node = Doc->FindNodeById(TEXT("n3"));
	if (!TestTrue(TEXT("the fixture has the node"), Node.IsValid()))
	{
		return false;
	}

	int32 Index = INDEX_NONE;
	TestTrue(TEXT("the node is removed"), RemoveNode(*Doc, TEXT("n3"), Index));
	TestEqual(TEXT("its position in the document is reported"), Index, 2);
	TestEqual(TEXT("the other nodes keep their order"), NodeIds(*Doc), TEXT("n1,n2,n4"));
	TestFalse(TEXT("it is gone from the document"), Doc->FindNodeById(TEXT("n3")).IsValid());

	// Both ends. An edge whose source is gone is exactly the dangling wire FUnrealCanvasRunPlan reports, and
	// it is invisible in the editor -- the graph has no node to draw it from -- so only the file shows it.
	TestEqual(TEXT("every edge touching either end of it is gone"), EdgeWiring(*Doc), FString());

	// The undo: the node's own object goes back where it was. Same pointer, not a re-parse, which is
	// what keeps the graph node, the details panel and the document looking at one object.
	TestTrue(TEXT("the node is restored"), InsertNode(*Doc, Node, Index));
	TestEqual(TEXT("at the index it was removed from"), NodeIds(*Doc), TEXT("n1,n2,n3,n4"));
	TestTrue(TEXT("as the same object the caller kept"), Doc->FindNodeById(TEXT("n3")) == Node);

	// Restoring the wiring is the tape's job, so at this point the document is the original minus its
	// edges -- which is exactly what a delete-then-undo replays, in that order.
	TestFalse(TEXT("re-inserting a node the document already has is refused"),
		InsertNode(*Doc, Node, Index));

	// Out of range is clamped, not refused: the recorded index came from a delete that may have been
	// followed by other edits, and putting the node back at the end beats not putting it back.
	int32 LoneIndex = INDEX_NONE;
	const TSharedPtr<FJsonObject> Lone = Doc->FindNodeById(TEXT("n1"));
	TestTrue(TEXT("a second node is removed"), RemoveNode(*Doc, TEXT("n1"), LoneIndex));
	TestTrue(TEXT("and re-inserted past the end of the array"), InsertNode(*Doc, Lone, 99));
	TestEqual(TEXT("landing at the end rather than nowhere"), NodeIds(*Doc), TEXT("n2,n3,n4,n1"));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasBoardEditsDeleteUndoTest, "UnrealCanvas.CanvasEdits.DeleteUndo", UnrealCanvasTest::Flags)

bool FUnrealCanvasBoardEditsDeleteUndoTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasBoardEditsTest;
	using namespace UnrealCanvasBoardEdits;

	const TSharedPtr<FUnrealCanvasBoardDoc> Doc = LoadFixture(*this);
	if (!Doc.IsValid())
	{
		return false;
	}

	// The whole gesture, end to end, in the order the editor performs it: record the tape, delete every
	// selected node, then undo -- restore each node, then replay the tape. The assertion is the one that
	// matters and the one no amount of clicking proves: the document is the document it was.
	const FString Original = Dump(*Doc);
	const FString Tape = SerializeEdges(*Doc);

	TArray<TSharedPtr<FJsonObject>> Doomed;
	TArray<int32> Indices;
	for (const TCHAR* NodeId : { TEXT("n2"), TEXT("n3") })
	{
		const TSharedPtr<FJsonObject> Node = Doc->FindNodeById(NodeId);
		int32 Index = INDEX_NONE;
		if (TestTrue(TEXT("the node is removed"), RemoveNode(*Doc, NodeId, Index)))
		{
			Doomed.Add(Node);
			Indices.Add(Index);
		}
	}

	TestEqual(TEXT("the survivors keep their order"), NodeIds(*Doc), TEXT("n1,n4"));

	// Undone in reverse, the way a transaction replays: the second delete recorded its index against a
	// document the first had already shortened.
	for (int32 Slot = Doomed.Num() - 1; Slot >= 0; --Slot)
	{
		TestTrue(TEXT("the node is restored"), InsertNode(*Doc, Doomed[Slot], Indices[Slot]));
	}
	TestTrue(TEXT("the wiring is restored"), ReplaceEdges(*Doc, Tape));

	ExpectSameDocument(*this, TEXT("undo of a multi-node delete"), Original, Dump(*Doc));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasBoardEditsNodeSizeTest, "UnrealCanvas.CanvasEdits.NodeSize", UnrealCanvasTest::Flags)

bool FUnrealCanvasBoardEditsNodeSizeTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasBoardEditsTest;
	using namespace UnrealCanvasBoardEdits;

	const TSharedPtr<FUnrealCanvasBoardDoc> Doc = LoadFixture(*this);
	if (!Doc.IsValid())
	{
		return false;
	}

	const FString Original = Dump(*Doc);

	// ── The rounding contract, which is the reason this function is not two SetNumberField calls ──
	//
	// n2 is stored at 240.5 x 180. Merely *opening* a canvas in an editor whose sizes are ints must not
	// give it a diff, so a write that rounds to what is already there is refused and the fraction stays.
	TestFalse(TEXT("a size that rounds to what is stored is not a change"), SetNodeSize(*Doc, TEXT("n2"), 241, 180));
	TestEqual(TEXT("the fraction survives being written over"), SizeOf(*Doc, TEXT("n2")), TEXT("240.5 x 180.0"));
	ExpectSameDocument(*this, TEXT("a rounded no-op"), Original, Dump(*Doc));

	// Both axes at once, which is the guard against writing this as `WidthChanged || HeightChanged`: that
	// short-circuits and never looks at the second axis whenever the first one moved.
	TestTrue(TEXT("a real resize is a change"), SetNodeSize(*Doc, TEXT("n2"), 400, 300));
	TestEqual(TEXT("both axes are written"), SizeOf(*Doc, TEXT("n2")), TEXT("400.0 x 300.0"));

	// One axis, and only that axis. A node the web sized horizontally only is a real shape.
	TestTrue(TEXT("a one-axis resize is a change"), SetNodeSize(*Doc, TEXT("n2"), 400, 260));
	TestEqual(TEXT("the untouched axis is untouched"), SizeOf(*Doc, TEXT("n2")), TEXT("400.0 x 260.0"));

	// ── Zero-vs-absent, which undo makes reachable ──
	//
	// n1 has no size at all. Asking for none is therefore nothing to do -- not "write two zeroes".
	TestFalse(TEXT("clearing a node that has no size is not a change"), SetNodeSize(*Doc, TEXT("n1"), 0, 0));
	TestEqual(TEXT("n1 is still unsized"), SizeOf(*Doc, TEXT("n1")), TEXT("unset x unset"));

	// A zero axis is not written as 0, so a first resize on one axis leaves the other genuinely absent
	// rather than collapsed to a sliver.
	TestTrue(TEXT("an unsized node gains a size"), SetNodeSize(*Doc, TEXT("n1"), 320, 0));
	TestEqual(TEXT("only the axis asked for exists"), SizeOf(*Doc, TEXT("n1")), TEXT("320.0 x unset"));

	// And the reverse: an axis dropped to zero has its key REMOVED. This is what an undo of a resize on a
	// never-sized node has to be able to express -- there is no number that means "content-sized".
	TestTrue(TEXT("a zero axis removes its key"), SetNodeSize(*Doc, TEXT("n1"), 0, 240));
	TestEqual(TEXT("the cleared axis is absent, not zero"), SizeOf(*Doc, TEXT("n1")), TEXT("unset x 240.0"));

	// Which makes the whole gesture reversible: n1 ends up exactly as unsized as it started, and n2's
	// fraction is the only thing this test permanently changed.
	TestTrue(TEXT("clearing both axes is a change"), SetNodeSize(*Doc, TEXT("n1"), 0, 0));
	TestEqual(TEXT("n1 is unsized again"), SizeOf(*Doc, TEXT("n1")), TEXT("unset x unset"));

	// A node this canvas does not have is a refusal, not a crash and not a new node.
	const FString BeforeUnknown = Dump(*Doc);
	TestFalse(TEXT("an unknown node is refused"), SetNodeSize(*Doc, TEXT("nope"), 100, 100));
	ExpectSameDocument(*this, TEXT("a refused resize"), BeforeUnknown, Dump(*Doc));

	// Restoring n2 to the size it was leaves ONE difference from the original document -- the fraction is
	// gone, because 240.5 is not a size this editor can name. Asserted rather than glossed over: it is the
	// only value a Slate resize is allowed to lose, and if that list ever grows this fails.
	TestTrue(TEXT("n2 goes back to its rounded size"), SetNodeSize(*Doc, TEXT("n2"), 241, 180));
	TestEqual(TEXT("the fraction is the only casualty"), SizeOf(*Doc, TEXT("n2")), TEXT("241.0 x 180.0"));

	return true;
}

/**
 * Renaming a node, and the one thing about it that is not obvious: clearing.
 *
 * `name` is the first key in this document format where absent and empty are different facts a USER
 * can reach. A node with no `name` is titled by its kind's label in both UIs and keeps following that
 * label if the kind is ever relabelled; a node whose `name` is `""` draws an empty title bar. Undo is
 * what makes the difference reachable -- renaming a never-named node and pressing Ctrl+Z has to leave
 * the document byte-identical, which means removing the key rather than writing an empty string -- and
 * that is a property no amount of clicking in the editor would surface, because both spellings LOOK
 * the same on screen.
 *
 * The case-sensitivity assertion is here for a narrower reason: FString compares case-insensitively by
 * default, so the obvious implementation silently swallows `Hero` -> `hero`, which is a rename someone
 * made on purpose.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasBoardEditsNodeNameTest, "UnrealCanvas.CanvasEdits.NodeName", UnrealCanvasTest::Flags)

bool FUnrealCanvasBoardEditsNodeNameTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasBoardEditsTest;
	using namespace UnrealCanvasBoardEdits;

	const TSharedPtr<FUnrealCanvasBoardDoc> Doc = LoadFixture(*this);
	if (!Doc.IsValid())
	{
		return false;
	}

	const FString Original = Dump(*Doc);

	// Every node in the fixture is unnamed, which is the normal state of a canvas: the web only
	// writes `name` once a user renames something.
	TestEqual(TEXT("a fixture node starts unnamed"), NameOf(*Doc, TEXT("n1")), TEXT("unset"));

	// Clearing a name that was never there is nothing to do -- NOT "write an empty string".
	TestFalse(TEXT("clearing an unnamed node is not a change"), SetNodeName(*Doc, TEXT("n1"), FString()));
	ExpectSameDocument(*this, TEXT("a no-op clear"), Original, Dump(*Doc));

	TestTrue(TEXT("naming a node is a change"), SetNodeName(*Doc, TEXT("n1"), TEXT("Hero prompt")));
	TestEqual(TEXT("and the name is what was asked for"), NameOf(*Doc, TEXT("n1")), TEXT("\"Hero prompt\""));

	TestFalse(TEXT("writing the same name again is not a change"), SetNodeName(*Doc, TEXT("n1"), TEXT("Hero prompt")));

	// The case trap. `Equals` without ESearchCase::CaseSensitive answers true here, so an implementation
	// that used the default would report "no change" and leave the old spelling on screen.
	TestTrue(TEXT("a case-only rename is a change"), SetNodeName(*Doc, TEXT("n1"), TEXT("hero prompt")));
	TestEqual(TEXT("and the new casing is stored"), NameOf(*Doc, TEXT("n1")), TEXT("\"hero prompt\""));

	// The undo shape: back to unnamed REMOVES the key, so the document is the one it started as. This is
	// the assertion the whole test exists for -- an implementation writing `"name": ""` would pass every
	// line above and fail here, and in the editor it would look correct.
	TestTrue(TEXT("clearing a named node is a change"), SetNodeName(*Doc, TEXT("n1"), FString()));
	TestEqual(TEXT("the key is gone, not empty"), NameOf(*Doc, TEXT("n1")), TEXT("unset"));
	ExpectSameDocument(*this, TEXT("a rename fully undone"), Original, Dump(*Doc));

	// A node this canvas does not have is a refusal, not a crash and not a new node.
	TestFalse(TEXT("an unknown node is refused"), SetNodeName(*Doc, TEXT("nope"), TEXT("Ghost")));
	ExpectSameDocument(*this, TEXT("a refused rename"), Original, Dump(*Doc));

	return true;
}

/**
 * Dropping a pin from a node record, and putting the whole array back.
 *
 * The additive half of this pair has been exercised since bundle members grew; the removal half is
 * new, because until a model change could retire a schema's pins nothing in the editor ever took one
 * away. Three things are worth an assertion and none of them are visible in a working editor: that a
 * removal touches ONE node's ONE pin and nothing else in the document, that the `pins` key survives
 * its last pin (a node with `pins: []` and a node with no `pins` are the same fact to both UIs, and
 * the round-trip contract is to make the smallest edit that expresses the change), and that the
 * snapshot round trip can express a removal at all -- `ParamsSnapshot`'s sibling was written for
 * additions, where "restore the array" and "restore the array minus one" happen to look alike.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasBoardEditsRemovePinTest, "UnrealCanvas.CanvasEdits.RemovePin", UnrealCanvasTest::Flags)

bool FUnrealCanvasBoardEditsRemovePinTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasBoardEditsTest;
	using namespace UnrealCanvasBoardEdits;

	const TSharedPtr<FUnrealCanvasBoardDoc> Doc = LoadFixture(*this);
	if (!Doc.IsValid())
	{
		return false;
	}

	/** A node's pin ids, in document order; `<none>` when the node carries no pins array at all. */
	auto PinIds = [&Doc](const TCHAR* NodeId)
	{
		const TSharedPtr<FJsonObject> Node = Doc->FindNodeById(NodeId);
		if (!Node.IsValid())
		{
			return FString(TEXT("<no node>"));
		}
		const TArray<TSharedPtr<FJsonValue>>* Pins = nullptr;
		if (!Node->TryGetArrayField(TEXT("pins"), Pins) || !Pins)
		{
			return FString(TEXT("<none>"));
		}
		TArray<FString> Ids;
		for (const TSharedPtr<FJsonValue>& Value : *Pins)
		{
			const TSharedPtr<FJsonObject>* Pin = nullptr;
			Ids.Add(Value.IsValid() && Value->TryGetObject(Pin) && Pin
				? (*Pin)->GetStringField(TEXT("id")) : FString(TEXT("<invalid>")));
		}
		return Ids.Num() > 0 ? FString::Join(Ids, TEXT(",")) : FString(TEXT("[]"));
	};

	auto MakePin = [](const TCHAR* Id, const TCHAR* Name)
	{
		const TSharedRef<FJsonObject> Pin = MakeShared<FJsonObject>();
		Pin->SetStringField(TEXT("id"), Id);
		Pin->SetStringField(TEXT("name"), Name);
		Pin->SetStringField(TEXT("dataType"), TEXT("image"));
		Pin->SetStringField(TEXT("direction"), TEXT("input"));
		Pin->SetBoolField(TEXT("systemManaged"), true);
		return Pin;
	};

	const FString Original = Dump(*Doc);

	// Every refusal, before anything is added: an unknown node, an unknown pin, a node with no pins
	// array. All three must be no-ops on the DOCUMENT, not merely false returns -- a "failed" edit that
	// still created an empty `pins` key would be a diff in every canvas the editor merely looked at.
	TestFalse(TEXT("an unknown node is refused"), RemoveNodePin(*Doc, TEXT("nope"), TEXT("p1")));
	TestFalse(TEXT("a node with no pins array is refused"), RemoveNodePin(*Doc, TEXT("n3"), TEXT("p1")));
	TestEqual(TEXT("and no pins array is invented"), PinIds(TEXT("n3")), TEXT("<none>"));
	ExpectSameDocument(*this, TEXT("refused removals"), Original, Dump(*Doc));

	TestTrue(TEXT("a pin is appended"), AppendNodePin(*Doc, TEXT("n3"), MakePin(TEXT("p1"), TEXT("images_1"))));
	TestTrue(TEXT("and a second"), AppendNodePin(*Doc, TEXT("n3"), MakePin(TEXT("p2"), TEXT("images_2"))));
	TestEqual(TEXT("both are there, in order"), PinIds(TEXT("n3")), TEXT("p1,p2"));

	const FString TwoPins = Dump(*Doc);
	TestFalse(TEXT("an unknown pin id is refused"), RemoveNodePin(*Doc, TEXT("n3"), TEXT("p9")));
	TestFalse(TEXT("an empty pin id is refused"), RemoveNodePin(*Doc, TEXT("n3"), FString()));
	ExpectSameDocument(*this, TEXT("a refused pin removal"), TwoPins, Dump(*Doc));

	// The snapshot a transaction would carry, taken BEFORE the removal -- which is the whole point of
	// the pair, and the ordering a caller gets wrong exactly once.
	const FString Snapshot = SerializeNodePins(Doc->FindNodeById(TEXT("n3")));

	TestTrue(TEXT("the first pin is removed"), RemoveNodePin(*Doc, TEXT("n3"), TEXT("p1")));
	TestEqual(TEXT("leaving the second, still in order"), PinIds(TEXT("n3")), TEXT("p2"));

	// Nothing else moved. n3 is the fixture's most-wired node, and a removal that reached its EDGES
	// would produce the dangling wire this file exists to prevent -- RemoveNodePin deliberately does not
	// touch them, which is safe only while its callers remove unwired pins.
	TestEqual(TEXT("the wiring is untouched"), EdgeWiring(*Doc),
		TEXT("n1.text>n3.prompt,n2.image>n3.images,n3.image>n4.image"));
	TestEqual(TEXT("no other node grew pins"), PinIds(TEXT("n1")), TEXT("<none>"));

	// The last pin leaves the array behind rather than the key.
	TestTrue(TEXT("the last pin is removed"), RemoveNodePin(*Doc, TEXT("n3"), TEXT("p2")));
	TestEqual(TEXT("the array stays, empty"), PinIds(TEXT("n3")), TEXT("[]"));

	// Undo: the snapshot restores both, and the document is byte-for-byte the two-pin one again.
	TestTrue(TEXT("the snapshot restores the pins"), ReplaceNodePins(*Doc, TEXT("n3"), Snapshot));
	TestEqual(TEXT("both, in their original order"), PinIds(TEXT("n3")), TEXT("p1,p2"));
	ExpectSameDocument(*this, TEXT("undo of two removals"), TwoPins, Dump(*Doc));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
