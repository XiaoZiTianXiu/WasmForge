// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasFaceLayout.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "UnrealCanvasTestFlags.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

/**
 * The face reader and solver, against the rules the web UI's face actually follows.
 *
 * A face is the one part of this editor that reproduces someone else's layout engine rather than
 * choosing its own, so "it looks about right" is not a passing grade -- a workflow authored in the
 * web UI has to come out at the same proportions here or coexistence is a claim instead of a fact.
 * The arithmetic is therefore asserted against numbers worked out by hand from the flex rules in
 * `WorkflowFaceLayout.tsx`, not against whatever this implementation happens to produce.
 *
 * Headless on purpose: none of this needs Slate, which is exactly why the solver lives in
 * UnrealCanvasClient. The widget is verified separately, by driving the editor.
 */
namespace UnrealCanvasFaceLayoutTest
{
	TSharedPtr<FJsonObject> ParseObject(const FString& Json)
	{
		TSharedPtr<FJsonObject> Object;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
		return FJsonSerializer::Deserialize(Reader, Object) ? Object : nullptr;
	}

	/** One solved leaf box, by ref key, at the tolerance floating-point layout deserves. */
	void ExpectBox(
		FAutomationTestBase& Test,
		const TMap<FString, FVector2f>& Boxes,
		const TCHAR* Key,
		float ExpectedW,
		float ExpectedH)
	{
		const FVector2f* Box = Boxes.Find(Key);
		if (!Box)
		{
			Test.AddError(FString::Printf(TEXT("no box was solved for leaf '%s'"), Key));
			return;
		}
		Test.TestEqual(*FString::Printf(TEXT("%s width"), Key), Box->X, ExpectedW, 0.01f);
		Test.TestEqual(*FString::Printf(TEXT("%s height"), Key), Box->Y, ExpectedH, 0.01f);
	}

	/** One solved leaf rect -- where it lands as well as how big it is -- in the coordinate space of
	 *  the very box the face was solved for, inset included. */
	void ExpectRect(
		FAutomationTestBase& Test,
		const TMap<FString, FBox2f>& Rects,
		const TCHAR* Key,
		float ExpectedX,
		float ExpectedY,
		float ExpectedW,
		float ExpectedH)
	{
		const FBox2f* Rect = Rects.Find(Key);
		if (!Rect)
		{
			Test.AddError(FString::Printf(TEXT("no rect was solved for leaf '%s'"), Key));
			return;
		}
		Test.TestEqual(*FString::Printf(TEXT("%s x"), Key), Rect->Min.X, ExpectedX, 0.01f);
		Test.TestEqual(*FString::Printf(TEXT("%s y"), Key), Rect->Min.Y, ExpectedY, 0.01f);
		Test.TestEqual(*FString::Printf(TEXT("%s width"), Key), Rect->GetSize().X, ExpectedW, 0.01f);
		Test.TestEqual(*FString::Printf(TEXT("%s height"), Key), Rect->GetSize().Y, ExpectedH, 0.01f);
	}

	/**
	 * The two entry points must not drift apart: SolveLeafBoxes is documented as "the sizes of
	 * SolveLeafRects", and they are consumed by different halves of the system -- the widget arranges
	 * from the rects, the corpus gate diffs the boxes against the web's own layout code. If only the
	 * boxes were checked, the arrangement could go wrong while every gate stayed green.
	 *
	 * Also the only place the ORIGINS are sanity-checked. A size is validated everywhere; an offset is
	 * seen by nothing but the arrangement, and a NaN there moves a tile off the node instead of
	 * resizing it.
	 */
	void ExpectRectsAgreeWithBoxes(
		FAutomationTestBase& Test,
		const FString& What,
		const FUnrealCanvasFace& Face,
		float Width,
		float Height,
		float Gap)
	{
		const TMap<FString, FBox2f> Rects = Face.SolveLeafRects(Width, Height, Gap);
		const TMap<FString, FVector2f> Boxes = Face.SolveLeafBoxes(Width, Height, Gap);

		Test.TestEqual(*FString::Printf(TEXT("%s: one rect per box"), *What), Rects.Num(), Boxes.Num());

		for (const TPair<FString, FVector2f>& Box : Boxes)
		{
			const FBox2f* Rect = Rects.Find(Box.Key);
			if (!Rect)
			{
				Test.AddError(FString::Printf(TEXT("%s: leaf '%s' has a box but no rect"), *What, *Box.Key));
				continue;
			}

			Test.TestEqual(*FString::Printf(TEXT("%s: %s rect width matches its box"), *What, *Box.Key),
				Rect->GetSize().X, Box.Value.X, 0.01f);
			Test.TestEqual(*FString::Printf(TEXT("%s: %s rect height matches its box"), *What, *Box.Key),
				Rect->GetSize().Y, Box.Value.Y, 0.01f);

			if (!FMath::IsFinite(Rect->Min.X) || !FMath::IsFinite(Rect->Min.Y))
			{
				Test.AddError(FString::Printf(TEXT("%s: leaf '%s' lands at (%f, %f)"),
					*What, *Box.Key, Rect->Min.X, Rect->Min.Y));
			}
		}
	}

	/** The refs a layout puts on screen, as keys, in reading order. */
	TArray<FString> LeafKeys(const FUnrealCanvasFace& Face)
	{
		TArray<FUnrealCanvasFaceTileRef> Refs;
		if (Face.Layout.IsValid())
		{
			Face.Layout->CollectLeafRefs(Refs);
		}
		TArray<FString> Keys;
		Keys.Reserve(Refs.Num());
		for (const FUnrealCanvasFaceTileRef& Ref : Refs)
		{
			Keys.Add(Ref.Key());
		}
		return Keys;
	}

	/** The divider naming a given split and seam. Looked up rather than indexed, because the walk's
	 *  depth-first order is an implementation detail and a test that encodes it fails on a refactor
	 *  that changed nothing a user could see. */
	const FUnrealCanvasFaceDivider* FindDivider(
		const FUnrealCanvasFaceArrangement& Arrangement, const TArray<int32>& Path, int32 Index)
	{
		for (const FUnrealCanvasFaceDivider& Divider : Arrangement.Dividers)
		{
			if (Divider.Index == Index && Divider.Path == Path)
			{
				return &Divider;
			}
		}
		return nullptr;
	}

	void ExpectDivider(
		FAutomationTestBase& Test,
		const FUnrealCanvasFaceArrangement& Arrangement,
		const TCHAR* What,
		const TArray<int32>& Path,
		int32 Index,
		float MinX, float MinY, float MaxX, float MaxY,
		float SplitExtent,
		bool bAdjustable)
	{
		const FUnrealCanvasFaceDivider* Divider = FindDivider(Arrangement, Path, Index);
		if (!Divider)
		{
			Test.AddError(FString::Printf(TEXT("%s: no divider at seam %d"), What, Index));
			return;
		}

		Test.TestEqual(*FString::Printf(TEXT("%s: min x"), What), Divider->Rect.Min.X, MinX, 0.01f);
		Test.TestEqual(*FString::Printf(TEXT("%s: min y"), What), Divider->Rect.Min.Y, MinY, 0.01f);
		Test.TestEqual(*FString::Printf(TEXT("%s: max x"), What), Divider->Rect.Max.X, MaxX, 0.01f);
		Test.TestEqual(*FString::Printf(TEXT("%s: max y"), What), Divider->Rect.Max.Y, MaxY, 0.01f);
		Test.TestEqual(*FString::Printf(TEXT("%s: split extent"), What), Divider->SplitExtent, SplitExtent, 0.01f);
		Test.TestEqual(*FString::Printf(TEXT("%s: adjustable"), What), Divider->bAdjustable, bAdjustable);
	}
}

// ── Reading a face off a node ────────────────────────────────────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasFaceParseTest, "UnrealCanvas.FaceLayout.Parse", UnrealCanvasTest::Flags)

bool FUnrealCanvasFaceParseTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasFaceLayoutTest;

	// Every entry here is a rule, not a plausible document: an input tile with one axis fixed, a
	// trigger owning two leaves, a trigger-only entry owning just its button, an entry with the flag
	// but the wrong role, and an entry with no placement at all.
	static const TCHAR* NodeJson = TEXT(R"JSON(
	{
		"id": "wf-1",
		"kind": "workflow",
		"params": {
			"subgraphId": "child-canvas-1",
			"exposedNodes": [
				{
					"nodeId": "a", "role": "input", "label": "Prompt",
					"gridPosition": { "row": 0, "col": 0 },
					"tile": { "width": 220, "hideLabel": true }
				},
				{
					"nodeId": "b", "role": "viewer", "trigger": true,
					"gridPosition": { "row": 1, "col": 0 },
					"tile": { "height": 180 },
					"triggerTile": { "width": 120, "height": 32 }
				},
				{
					"nodeId": "c", "role": "viewer", "trigger": true,
					"gridPosition": { "row": 2, "col": 0 },
					"tile": { "triggerOnly": true }
				},
				{
					"nodeId": "d", "role": "output", "trigger": true,
					"gridPosition": { "row": 3, "col": 0 }
				},
				{ "nodeId": "e", "role": "viewer", "tile": { "width": 999 } }
			],
			"exposedInputPreviews": [ { "pinId": "pin-1" } ],
			"faceLayout": {
				"type": "split", "direction": "column", "children": [
					{ "weight": 1, "node": { "type": "leaf", "ref": { "kind": "node", "nodeId": "a" } } },
					{ "weight": 2, "node": { "type": "leaf", "ref": { "kind": "trigger", "nodeId": "b" } } },
					{ "weight": 1, "node": { "type": "leaf", "ref": { "kind": "preview", "pinId": "pin-1" } } }
				]
			}
		}
	})JSON");

	const TSharedPtr<FJsonObject> Node = ParseObject(NodeJson);
	if (!TestTrue(TEXT("the fixture parses"), Node.IsValid()))
	{
		return false;
	}

	const FUnrealCanvasFace Face = FUnrealCanvasFace::FromNodeJson(Node);
	TestTrue(TEXT("the face is valid"), Face.IsValid());
	TestEqual(TEXT("child canvas id"), Face.ChildCanvasId, TEXT("child-canvas-1"));
	TestEqual(TEXT("entry count"), Face.Tiles.Num(), 5);
	TestEqual(TEXT("preview pin count"), Face.PreviewPinIds.Num(), 1);

	// An unset axis is not a zero-sized one. This is the whole sizing model, and reading an absent
	// `width` as 0 would collapse every filling tile in the product.
	if (const FUnrealCanvasFaceTile* A = Face.FindPlacedTile(TEXT("a")))
	{
		TestTrue(TEXT("a is an input tile"), A->bInputRole);
		TestTrue(TEXT("a hides its label"), A->bHideLabel);
		TestTrue(TEXT("a has a fixed width"), A->Width.IsSet());
		TestEqual(TEXT("a's fixed width"), A->Width.Get(0.f), 220.f, 0.01f);
		TestFalse(TEXT("a's height fills"), A->Height.IsSet());
	}
	else
	{
		AddError(TEXT("entry 'a' was not read as placed"));
	}

	// A trigger entry owns TWO leaves sized independently -- its viewer tile and its button.
	if (const FUnrealCanvasFaceTile* B = Face.FindPlacedTile(TEXT("b")))
	{
		TestTrue(TEXT("b carries a trigger"), B->bTrigger);
		TestFalse(TEXT("b is not trigger-only"), B->bTriggerOnly);
		TestEqual(TEXT("b's tile height"), B->Height.Get(0.f), 180.f, 0.01f);
		TestFalse(TEXT("b's tile width fills"), B->Width.IsSet());
		TestEqual(TEXT("b's trigger width"), B->TriggerWidth.Get(0.f), 120.f, 0.01f);
		TestEqual(TEXT("b's trigger height"), B->TriggerHeight.Get(0.f), 32.f, 0.01f);

		TArray<FUnrealCanvasFaceTileRef> Owned;
		B->CollectOwnedRefs(Owned);
		TestEqual(TEXT("b owns two leaves"), Owned.Num(), 2);
	}
	else
	{
		AddError(TEXT("entry 'b' was not read as placed"));
	}

	// Trigger-only: the button IS the tile, so there is no Node leaf to own.
	if (const FUnrealCanvasFaceTile* C = Face.FindPlacedTile(TEXT("c")))
	{
		TestTrue(TEXT("c is trigger-only"), C->bTriggerOnly);
		TArray<FUnrealCanvasFaceTileRef> Owned;
		C->CollectOwnedRefs(Owned);
		if (TestEqual(TEXT("c owns one leaf"), Owned.Num(), 1))
		{
			TestTrue(TEXT("c's leaf is the button"), Owned[0].Kind == EUnrealCanvasFaceRefKind::Trigger);
		}
	}
	else
	{
		AddError(TEXT("entry 'c' was not read as placed"));
	}

	// The role must be exactly "viewer" for the trigger flag to count. Reading it on any other role
	// would resurrect a Generate button somewhere the web UI does not draw one.
	if (const FUnrealCanvasFaceTile* D = Face.FindPlacedTile(TEXT("d")))
	{
		TestFalse(TEXT("d's trigger flag is ignored on a non-viewer role"), D->bTrigger);
	}
	else
	{
		AddError(TEXT("entry 'd' was not read as placed"));
	}

	// Exposed but not placed. Placement answers the CONTENT question and nothing else: 'e' has no tile
	// to draw, but if a layout named it, its authored 999px would still shape the face. Sizing therefore
	// reads every entry, exactly as the web's `fixedLeafSizeFor(exposedNodes)` does -- filtering here
	// would quietly turn such a tile into a filling one and reflow every sibling around it.
	TestTrue(TEXT("e is exposed but unplaced"), Face.FindPlacedTile(TEXT("e")) == nullptr);
	TestTrue(TEXT("e is still on the entry list"), Face.FindTile(TEXT("e")) != nullptr);
	TestEqual(TEXT("an unplaced entry still carries its authored size"),
		Face.FixedLeafSize(FUnrealCanvasFaceTileRef{ EUnrealCanvasFaceRefKind::Node, TEXT("e") }, EUnrealCanvasFaceAxis::Row).Get(0.f),
		999.f, 0.01f);
	TestFalse(TEXT("an entry that does not exist has no size"),
		Face.FixedLeafSize(FUnrealCanvasFaceTileRef{ EUnrealCanvasFaceRefKind::Node, TEXT("nope") }, EUnrealCanvasFaceAxis::Row).IsSet());

	// Previews carry no tile settings and always fill, on both axes.
	const FUnrealCanvasFaceTileRef PreviewRef{ EUnrealCanvasFaceRefKind::Preview, TEXT("pin-1") };
	TestFalse(TEXT("a preview never fixes its width"), Face.FixedLeafSize(PreviewRef, EUnrealCanvasFaceAxis::Row).IsSet());
	TestFalse(TEXT("a preview never fixes its height"), Face.FixedLeafSize(PreviewRef, EUnrealCanvasFaceAxis::Column).IsSet());

	// Kind-prefixed keys: b's viewer tile and b's button must never alias.
	const TArray<FString> Keys = LeafKeys(Face);
	if (TestEqual(TEXT("leaf count"), Keys.Num(), 3))
	{
		TestEqual(TEXT("leaf 0"), Keys[0], TEXT("node:a"));
		TestEqual(TEXT("leaf 1"), Keys[1], TEXT("trigger:b"));
		TestEqual(TEXT("leaf 2"), Keys[2], TEXT("preview:pin-1"));
	}

	// A malformed tree reads as "no face" rather than as a half-built one: a leaf with no id, a split
	// with nothing under it, and a one-child split (which collapses so the solver never sees a split
	// that does not actually divide).
	TestFalse(TEXT("a leaf with no id is rejected"),
		FUnrealCanvasFaceLayoutNode::FromJson(MakeShared<FJsonValueObject>(
			ParseObject(TEXT(R"({ "type": "leaf", "ref": { "kind": "node" } })")))).IsValid());
	TestFalse(TEXT("an empty split is rejected"),
		FUnrealCanvasFaceLayoutNode::FromJson(MakeShared<FJsonValueObject>(
			ParseObject(TEXT(R"({ "type": "split", "direction": "row", "children": [] })")))).IsValid());

	const TSharedPtr<FUnrealCanvasFaceLayoutNode> Collapsed = FUnrealCanvasFaceLayoutNode::FromJson(
		MakeShared<FJsonValueObject>(ParseObject(TEXT(
			R"({ "type": "split", "direction": "row", "children": [
				{ "weight": 1, "node": { "type": "leaf", "ref": { "kind": "node", "nodeId": "x" } } } ] })"))));
	if (TestTrue(TEXT("a one-child split parses"), Collapsed.IsValid()))
	{
		TestTrue(TEXT("a one-child split collapses to its child"), Collapsed->bLeaf);
	}

	return true;
}

// ── Authored vs migrated ─────────────────────────────────────────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasFaceAuthoredVsMigratedTest, "UnrealCanvas.FaceLayout.AuthoredVsMigrated", UnrealCanvasTest::Flags)

bool FUnrealCanvasFaceAuthoredVsMigratedTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasFaceLayoutTest;

	// Three tiles in two grid bands, used by every case below.
	static const TCHAR* Entries = TEXT(R"JSON(
		"exposedNodes": [
			{ "nodeId": "a", "role": "viewer", "gridPosition": { "row": 0, "col": 0 } },
			{ "nodeId": "b", "role": "viewer", "gridPosition": { "row": 0, "col": 1 } },
			{ "nodeId": "c", "role": "viewer", "gridPosition": { "row": 1, "col": 0 }, "gridSpan": { "colSpan": 2 } }
		])JSON");

	// ── No `faceLayout` key: a workflow that predates the designer, migrated from grid placement.
	{
		const FUnrealCanvasFace Face = FUnrealCanvasFace::FromNodeJson(ParseObject(
			FString::Printf(TEXT("{ \"params\": { \"subgraphId\": \"c1\", %s } }"), Entries)));

		TestTrue(TEXT("a pre-designer face is valid"), Face.IsValid());
		if (!TestTrue(TEXT("a pre-designer face has a migrated layout"), Face.Layout.IsValid()))
		{
			return false;
		}

		// Bands stack into a column; a band with more than one tile becomes a row.
		TestFalse(TEXT("the migrated root is a split"), Face.Layout->bLeaf);
		TestTrue(TEXT("the migrated root stacks"), Face.Layout->Direction == EUnrealCanvasFaceAxis::Column);
		if (TestEqual(TEXT("two grid bands"), Face.Layout->Children.Num(), 2))
		{
			const TSharedPtr<FUnrealCanvasFaceLayoutNode>& First = Face.Layout->Children[0].Node;
			TestTrue(TEXT("the first band is a row"), First.IsValid() && !First->bLeaf
				&& First->Direction == EUnrealCanvasFaceAxis::Row);
			TestTrue(TEXT("the second band is a lone tile"),
				Face.Layout->Children[1].Node.IsValid() && Face.Layout->Children[1].Node->bLeaf);
		}

		const TArray<FString> Keys = LeafKeys(Face);
		if (TestEqual(TEXT("three migrated leaves"), Keys.Num(), 3))
		{
			TestEqual(TEXT("migrated leaf 0"), Keys[0], TEXT("node:a"));
			TestEqual(TEXT("migrated leaf 1"), Keys[1], TEXT("node:b"));
			TestEqual(TEXT("migrated leaf 2"), Keys[2], TEXT("node:c"));
		}
	}

	// ── `faceLayout: null`: authored, then emptied. The PRESENCE of the key is the mark, not its
	// truthiness -- migrating here would resurrect tiles the author deliberately removed.
	{
		const FUnrealCanvasFace Face = FUnrealCanvasFace::FromNodeJson(ParseObject(
			FString::Printf(TEXT("{ \"params\": { \"subgraphId\": \"c1\", %s, \"faceLayout\": null } }"), Entries)));

		TestTrue(TEXT("an emptied face still reads its entries"), Face.Tiles.Num() == 3);
		TestFalse(TEXT("an emptied face has no layout"), Face.Layout.IsValid());
		TestFalse(TEXT("an emptied face is not valid"), Face.IsValid());
	}

	// ── An authored tree wins over grid placement, and may disagree with it entirely.
	{
		const FUnrealCanvasFace Face = FUnrealCanvasFace::FromNodeJson(ParseObject(FString::Printf(TEXT(
			"{ \"params\": { \"subgraphId\": \"c1\", %s, \"faceLayout\": "
			"{ \"type\": \"split\", \"direction\": \"row\", \"children\": ["
			"  { \"weight\": 1, \"node\": { \"type\": \"leaf\", \"ref\": { \"kind\": \"node\", \"nodeId\": \"c\" } } },"
			"  { \"weight\": 1, \"node\": { \"type\": \"leaf\", \"ref\": { \"kind\": \"node\", \"nodeId\": \"a\" } } } ] } } }"),
			Entries)));

		if (TestTrue(TEXT("the authored layout is used"), Face.Layout.IsValid()))
		{
			TestTrue(TEXT("the authored root is a row, not the grid's column"),
				!Face.Layout->bLeaf && Face.Layout->Direction == EUnrealCanvasFaceAxis::Row);
		}

		// 'b' is placed in the grid but absent from the authored tree: exposed, not shown. That must
		// stay true -- the authored tree is the face, and re-adding it from the grid would put a tile
		// back on screen that the author took off it.
		const TArray<FString> Keys = LeafKeys(Face);
		if (TestEqual(TEXT("only the authored leaves"), Keys.Num(), 2))
		{
			TestEqual(TEXT("authored leaf 0"), Keys[0], TEXT("node:c"));
			TestEqual(TEXT("authored leaf 1"), Keys[1], TEXT("node:a"));
		}
	}

	// ── A node with no face params at all. Every non-workflow node in the product takes this path, so
	// it must be cheap and silent rather than an error.
	{
		const FUnrealCanvasFace Face = FUnrealCanvasFace::FromNodeJson(ParseObject(
			TEXT(R"({ "id": "n1", "kind": "imageGenerator", "params": { "prompt": "hello" } })")));
		TestFalse(TEXT("an ordinary node has no face"), Face.IsValid());
		TestEqual(TEXT("an ordinary node exposes nothing"), Face.Tiles.Num(), 0);
	}

	// ── Entries but no placement and no authored tree: nothing to draw.
	{
		const FUnrealCanvasFace Face = FUnrealCanvasFace::FromNodeJson(ParseObject(TEXT(
			R"({ "params": { "subgraphId": "c1", "exposedNodes": [ { "nodeId": "a", "role": "viewer" } ] } })")));
		TestFalse(TEXT("unplaced entries alone are not a face"), Face.IsValid());
	}

	return true;
}

// ── The solver ───────────────────────────────────────────────────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasFaceSolverTest, "UnrealCanvas.FaceLayout.Solver", UnrealCanvasTest::Flags)

bool FUnrealCanvasFaceSolverTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasFaceLayoutTest;

	// ── Fixed basis, then growers share the rest by weight normalised over the growers alone.
	//
	// Row of [fixed 220 | fill w1 | fill w3] in a 608x200 body, gap 8.
	//   content       = 608 - 16 = 592 across, 200 - 16 = 184 down
	//   minus 2 gaps  = 576 to divide
	//   fixed claims  = 220        -> 356 free
	//   growers 1 : 3 -> 89 and 267
	{
		const FUnrealCanvasFace Face = FUnrealCanvasFace::FromNodeJson(ParseObject(TEXT(R"JSON(
		{
			"params": {
				"subgraphId": "c1",
				"exposedNodes": [
					{ "nodeId": "fix", "role": "input", "gridPosition": { "row": 0, "col": 0 }, "tile": { "width": 220 } },
					{ "nodeId": "one", "role": "viewer", "gridPosition": { "row": 0, "col": 1 } },
					{ "nodeId": "three", "role": "viewer", "gridPosition": { "row": 0, "col": 2 } }
				],
				"faceLayout": { "type": "split", "direction": "row", "children": [
					{ "weight": 1, "node": { "type": "leaf", "ref": { "kind": "node", "nodeId": "fix" } } },
					{ "weight": 1, "node": { "type": "leaf", "ref": { "kind": "node", "nodeId": "one" } } },
					{ "weight": 3, "node": { "type": "leaf", "ref": { "kind": "node", "nodeId": "three" } } }
				] }
			}
		})JSON")));

		if (!TestTrue(TEXT("the row fixture is a valid face"), Face.IsValid()))
		{
			return false;
		}

		// The fixed tile is not a grower, so a weight of 1 on it buys it nothing.
		TestFalse(TEXT("a fixed leaf cannot grow across"),
			Face.CanGrow(*Face.Layout->Children[0].Node, EUnrealCanvasFaceAxis::Row));
		TestTrue(TEXT("a fixed leaf still fills the other axis"),
			Face.CanGrow(*Face.Layout->Children[0].Node, EUnrealCanvasFaceAxis::Column));

		// The row's requirement is the one fixed target plus the gaps between all three children.
		TestEqual(TEXT("row min size"), Face.MinSize(*Face.Layout, EUnrealCanvasFaceAxis::Row, 8.f), 236.f, 0.01f);
		TestEqual(TEXT("column min size"), Face.MinSize(*Face.Layout, EUnrealCanvasFaceAxis::Column, 8.f), 0.f, 0.01f);

		const TMap<FString, FVector2f> Boxes = Face.SolveLeafBoxes(608.f, 200.f, 8.f);
		TestEqual(TEXT("three boxes solved"), Boxes.Num(), 3);
		ExpectBox(*this, Boxes, TEXT("node:fix"), 220.f, 184.f);
		ExpectBox(*this, Boxes, TEXT("node:one"), 89.f, 184.f);
		ExpectBox(*this, Boxes, TEXT("node:three"), 267.f, 184.f);

		// An axis with a fill tile is never pinned -- it absorbs, so the renderer stretches it, and an
		// axis that absorbs is never scaled either. Both axes here have fill, so nothing scales.
		TestFalse(TEXT("the row axis is not pinned"),
			Face.PinnedExtent(*Face.Layout, EUnrealCanvasFaceAxis::Row, 8.f).IsSet());

		const FVector2f Scale = Face.ScaleToFit(608.f, 200.f, 8.f);
		TestEqual(TEXT("an absorbing row axis is not scaled"), Scale.X, 1.f, 0.0001f);
		TestEqual(TEXT("an absorbing column axis is not scaled"), Scale.Y, 1.f, 0.0001f);

		// Fixed demand is per-axis: nothing fixed down the column, so no floor there, not even the inset.
		const FVector2f Demand = Face.FixedDemand(8.f);
		TestEqual(TEXT("fixed demand across"), Demand.X, 252.f, 0.01f);
		TestEqual(TEXT("fixed demand down"), Demand.Y, 0.f, 0.01f);
	}

	// ── An ALL-FILL split requires nothing -- seams included -- and keeps its whole grow share.
	//
	// The gap term used to be unconditional, so a multi-child split with no fixed leaf anywhere under
	// it reported `Gap * (n-1)` as a requirement. Both this solver and the web read `MinSize > 0` as
	// "carries fixed content", so that phantom bought the nested split an 8px flex basis it never
	// earned and gave `FixedDemand` a resize floor for an axis with nothing fixed on it.
	//
	// Neither the row fixture above nor any other reached it: they all test the CROSS axis of an
	// all-fill split, where the gaps are not summed. The web's suite had the identical hole, which is
	// how the bug outlived both. Nested row inside a row, all fill, is the shape that hits it.
	//
	//   content   = 640 - 16 = 624 across; minus 1 gap = 616 to divide, 1 : 1
	//   nested    = 308 -> minus its own gap = 300 -> a and b get 150 each
	//   was       = basis 8 for the nested row, so 312 / 304 and a = b = 152
	{
		const FUnrealCanvasFace Face = FUnrealCanvasFace::FromNodeJson(ParseObject(TEXT(R"JSON(
		{
			"params": {
				"subgraphId": "c1",
				"exposedNodes": [
					{ "nodeId": "a", "role": "viewer", "gridPosition": { "row": 0, "col": 0 } },
					{ "nodeId": "b", "role": "viewer", "gridPosition": { "row": 0, "col": 1 } },
					{ "nodeId": "c", "role": "viewer", "gridPosition": { "row": 0, "col": 2 } }
				],
				"faceLayout": { "type": "split", "direction": "row", "children": [
					{ "weight": 1, "node": { "type": "split", "direction": "row", "children": [
						{ "weight": 1, "node": { "type": "leaf", "ref": { "kind": "node", "nodeId": "a" } } },
						{ "weight": 1, "node": { "type": "leaf", "ref": { "kind": "node", "nodeId": "b" } } }
					] } },
					{ "weight": 1, "node": { "type": "leaf", "ref": { "kind": "node", "nodeId": "c" } } }
				] }
			}
		})JSON")));

		if (!TestTrue(TEXT("the all-fill fixture is a valid face"), Face.IsValid()))
		{
			return false;
		}

		TestEqual(TEXT("an all-fill split requires nothing along its own axis"),
			Face.MinSize(*Face.Layout, EUnrealCanvasFaceAxis::Row, 8.f), 0.f, 0.01f);
		TestEqual(TEXT("nor does the nested one"),
			Face.MinSize(*Face.Layout->Children[0].Node, EUnrealCanvasFaceAxis::Row, 8.f), 0.f, 0.01f);

		const FVector2f Demand = Face.FixedDemand(8.f);
		TestEqual(TEXT("no fixed tile, no floor across"), Demand.X, 0.f, 0.01f);
		TestEqual(TEXT("no fixed tile, no floor down"), Demand.Y, 0.f, 0.01f);

		const TMap<FString, FVector2f> Boxes = Face.SolveLeafBoxes(640.f, 480.f, 8.f);
		ExpectBox(*this, Boxes, TEXT("node:c"), 308.f, 464.f);
		ExpectBox(*this, Boxes, TEXT("node:a"), 150.f, 464.f);
		ExpectBox(*this, Boxes, TEXT("node:b"), 150.f, 464.f);
	}

	// ── Basis and grow are ADDITIVE, which is the rule the web's own predictor gets wrong.
	//
	// Row of [ column{ fixed-w 150 | fill } | fill ] in a 416x216 body, gap 8.
	//   content      = 400 x 200; minus 1 gap = 392 to divide
	//   the column claims 150 (its widest fixed leaf) AND still grows, because it contains a fill leaf
	//   free         = 242, split 1:1 -> 121 each
	//   so the column gets 150 + 121 = 271 and the lone fill gets 121.
	// Under an exclusive basis-or-grow model the column would take exactly 150 and the fill 242 --
	// the assertion on `node:solo` below is what tells the two models apart.
	{
		const FUnrealCanvasFace Face = FUnrealCanvasFace::FromNodeJson(ParseObject(TEXT(R"JSON(
		{
			"params": {
				"subgraphId": "c1",
				"exposedNodes": [
					{ "nodeId": "narrow", "role": "input", "gridPosition": { "row": 0, "col": 0 }, "tile": { "width": 150 } },
					{ "nodeId": "under", "role": "viewer", "gridPosition": { "row": 1, "col": 0 } },
					{ "nodeId": "solo", "role": "viewer", "gridPosition": { "row": 0, "col": 1 } }
				],
				"faceLayout": { "type": "split", "direction": "row", "children": [
					{ "weight": 1, "node": { "type": "split", "direction": "column", "children": [
						{ "weight": 1, "node": { "type": "leaf", "ref": { "kind": "node", "nodeId": "narrow" } } },
						{ "weight": 1, "node": { "type": "leaf", "ref": { "kind": "node", "nodeId": "under" } } }
					] } },
					{ "weight": 1, "node": { "type": "leaf", "ref": { "kind": "node", "nodeId": "solo" } } }
				] }
			}
		})JSON")));

		if (!TestTrue(TEXT("the nested fixture is a valid face"), Face.IsValid()))
		{
			return false;
		}

		// Across a column split the largest child wins, so the column requires the 150 its fixed tile
		// does -- and can still grow, because its other leaf fills.
		const FUnrealCanvasFaceLayoutNode& Column = *Face.Layout->Children[0].Node;
		TestEqual(TEXT("the column requires its widest fixed leaf"),
			Face.MinSize(Column, EUnrealCanvasFaceAxis::Row, 8.f), 150.f, 0.01f);
		TestTrue(TEXT("the column can still grow across"), Face.CanGrow(Column, EUnrealCanvasFaceAxis::Row));

		const TMap<FString, FVector2f> Boxes = Face.SolveLeafBoxes(416.f, 216.f, 8.f);
		TestEqual(TEXT("three boxes solved"), Boxes.Num(), 3);

		// The fixed tile reports exactly its authored width even though its slot is 271 wide: across
		// the split axis the renderer pins it rather than stretching it.
		ExpectBox(*this, Boxes, TEXT("node:narrow"), 150.f, 96.f);
		ExpectBox(*this, Boxes, TEXT("node:under"), 271.f, 96.f);
		ExpectBox(*this, Boxes, TEXT("node:solo"), 121.f, 200.f);
	}

	// ── An axis where EVERY tile is fixed: nothing absorbs, so the extent is fully determined -- and
	// therefore SCALED to fill the body rather than left stranded against its edge.
	{
		const FUnrealCanvasFace Face = FUnrealCanvasFace::FromNodeJson(ParseObject(TEXT(R"JSON(
		{
			"params": {
				"subgraphId": "c1",
				"exposedNodes": [
					{ "nodeId": "top", "role": "viewer", "gridPosition": { "row": 0, "col": 0 }, "tile": { "height": 100 } },
					{ "nodeId": "bottom", "role": "viewer", "gridPosition": { "row": 1, "col": 0 }, "tile": { "height": 60 } }
				],
				"faceLayout": { "type": "split", "direction": "column", "children": [
					{ "weight": 1, "node": { "type": "leaf", "ref": { "kind": "node", "nodeId": "top" } } },
					{ "weight": 5, "node": { "type": "leaf", "ref": { "kind": "node", "nodeId": "bottom" } } }
				] }
			}
		})JSON")));

		if (!TestTrue(TEXT("the fully-fixed fixture is a valid face"), Face.IsValid()))
		{
			return false;
		}

		TestFalse(TEXT("nothing grows down the column"), Face.CanGrow(*Face.Layout, EUnrealCanvasFaceAxis::Column));

		const TOptional<float> Pinned = Face.PinnedExtent(*Face.Layout, EUnrealCanvasFaceAxis::Column, 8.f);
		if (TestTrue(TEXT("the column axis is pinned"), Pinned.IsSet()))
		{
			TestEqual(TEXT("pinned to its fixed content plus the gap"), Pinned.GetValue(), 168.f, 0.01f);
		}

		// The whole column scales by 284/168 to fill the 300px body: 100 -> 169.05, 60 -> 101.43, and the
		// 8px gap -> 13.52, which sums back to exactly 284. Weights stay irrelevant -- a weight of 5 on
		// the short tile must not move it -- because scaling preserves the authored 100:60 ratio.
		// Across, the widths fill, so that axis is untouched.
		const FVector2f Scale = Face.ScaleToFit(400.f, 300.f, 8.f);
		TestEqual(TEXT("the fill axis is not scaled"), Scale.X, 1.f, 0.0001f);
		TestEqual(TEXT("the fully-fixed axis scales to fit"), Scale.Y, 284.f / 168.f, 0.0001f);

		const TMap<FString, FVector2f> Boxes = Face.SolveLeafBoxes(400.f, 300.f, 8.f);
		ExpectBox(*this, Boxes, TEXT("node:top"), 384.f, 169.0476f);
		ExpectBox(*this, Boxes, TEXT("node:bottom"), 384.f, 101.4286f);

		const FVector2f Demand = Face.FixedDemand(8.f);
		TestEqual(TEXT("no fixed demand across"), Demand.X, 0.f, 0.01f);
		TestEqual(TEXT("fixed demand down includes both insets"), Demand.Y, 184.f, 0.01f);
	}

	// ── A lone fixed leaf as the whole layout, which never passes through the split path.
	{
		const FUnrealCanvasFace Face = FUnrealCanvasFace::FromNodeJson(ParseObject(TEXT(R"JSON(
		{
			"params": {
				"subgraphId": "c1",
				"exposedNodes": [
					{ "nodeId": "only", "role": "viewer", "gridPosition": { "row": 0, "col": 0 },
					  "tile": { "width": 300, "height": 200 } }
				],
				"faceLayout": { "type": "leaf", "ref": { "kind": "node", "nodeId": "only" } }
			}
		})JSON")));

		if (!TestTrue(TEXT("a lone leaf is a valid face"), Face.IsValid()))
		{
			return false;
		}

		// Fixed on BOTH axes, so both scale -- up 984/300 across and down 84/200, which is the case that
		// proves the scale is per-axis rather than a single uniform factor. The face fills the body
		// exactly either way; a lone fixed tile never leaves dead space and never overflows.
		const FVector2f Scale = Face.ScaleToFit(1000.f, 100.f, 8.f);
		TestEqual(TEXT("scaled up across"), Scale.X, 984.f / 300.f, 0.0001f);
		TestEqual(TEXT("scaled down along"), Scale.Y, 84.f / 200.f, 0.0001f);

		const TMap<FString, FVector2f> Boxes = Face.SolveLeafBoxes(1000.f, 100.f, 8.f);
		ExpectBox(*this, Boxes, TEXT("node:only"), 984.f, 84.f);

		// Unscaled, the demand is still the authored px plus both insets -- that is a resize FLOOR, and
		// scaling is what happens above the floor, not a reason to lower it.

		const FVector2f Demand = Face.FixedDemand(8.f);
		TestEqual(TEXT("lone leaf demand across"), Demand.X, 316.f, 0.01f);
		TestEqual(TEXT("lone leaf demand down"), Demand.Y, 216.f, 0.01f);
	}

	// ── A trigger's button is sized by `triggerTile`, independently of the tile it belongs to.
	{
		const FUnrealCanvasFace Face = FUnrealCanvasFace::FromNodeJson(ParseObject(TEXT(R"JSON(
		{
			"params": {
				"subgraphId": "c1",
				"exposedNodes": [
					{ "nodeId": "gen", "role": "viewer", "trigger": true, "gridPosition": { "row": 0, "col": 0 },
					  "triggerTile": { "height": 32 } }
				],
				"faceLayout": { "type": "split", "direction": "column", "children": [
					{ "weight": 1, "node": { "type": "leaf", "ref": { "kind": "node", "nodeId": "gen" } } },
					{ "weight": 1, "node": { "type": "leaf", "ref": { "kind": "trigger", "nodeId": "gen" } } }
				] }
			}
		})JSON")));

		if (!TestTrue(TEXT("the trigger fixture is a valid face"), Face.IsValid()))
		{
			return false;
		}

		// 300 - 16 = 284 down, minus one gap = 276; the button claims 32, the viewer takes the rest.
		const TMap<FString, FVector2f> Boxes = Face.SolveLeafBoxes(400.f, 300.f, 8.f);
		ExpectBox(*this, Boxes, TEXT("node:gen"), 384.f, 244.f);
		ExpectBox(*this, Boxes, TEXT("trigger:gen"), 384.f, 32.f);
	}

	return true;
}

// ── Where each leaf lands ────────────────────────────────────────────────────

/**
 * The same solver, read for placement rather than size -- because the widget arranges from these
 * rects directly, so an offset that is off by a gap is a wrong picture even when every tile is
 * exactly the right size, and nothing in the size assertions above would notice.
 *
 * The last fixture is the reason this file grew a second test at all. An OVER-CONSTRAINED face --
 * fixed tiles demanding more room than the body they are drawn into -- is where the previous
 * implementation, a mirror of these rules built from nested SHorizontalBox/SVerticalBox slots,
 * disagreed with the web: a box panel floors a stretch slot at its content's desired size, so a leaf
 * the browser collapses to nothing was drawn 39px tall and pushed 513px of tiles through a 386px
 * body. The rule that closes it is asserted here in numbers rather than trusted to a panel: the fill
 * leaf comes out exactly ZERO, and the overflow is real and left visible to the widget's clipping.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasFaceRectsTest, "UnrealCanvas.FaceLayout.Rects", UnrealCanvasTest::Flags)

bool FUnrealCanvasFaceRectsTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasFaceLayoutTest;

	// ── Along the split the cursor advances by extent + gap; across it, everything starts at the
	// parent's edge. Same row fixture as the solver test, so the sizes are already known-good and the
	// only new claim is where they sit.
	{
		const FUnrealCanvasFace Face = FUnrealCanvasFace::FromNodeJson(ParseObject(TEXT(R"JSON(
		{
			"params": {
				"subgraphId": "c1",
				"exposedNodes": [
					{ "nodeId": "fix", "role": "input", "gridPosition": { "row": 0, "col": 0 }, "tile": { "width": 220 } },
					{ "nodeId": "one", "role": "viewer", "gridPosition": { "row": 0, "col": 1 } },
					{ "nodeId": "three", "role": "viewer", "gridPosition": { "row": 0, "col": 2 } }
				],
				"faceLayout": { "type": "split", "direction": "row", "children": [
					{ "weight": 1, "node": { "type": "leaf", "ref": { "kind": "node", "nodeId": "fix" } } },
					{ "weight": 1, "node": { "type": "leaf", "ref": { "kind": "node", "nodeId": "one" } } },
					{ "weight": 3, "node": { "type": "leaf", "ref": { "kind": "node", "nodeId": "three" } } }
				] }
			}
		})JSON")));

		if (!TestTrue(TEXT("the row fixture is a valid face"), Face.IsValid()))
		{
			return false;
		}

		// 220 + 8 -> 236, then 89 + 8 -> 333. The last tile ends at 600, one inset short of the 608
		// body, which is the check that the inset is applied on the FAR edge too and not just the near
		// one -- an inset that only lands at the origin looks correct until the face fills its space.
		const TMap<FString, FBox2f> Rects = Face.SolveLeafRects(608.f, 200.f, 8.f);
		TestEqual(TEXT("three rects solved"), Rects.Num(), 3);
		ExpectRect(*this, Rects, TEXT("node:fix"), 8.f, 8.f, 220.f, 184.f);
		ExpectRect(*this, Rects, TEXT("node:one"), 236.f, 8.f, 89.f, 184.f);
		ExpectRect(*this, Rects, TEXT("node:three"), 333.f, 8.f, 267.f, 184.f);

		ExpectRectsAgreeWithBoxes(*this, TEXT("row"), Face, 608.f, 200.f, 8.f);
	}

	// ── Nested splits, and a leaf pinned across its slot. The column is 271 wide; the 150px tile
	// inside it does not stretch to fill that, and lands at the slot's START rather than centred --
	// `align-items: stretch` acting on an item that has its own cross size is flex-start.
	{
		const FUnrealCanvasFace Face = FUnrealCanvasFace::FromNodeJson(ParseObject(TEXT(R"JSON(
		{
			"params": {
				"subgraphId": "c1",
				"exposedNodes": [
					{ "nodeId": "narrow", "role": "input", "gridPosition": { "row": 0, "col": 0 }, "tile": { "width": 150 } },
					{ "nodeId": "under", "role": "viewer", "gridPosition": { "row": 1, "col": 0 } },
					{ "nodeId": "solo", "role": "viewer", "gridPosition": { "row": 0, "col": 1 } }
				],
				"faceLayout": { "type": "split", "direction": "row", "children": [
					{ "weight": 1, "node": { "type": "split", "direction": "column", "children": [
						{ "weight": 1, "node": { "type": "leaf", "ref": { "kind": "node", "nodeId": "narrow" } } },
						{ "weight": 1, "node": { "type": "leaf", "ref": { "kind": "node", "nodeId": "under" } } }
					] } },
					{ "weight": 1, "node": { "type": "leaf", "ref": { "kind": "node", "nodeId": "solo" } } }
				] }
			}
		})JSON")));

		if (!TestTrue(TEXT("the nested fixture is a valid face"), Face.IsValid()))
		{
			return false;
		}

		const TMap<FString, FBox2f> Rects = Face.SolveLeafRects(416.f, 216.f, 8.f);

		// Both column children start at the inset, one below the other: 8, then 8 + 96 + 8.
		ExpectRect(*this, Rects, TEXT("node:narrow"), 8.f, 8.f, 150.f, 96.f);
		ExpectRect(*this, Rects, TEXT("node:under"), 8.f, 112.f, 271.f, 96.f);

		// And the row's second child begins after the column's FULL 271 -- past its widest leaf, not
		// past the 150px one that happens to sit at the top.
		ExpectRect(*this, Rects, TEXT("node:solo"), 287.f, 8.f, 121.f, 200.f);

		ExpectRectsAgreeWithBoxes(*this, TEXT("nested"), Face, 416.f, 216.f, 8.f);
	}

	// ── The inset lives OUTSIDE the scale-to-fit transform, the way the web's padding sits outside
	// its own transform: a face scaled by 1.69 keeps an 8px margin, not a 13.5px one. Same fully-fixed
	// column as the solver test, at the same 400x300.
	{
		const FUnrealCanvasFace Face = FUnrealCanvasFace::FromNodeJson(ParseObject(TEXT(R"JSON(
		{
			"params": {
				"subgraphId": "c1",
				"exposedNodes": [
					{ "nodeId": "top", "role": "viewer", "gridPosition": { "row": 0, "col": 0 }, "tile": { "height": 100 } },
					{ "nodeId": "bottom", "role": "viewer", "gridPosition": { "row": 1, "col": 0 }, "tile": { "height": 60 } }
				],
				"faceLayout": { "type": "split", "direction": "column", "children": [
					{ "weight": 1, "node": { "type": "leaf", "ref": { "kind": "node", "nodeId": "top" } } },
					{ "weight": 5, "node": { "type": "leaf", "ref": { "kind": "node", "nodeId": "bottom" } } }
				] }
			}
		})JSON")));

		if (!TestTrue(TEXT("the fully-fixed fixture is a valid face"), Face.IsValid()))
		{
			return false;
		}

		// The gap scales with the content (8 -> 13.52), which is why the second tile starts at
		// 8 + (100 + 8) * 284/168 = 190.57 and the pair ends at exactly 292, one inset short of 300.
		const TMap<FString, FBox2f> Rects = Face.SolveLeafRects(400.f, 300.f, 8.f);
		ExpectRect(*this, Rects, TEXT("node:top"), 8.f, 8.f, 384.f, 169.0476f);
		ExpectRect(*this, Rects, TEXT("node:bottom"), 8.f, 190.5714f, 384.f, 101.4286f);

		ExpectRectsAgreeWithBoxes(*this, TEXT("scaled"), Face, 400.f, 300.f, 8.f);
	}

	// ── OVER-CONSTRAINED: a 300px fixed tile beside a fill tile, in a body only 200 wide.
	//
	//   content      = 200 - 16 = 184 across; minus 1 gap = 176 to divide
	//   the fixed tile claims 300, which is already more than 176 -> free = 0, not -124
	//   so the fill tile gets 0 and the fixed one keeps every one of its authored pixels
	//
	// This is what the browser does: flex-shrink is off on these tiles, so the fill sibling collapses
	// and the row overflows. Reproducing it exactly is the whole reason the widget arranges from these
	// rects instead of from box-panel slots, which would have floored the collapsed tile at its
	// content's desired size and pushed the overflow further still.
	{
		const FUnrealCanvasFace Face = FUnrealCanvasFace::FromNodeJson(ParseObject(TEXT(R"JSON(
		{
			"params": {
				"subgraphId": "c1",
				"exposedNodes": [
					{ "nodeId": "big", "role": "viewer", "gridPosition": { "row": 0, "col": 0 }, "tile": { "width": 300 } },
					{ "nodeId": "squeezed", "role": "viewer", "gridPosition": { "row": 0, "col": 1 } }
				],
				"faceLayout": { "type": "split", "direction": "row", "children": [
					{ "weight": 1, "node": { "type": "leaf", "ref": { "kind": "node", "nodeId": "big" } } },
					{ "weight": 1, "node": { "type": "leaf", "ref": { "kind": "node", "nodeId": "squeezed" } } }
				] }
			}
		})JSON")));

		if (!TestTrue(TEXT("the over-constrained fixture is a valid face"), Face.IsValid()))
		{
			return false;
		}

		// The face says up front that it needs 324px across -- 300 for the tile, one gap it does not
		// use, and both insets. The body is 200. Nothing here rescales to close that: an axis carrying
		// a fill leaf is not pinned, and only a pinned axis scales.
		const FVector2f Demand = Face.FixedDemand(8.f);
		TestEqual(TEXT("the face declares a 324px floor across"), Demand.X, 324.f, 0.01f);

		const FVector2f Scale = Face.ScaleToFit(200.f, 120.f, 8.f);
		TestEqual(TEXT("an absorbing axis is not scaled down to fit"), Scale.X, 1.f, 0.0001f);

		const TMap<FString, FBox2f> Rects = Face.SolveLeafRects(200.f, 120.f, 8.f);

		// The fixed tile is drawn at its authored width, running 108px past the body's far edge.
		ExpectRect(*this, Rects, TEXT("node:big"), 8.f, 8.f, 300.f, 104.f);

		// And its sibling is EXACTLY zero wide, positioned after it. Zero rather than "small": a tile
		// that keeps a few pixels here is the divergence this test exists to catch, and there is no
		// legitimate value between 0 and the 8px gap for a leaf to land on.
		ExpectRect(*this, Rects, TEXT("node:squeezed"), 316.f, 8.f, 0.f, 104.f);

		const FBox2f* Squeezed = Rects.Find(TEXT("node:squeezed"));
		if (Squeezed)
		{
			TestTrue(TEXT("the collapsed leaf keeps a usable, non-negative rect"),
				Squeezed->GetSize().X >= 0.f && Squeezed->GetSize().Y >= 0.f);
		}

		ExpectRectsAgreeWithBoxes(*this, TEXT("over-constrained"), Face, 200.f, 120.f, 8.f);
	}

	// ── A body smaller than its own insets, which is what a face gets for one frame while a node is
	// being resized down. Every extent clamps at zero instead of going negative and inverting rects.
	{
		const FUnrealCanvasFace Face = FUnrealCanvasFace::FromNodeJson(ParseObject(TEXT(R"JSON(
		{
			"params": {
				"subgraphId": "c1",
				"exposedNodes": [
					{ "nodeId": "a", "role": "viewer", "gridPosition": { "row": 0, "col": 0 } },
					{ "nodeId": "b", "role": "viewer", "gridPosition": { "row": 0, "col": 1 } }
				],
				"faceLayout": { "type": "split", "direction": "row", "children": [
					{ "weight": 1, "node": { "type": "leaf", "ref": { "kind": "node", "nodeId": "a" } } },
					{ "weight": 1, "node": { "type": "leaf", "ref": { "kind": "node", "nodeId": "b" } } }
				] }
			}
		})JSON")));

		if (!TestTrue(TEXT("the degenerate fixture is a valid face"), Face.IsValid()))
		{
			return false;
		}

		const TMap<FString, FBox2f> Rects = Face.SolveLeafRects(4.f, 4.f, 8.f);
		ExpectRect(*this, Rects, TEXT("node:a"), 8.f, 8.f, 0.f, 0.f);
		ExpectRect(*this, Rects, TEXT("node:b"), 16.f, 8.f, 0.f, 0.f);

		ExpectRectsAgreeWithBoxes(*this, TEXT("degenerate"), Face, 4.f, 4.f, 8.f);
	}

	return true;
}

// ── Where the grips go ───────────────────────────────────────────────────────

/**
 * Divider geometry: the seams between siblings, which a designer puts resize grips on.
 *
 * This is the one part of the face model with no web counterpart to diff against, and the reason is
 * worth stating because it is what decides where the assertions have to come from. The web's dividers
 * ARE the gaps -- in-flow flex items exactly `gap` px wide -- so the browser positions them and the
 * TypeScript never computes a divider rect at all. There is nothing over there to disagree with.
 *
 * So the gate is internal consistency instead: every divider is pinned to the LEAF RECTS either side
 * of it, and those rects are already gated against the web across the whole corpus. A divider that
 * lands anywhere but exactly in the hole between two tiles is caught by arithmetic the web did agree
 * with. Same fixtures as UnrealCanvas.FaceLayout.Rects, deliberately -- the numbers below are that test's
 * numbers, read from the other side.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasFaceDividersTest, "UnrealCanvas.FaceLayout.Dividers", UnrealCanvasTest::Flags)

bool FUnrealCanvasFaceDividersTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasFaceLayoutTest;

	// ── A flat row of three: two seams, both spanning the face's full height.
	{
		const FUnrealCanvasFace Face = FUnrealCanvasFace::FromNodeJson(ParseObject(TEXT(R"JSON(
		{
			"params": {
				"subgraphId": "c1",
				"exposedNodes": [
					{ "nodeId": "fix", "role": "input", "gridPosition": { "row": 0, "col": 0 }, "tile": { "width": 220 } },
					{ "nodeId": "one", "role": "viewer", "gridPosition": { "row": 0, "col": 1 } },
					{ "nodeId": "three", "role": "viewer", "gridPosition": { "row": 0, "col": 2 } }
				],
				"faceLayout": { "type": "split", "direction": "row", "children": [
					{ "weight": 1, "node": { "type": "leaf", "ref": { "kind": "node", "nodeId": "fix" } } },
					{ "weight": 1, "node": { "type": "leaf", "ref": { "kind": "node", "nodeId": "one" } } },
					{ "weight": 3, "node": { "type": "leaf", "ref": { "kind": "node", "nodeId": "three" } } }
				] }
			}
		})JSON")));

		if (!TestTrue(TEXT("the row fixture is a valid face"), Face.IsValid()))
		{
			return false;
		}

		const FUnrealCanvasFaceArrangement Arrangement = Face.SolveArrangement(608.f, 200.f, 8.f);
		TestEqual(TEXT("three children make two seams"), Arrangement.Dividers.Num(), 2);

		// The tiles are at x 8..228, 236..325, 333..600 (UnrealCanvas.FaceLayout.Rects asserts exactly that),
		// so the seams are the 8px holes at 228 and 325 -- and they run the tiles' full height, not the
		// face's, because the inset is not part of the seam.
		ExpectDivider(*this, Arrangement, TEXT("row seam 0"), {}, 0,
			228.f, 8.f, 236.f, 192.f, 592.f, /*bAdjustable=*/false);
		ExpectDivider(*this, Arrangement, TEXT("row seam 1"), {}, 1,
			325.f, 8.f, 333.f, 192.f, 592.f, /*bAdjustable=*/true);

		// Seam 0 has a fixed tile on its left. Dragging it could only fight the authored 220px, so the
		// web draws no grip there and neither do we -- the fix is to clear the tile's fixed width, and
		// a grip that silently did that would be editing something the user did not point at.
		//
		// SplitExtent is 592, the SPLIT's own width -- not 608. A drag converts pointer px into a
		// fraction of the thing being divided, and the inset is not being divided.
		TestEqual(TEXT("both seams report the split's weights"),
			Arrangement.Dividers[0].Weights, TArray<float>({ 1.f, 1.f, 3.f }));
	}

	// ── Nested: a seam inside a column, and a seam at the root beside it. Different axes, different
	// extents, different paths -- and the path is what a drag will hand SetWeightsAtPath, so getting
	// it from anywhere but the walk that placed the tiles is how a grip reweights the wrong split.
	{
		const FUnrealCanvasFace Face = FUnrealCanvasFace::FromNodeJson(ParseObject(TEXT(R"JSON(
		{
			"params": {
				"subgraphId": "c1",
				"exposedNodes": [
					{ "nodeId": "narrow", "role": "input", "gridPosition": { "row": 0, "col": 0 }, "tile": { "width": 150 } },
					{ "nodeId": "under", "role": "viewer", "gridPosition": { "row": 1, "col": 0 } },
					{ "nodeId": "solo", "role": "viewer", "gridPosition": { "row": 0, "col": 1 } }
				],
				"faceLayout": { "type": "split", "direction": "row", "children": [
					{ "weight": 1, "node": { "type": "split", "direction": "column", "children": [
						{ "weight": 1, "node": { "type": "leaf", "ref": { "kind": "node", "nodeId": "narrow" } } },
						{ "weight": 1, "node": { "type": "leaf", "ref": { "kind": "node", "nodeId": "under" } } }
					] } },
					{ "weight": 1, "node": { "type": "leaf", "ref": { "kind": "node", "nodeId": "solo" } } }
				] }
			}
		})JSON")));

		if (!TestTrue(TEXT("the nested fixture is a valid face"), Face.IsValid()))
		{
			return false;
		}

		const FUnrealCanvasFaceArrangement Arrangement = Face.SolveArrangement(416.f, 216.f, 8.f);
		TestEqual(TEXT("two splits, one seam each"), Arrangement.Dividers.Num(), 2);

		// Root: the column ends at x 279 and `solo` starts at 287, so the seam is that hole, running the
		// tiles' full height. Its extent is the row's 400.
		ExpectDivider(*this, Arrangement, TEXT("root seam"), {}, 0,
			279.f, 8.f, 287.f, 208.f, 400.f, /*bAdjustable=*/true);

		// Inside the column: a HORIZONTAL seam at y 104..112, spanning the column's own 271px width and
		// not the face's. Extent 200 -- the column's height. A grip using the face's 400 here would move
		// tiles at half the speed of the pointer.
		ExpectDivider(*this, Arrangement, TEXT("column seam"), { 0 }, 0,
			8.f, 104.f, 279.f, 112.f, 200.f, /*bAdjustable=*/true);

		const FUnrealCanvasFaceDivider* Column = FindDivider(Arrangement, { 0 }, 0);
		const FUnrealCanvasFaceDivider* Root = FindDivider(Arrangement, {}, 0);
		if (Column && Root)
		{
			TestTrue(TEXT("the column seam is horizontal"), Column->Axis == EUnrealCanvasFaceAxis::Column);
			TestTrue(TEXT("the root seam is vertical"), Root->Axis == EUnrealCanvasFaceAxis::Row);
		}

		// `narrow` is fixed on WIDTH and the column splits on HEIGHT, so it is not fixed along this seam
		// and the grip stays live. Fixedness is per-axis, and treating it as a property of the tile
		// would take away a grip that works.
		TestTrue(TEXT("a width-fixed tile does not freeze a column seam"), Column && Column->bAdjustable);
	}

	// ── Every seam, on every shape, must be exactly one gap thick and sit in a hole no tile is in.
	// Asserted structurally rather than by fixture so it also covers the shapes nobody thought to write
	// down -- and scoped to faces that FIT, because an over-constrained one legitimately draws a fixed
	// tile past its slot and into the next seam. That overflow is the web's behaviour and is already
	// asserted elsewhere; it is not a misplaced divider.
	{
		const FUnrealCanvasFace Face = FUnrealCanvasFace::FromNodeJson(ParseObject(TEXT(R"JSON(
		{
			"params": {
				"subgraphId": "c1",
				"exposedNodes": [
					{ "nodeId": "a", "role": "viewer", "gridPosition": { "row": 0, "col": 0 } },
					{ "nodeId": "b", "role": "viewer", "gridPosition": { "row": 0, "col": 1 } },
					{ "nodeId": "c", "role": "viewer", "gridPosition": { "row": 1, "col": 0 } },
					{ "nodeId": "d", "role": "viewer", "gridPosition": { "row": 1, "col": 1 } }
				],
				"faceLayout": { "type": "split", "direction": "column", "children": [
					{ "weight": 2, "node": { "type": "split", "direction": "row", "children": [
						{ "weight": 1, "node": { "type": "leaf", "ref": { "kind": "node", "nodeId": "a" } } },
						{ "weight": 2, "node": { "type": "leaf", "ref": { "kind": "node", "nodeId": "b" } } }
					] } },
					{ "weight": 1, "node": { "type": "split", "direction": "row", "children": [
						{ "weight": 1, "node": { "type": "leaf", "ref": { "kind": "node", "nodeId": "c" } } },
						{ "weight": 1, "node": { "type": "leaf", "ref": { "kind": "node", "nodeId": "d" } } },
						{ "weight": 1, "node": { "type": "leaf", "ref": { "kind": "node", "nodeId": "a" } } }
					] } }
				] }
			}
		})JSON")));

		if (!TestTrue(TEXT("the grid-ish fixture is a valid face"), Face.IsValid()))
		{
			return false;
		}

		const float Gap = 8.f;
		const FUnrealCanvasFaceArrangement Arrangement = Face.SolveArrangement(500.f, 300.f, Gap);
		TestEqual(TEXT("one root seam plus one and two nested"), Arrangement.Dividers.Num(), 4);

		for (const FUnrealCanvasFaceDivider& Divider : Arrangement.Dividers)
		{
			const FVector2f Size = Divider.Rect.GetSize();
			const float Thickness = (Divider.Axis == EUnrealCanvasFaceAxis::Row) ? Size.X : Size.Y;
			TestEqual(TEXT("a seam is exactly one gap thick"), Thickness, Gap, 0.01f);
			TestTrue(TEXT("a seam has a real span"),
				((Divider.Axis == EUnrealCanvasFaceAxis::Row) ? Size.Y : Size.X) > 0.f);
			TestTrue(TEXT("a seam is a real rectangle"),
				FMath::IsFinite(Divider.Rect.Min.X) && FMath::IsFinite(Divider.Rect.Min.Y)
				&& FMath::IsFinite(Divider.Rect.Max.X) && FMath::IsFinite(Divider.Rect.Max.Y));

			// The claim that makes the rest of it mean something: nothing is drawn where the grip is.
			for (const TPair<FString, FBox2f>& Leaf : Arrangement.LeafRects)
			{
				const bool bOverlaps =
					Leaf.Value.Min.X + 0.01f < Divider.Rect.Max.X && Leaf.Value.Max.X > Divider.Rect.Min.X + 0.01f &&
					Leaf.Value.Min.Y + 0.01f < Divider.Rect.Max.Y && Leaf.Value.Max.Y > Divider.Rect.Min.Y + 0.01f;
				if (bOverlaps)
				{
					AddError(FString::Printf(TEXT("leaf '%s' sits under a grip at (%f, %f)"),
						*Leaf.Key, Divider.Rect.Min.X, Divider.Rect.Min.Y));
				}
			}
		}

		// The nested rows are named by their own paths, so a drag on the second row's first seam cannot
		// land on the first row's. Three children in the second row means two seams in it.
		TestTrue(TEXT("the first row's seam is reachable"), FindDivider(Arrangement, { 0 }, 0) != nullptr);
		TestTrue(TEXT("the second row's first seam is reachable"), FindDivider(Arrangement, { 1 }, 0) != nullptr);
		TestTrue(TEXT("the second row's second seam is reachable"), FindDivider(Arrangement, { 1 }, 1) != nullptr);
		TestTrue(TEXT("a row with two children has no second seam"), FindDivider(Arrangement, { 0 }, 1) == nullptr);
	}

	// ── A single-leaf face has nothing to divide, and an empty one has nothing at all. Both are real
	// documents, and both reach the designer.
	{
		const FUnrealCanvasFace Face = FUnrealCanvasFace::FromNodeJson(ParseObject(TEXT(R"JSON(
		{
			"params": {
				"subgraphId": "c1",
				"exposedNodes": [ { "nodeId": "only", "role": "viewer", "gridPosition": { "row": 0, "col": 0 } } ],
				"faceLayout": { "type": "leaf", "ref": { "kind": "node", "nodeId": "only" } }
			}
		})JSON")));

		const FUnrealCanvasFaceArrangement Arrangement = Face.SolveArrangement(400.f, 300.f, 8.f);
		TestEqual(TEXT("one tile solves"), Arrangement.LeafRects.Num(), 1);
		TestEqual(TEXT("and there is nothing to drag"), Arrangement.Dividers.Num(), 0);

		FUnrealCanvasFace Empty = Face;
		Empty.Layout.Reset();
		const FUnrealCanvasFaceArrangement None = Empty.SolveArrangement(400.f, 300.f, 8.f);
		TestEqual(TEXT("an emptied face has no tiles"), None.LeafRects.Num(), 0);
		TestEqual(TEXT("and no seams"), None.Dividers.Num(), 0);
	}

	return true;
}

// ── The real corpus ──────────────────────────────────────────────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasFaceRealCorpusTest, "UnrealCanvas.FaceLayout.RealCorpus", UnrealCanvasTest::Flags)

bool FUnrealCanvasFaceRealCorpusTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasFaceLayoutTest;

	// The fixtures above prove the rules someone thought of. The corpus proves the faces the product
	// actually produces -- half-migrated documents, tiles pointing at inner nodes that were deleted,
	// child canvases that no longer exist. Opt-in and reported, never silently passed.
	const FString StorageRoot = FPlatformMisc::GetEnvironmentVariable(TEXT("UNREALCANVAS_STORAGE_ROOT"));
	if (StorageRoot.IsEmpty())
	{
		AddInfo(TEXT("SKIP: set UNREALCANVAS_STORAGE_ROOT to a Unreal Canvas storage root to sweep the real face corpus."));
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

	// Which canvas ids exist on disk, so a face pointing at a canvas that was deleted can be counted
	// rather than discovered later as a node that renders empty for no visible reason.
	TSet<FString> KnownCanvasIds;
	for (const FString& File : Files)
	{
		KnownCanvasIds.Add(FPaths::GetBaseFilename(File));
	}

	// Optional: write every solved face out, so `scripts/slate-drive/face-layout-check.mjs` can diff
	// these numbers against the web's own layout code. The same discipline as UNREALCANVAS_ROUNDTRIP_DUMP and
	// for the same reason -- a C++ test comparing C++ against C++ cannot see a rule this reader misread.
	const FString DumpPath = FPlatformMisc::GetEnvironmentVariable(TEXT("UNREALCANVAS_FACE_DUMP"));
	TArray<TSharedPtr<FJsonValue>> Dump;

	int32 CanvasesWithFaces = 0;
	int32 FaceNodes = 0;
	int32 Authored = 0;
	int32 Migrated = 0;
	int32 TileLeaves = 0;
	int32 TriggerLeaves = 0;
	int32 PreviewLeaves = 0;
	int32 DanglingLeaves = 0;
	int32 UnplacedLeaves = 0;
	int32 UnplacedSizedLeaves = 0;
	int32 DuplicateLeaves = 0;
	int32 MissingChildCanvases = 0;
	int32 FullyFixedAxes = 0;
	int32 ScaledFaces = 0;
	int32 CollapsedLeaves = 0;
	int32 OverflowingFaces = 0;

	for (const FString& File : Files)
	{
		FString Json;
		if (!FFileHelper::LoadFileToString(Json, *FPaths::Combine(CanvasDir, File)))
		{
			continue;
		}

		const TSharedPtr<FJsonObject> Root = ParseObject(Json);
		const TArray<TSharedPtr<FJsonValue>>* Nodes = nullptr;
		if (!Root.IsValid() || !Root->TryGetArrayField(TEXT("nodes"), Nodes) || !Nodes)
		{
			continue;
		}

		bool bCanvasHasFace = false;
		for (const TSharedPtr<FJsonValue>& Value : *Nodes)
		{
			const TSharedPtr<FJsonObject>* NodePtr = nullptr;
			if (!Value.IsValid() || !Value->TryGetObject(NodePtr) || !NodePtr)
			{
				continue;
			}

			const FUnrealCanvasFace Face = FUnrealCanvasFace::FromNodeJson(*NodePtr);
			if (!Face.IsValid())
			{
				continue;
			}

			++FaceNodes;
			bCanvasHasFace = true;

			const TSharedPtr<FJsonObject>* Params = nullptr;
			const bool bAuthored = (*NodePtr)->TryGetObjectField(TEXT("params"), Params) && Params
				&& (*Params)->HasField(TEXT("faceLayout"));
			(bAuthored ? Authored : Migrated) += 1;

			if (!Face.ChildCanvasId.IsEmpty() && !KnownCanvasIds.Contains(Face.ChildCanvasId))
			{
				++MissingChildCanvases;
			}

			// Solve at the node's own authored size -- the size the face will really be drawn into.
			// The fallback is the web's own default for a never-resized face node
			// (WORKFLOW_DEFAULT_TILED_BODY_WIDTH/HEIGHT), so even the unsized case sweeps a layout
			// that really occurs rather than one invented here.
			double Width = 640.0;
			double Height = 480.0;
			(*NodePtr)->TryGetNumberField(TEXT("width"), Width);
			(*NodePtr)->TryGetNumberField(TEXT("height"), Height);

			const TMap<FString, FVector2f> Boxes = Face.SolveLeafBoxes(
				static_cast<float>(Width), static_cast<float>(Height), UnrealCanvasFace::TileGap);

			TArray<FUnrealCanvasFaceTileRef> Refs;
			Face.Layout->CollectLeafRefs(Refs);

			for (const FUnrealCanvasFaceTileRef& Ref : Refs)
			{
				switch (Ref.Kind)
				{
				case EUnrealCanvasFaceRefKind::Trigger: ++TriggerLeaves; break;
				case EUnrealCanvasFaceRefKind::Preview: ++PreviewLeaves; break;
				default:                          ++TileLeaves;    break;
				}

				// Two different holes, deliberately counted apart. No entry AT ALL means an empty framed
				// tile, sized as fill. An entry that exists but is UNPLACED is also drawn empty, but it
				// still contributes its authored px -- which is exactly the rule that decides whether
				// sizing may be placement-filtered, so it is worth knowing how often real data does it.
				if (Ref.Kind != EUnrealCanvasFaceRefKind::Preview && !Face.FindPlacedTile(Ref.Id))
				{
					const FUnrealCanvasFaceTile* Entry = Face.FindTile(Ref.Id);
					if (!Entry)
					{
						++DanglingLeaves;
					}
					else
					{
						++UnplacedLeaves;
						if (Face.FixedLeafSize(Ref, EUnrealCanvasFaceAxis::Row).IsSet()
							|| Face.FixedLeafSize(Ref, EUnrealCanvasFaceAxis::Column).IsSet())
						{
							++UnplacedSizedLeaves;
						}
					}
				}

				// Every leaf must get a box, and it must be a number a widget can use. A NaN here
				// would reach Slate as a size override and take the whole panel's arrangement with it.
				const FVector2f* Box = Boxes.Find(Ref.Key());
				if (!Box)
				{
					AddError(FString::Printf(TEXT("%s: leaf '%s' got no box"), *File, *Ref.Key()));
					continue;
				}
				if (!FMath::IsFinite(Box->X) || !FMath::IsFinite(Box->Y) || Box->X < 0.f || Box->Y < 0.f)
				{
					AddError(FString::Printf(TEXT("%s: leaf '%s' solved to (%f, %f)"),
						*File, *Ref.Key(), Box->X, Box->Y));
				}
			}

			// One box per DISTINCT leaf. Counted against distinct keys rather than against the leaf
			// count, because a layout that names the same ref twice is a damaged document rather than a
			// solver fault -- it is tallied below instead of failing the sweep.
			TSet<FString> DistinctKeys;
			for (const FUnrealCanvasFaceTileRef& Ref : Refs)
			{
				DistinctKeys.Add(Ref.Key());
			}
			DuplicateLeaves += Refs.Num() - DistinctKeys.Num();
			TestEqual(*FString::Printf(TEXT("%s: one box per distinct leaf"), *File), Boxes.Num(), DistinctKeys.Num());

			// The sizes above are what the corpus gate diffs against the web; these are what the widget
			// actually arranges from. Checked here so a rect/box drift shows up on real documents and not
			// only on the hand-built fixtures.
			ExpectRectsAgreeWithBoxes(*this, File, Face,
				static_cast<float>(Width), static_cast<float>(Height), UnrealCanvasFace::TileGap);

			// How much of the corpus exercises the OVER-CONSTRAINED path -- a leaf collapsed to nothing,
			// and a face whose tiles run past the body they were solved for. This is the shape that a
			// box-panel arrangement could not represent (it floors a slot at its content's desired size),
			// so it is worth knowing how much real data lands on it rather than assuming it is exotic.
			bool bFaceOverflows = false;
			for (const TPair<FString, FBox2f>& Rect : Face.SolveLeafRects(
				static_cast<float>(Width), static_cast<float>(Height), UnrealCanvasFace::TileGap))
			{
				if (Rect.Value.GetSize().X <= 0.f || Rect.Value.GetSize().Y <= 0.f)
				{
					++CollapsedLeaves;
				}
				bFaceOverflows |= Rect.Value.Max.X > Width - UnrealCanvasFace::TileGap + 0.01
					|| Rect.Value.Max.Y > Height - UnrealCanvasFace::TileGap + 0.01;
			}
			OverflowingFaces += bFaceOverflows ? 1 : 0;

			for (const EUnrealCanvasFaceAxis Axis : { EUnrealCanvasFaceAxis::Row, EUnrealCanvasFaceAxis::Column })
			{
				if (!Face.CanGrow(*Face.Layout, Axis))
				{
					++FullyFixedAxes;
				}
			}

			const FVector2f Scale = Face.ScaleToFit(
				static_cast<float>(Width), static_cast<float>(Height), UnrealCanvasFace::TileGap);
			if (Scale.X != 1.f || Scale.Y != 1.f)
			{
				++ScaledFaces;
			}

			if (!DumpPath.IsEmpty())
			{
				FString NodeId;
				(*NodePtr)->TryGetStringField(TEXT("id"), NodeId);

				TSharedRef<FJsonObject> Record = MakeShared<FJsonObject>();
				Record->SetStringField(TEXT("canvas"), FPaths::GetBaseFilename(File));
				Record->SetStringField(TEXT("node"), NodeId);
				Record->SetNumberField(TEXT("width"), Width);
				Record->SetNumberField(TEXT("height"), Height);
				Record->SetNumberField(TEXT("scaleX"), Scale.X);
				Record->SetNumberField(TEXT("scaleY"), Scale.Y);

				TSharedRef<FJsonObject> BoxJson = MakeShared<FJsonObject>();
				for (const TPair<FString, FVector2f>& Box : Boxes)
				{
					TArray<TSharedPtr<FJsonValue>> Pair;
					Pair.Add(MakeShared<FJsonValueNumber>(Box.Value.X));
					Pair.Add(MakeShared<FJsonValueNumber>(Box.Value.Y));
					BoxJson->SetArrayField(Box.Key, Pair);
				}
				Record->SetObjectField(TEXT("boxes"), BoxJson);
				Dump.Add(MakeShared<FJsonValueObject>(Record));
			}
		}

		CanvasesWithFaces += bCanvasHasFace ? 1 : 0;
	}

	AddInfo(FString::Printf(TEXT("Faces: %d node(s) across %d/%d canvases -- %d authored, %d migrated from grid."),
		FaceNodes, CanvasesWithFaces, Files.Num(), Authored, Migrated));
	AddInfo(FString::Printf(TEXT("Leaves: %d tile(s), %d trigger button(s), %d input preview(s)."),
		TileLeaves, TriggerLeaves, PreviewLeaves));

	// All of these are things the face will simply not draw, and all are invisible from the picture: an
	// empty tile looks the same whether the inner node is gone or has just never run.
	AddInfo(FString::Printf(TEXT("Will render empty: %d leaf/leaves have no entry, %d name an unplaced entry (%d of those still size the face), %d face(s) point at a canvas that is not on disk."),
		DanglingLeaves, UnplacedLeaves, UnplacedSizedLeaves, MissingChildCanvases));

	if (DuplicateLeaves > 0)
	{
		AddWarning(FString::Printf(TEXT("%d leaf/leaves name a ref another leaf in the same face already names."),
			DuplicateLeaves));
	}

	// The count that decides whether the per-axis scale-to-fit path is exercised at all by real data.
	AddInfo(FString::Printf(TEXT("Fully-fixed axes (scaled to fit the body rather than absorbed): %d of %d, on %d face(s)."),
		FullyFixedAxes, FaceNodes * 2, ScaledFaces));

	// Not a failure -- an over-constrained face is legal, and the web draws it the same way. Reported
	// because it is the case a box-panel arrangement gets wrong, so the day this number is zero is the
	// day the corpus stopped covering the reason this solver places its own leaves.
	AddInfo(FString::Printf(TEXT("Over-constrained: %d leaf/leaves collapse to nothing, on %d face(s) whose tiles run past the body."),
		CollapsedLeaves, OverflowingFaces));

	if (!DumpPath.IsEmpty())
	{
		FString Serialised;
		const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Serialised);
		FJsonSerializer::Serialize(Dump, Writer);
		if (FFileHelper::SaveStringToFile(Serialised, *DumpPath))
		{
			AddInfo(FString::Printf(TEXT("Wrote %d solved face(s) to '%s' for the JS cross-check."), Dump.Num(), *DumpPath));
		}
		else
		{
			AddError(FString::Printf(TEXT("could not write the face dump to '%s'"), *DumpPath));
		}
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
