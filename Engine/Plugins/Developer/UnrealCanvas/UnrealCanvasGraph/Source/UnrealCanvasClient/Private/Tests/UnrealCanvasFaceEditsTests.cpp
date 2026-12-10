// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasFaceEdits.h"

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
 * The face DESIGNER's operations: what a drop, a drag and a divider do to the layout tree.
 *
 * Same discipline as the solver next door, and for the same reason. These rules were not invented
 * here -- they are the web designer's, and a face authored natively has to come out as a document the
 * web designer would have written, or the two UIs quietly author different things. So the fixtures
 * below assert the rules in numbers worked out from `faceLayoutEdits.ts`, and the corpus sweep dumps
 * every result for `scripts/slate-drive/face-edit-check.mjs` to diff against the TypeScript itself
 * running over the same trees. A C++ test comparing C++ to C++ cannot see a misreading.
 */
namespace UnrealCanvasFaceEditsTest
{
	using FLayoutPtr = TSharedPtr<FUnrealCanvasFaceLayoutNode>;

	TSharedPtr<FJsonObject> ParseObject(const FString& Json)
	{
		TSharedPtr<FJsonObject> Object;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
		return FJsonSerializer::Deserialize(Reader, Object) ? Object : nullptr;
	}

	/** The web's own spelling of an edge, for the dump. A switch rather than an indexed table, so the
	 *  names cannot silently rotate if the enum ever gains a member. */
	const TCHAR* EdgeName(EUnrealCanvasFaceDropEdge Edge)
	{
		switch (Edge)
		{
		case EUnrealCanvasFaceDropEdge::Left:   return TEXT("left");
		case EUnrealCanvasFaceDropEdge::Right:  return TEXT("right");
		case EUnrealCanvasFaceDropEdge::Top:    return TEXT("top");
		case EUnrealCanvasFaceDropEdge::Bottom: return TEXT("bottom");
		}
		return TEXT("?");
	}

	FUnrealCanvasFaceTileRef NodeRef(const TCHAR* Id) { return FUnrealCanvasFaceTileRef{ EUnrealCanvasFaceRefKind::Node, Id }; }
	FUnrealCanvasFaceTileRef TriggerRef(const TCHAR* Id) { return FUnrealCanvasFaceTileRef{ EUnrealCanvasFaceRefKind::Trigger, Id }; }
	FUnrealCanvasFaceTileRef PreviewRef(const TCHAR* Id) { return FUnrealCanvasFaceTileRef{ EUnrealCanvasFaceRefKind::Preview, Id }; }

	/** A layout built from the web's own JSON shape, so a fixture reads as the document it stands for. */
	FLayoutPtr Layout(const FString& Json)
	{
		return FUnrealCanvasFaceLayoutNode::FromJson(MakeShared<FJsonValueObject>(ParseObject(Json)));
	}

	FString LeafJson(const TCHAR* NodeId)
	{
		return FString::Printf(TEXT(R"({ "type": "leaf", "ref": { "kind": "node", "nodeId": "%s" } })"), NodeId);
	}

	/** The tree's leaves as keys, in reading order -- the shape assertion most of these rules are about. */
	TArray<FString> Keys(const FLayoutPtr& Node)
	{
		TArray<FUnrealCanvasFaceTileRef> Refs;
		if (Node.IsValid())
		{
			Node->CollectLeafRefs(Refs);
		}
		TArray<FString> Out;
		Out.Reserve(Refs.Num());
		for (const FUnrealCanvasFaceTileRef& Ref : Refs)
		{
			Out.Add(Ref.Key());
		}
		return Out;
	}

	FString KeyList(const FLayoutPtr& Node)
	{
		return FString::Join(Keys(Node), TEXT(" | "));
	}

	void ExpectKeys(FAutomationTestBase& Test, const TCHAR* What, const FLayoutPtr& Node, const FString& Expected)
	{
		Test.TestEqual(What, KeyList(Node), Expected);
	}

	/** The path of the first SPLIT below the root, in reading order, or unset. Used by the corpus sweep
	 *  to aim a divider drag at a nested split; deterministic so the JS side can reproduce it exactly. */
	/**
	 * A sampled corpus for the one rule no document records: where a pointer was when it dropped.
	 *
	 * A fixed grid over four tile aspect ratios, dumped so the JS can answer the same points with the
	 * web's own function. The fractions deliberately MISS the band boundaries -- the C++ works in
	 * float32 and node in float64, so a sample sitting exactly on an inclusive `<=` can fall either
	 * side of it in one runtime and not the other, which would measure precision rather than the rule.
	 * The boundary itself is asserted exactly, in C++, in the fixture test below.
	 */
	TArray<TSharedPtr<FJsonValue>> BuildDropZoneSamples()
	{
		const FVector2f Sizes[] = { { 400.f, 100.f }, { 100.f, 400.f }, { 200.f, 200.f }, { 37.f, 913.f } };
		const float Fractions[] = { 0.01f, 0.08f, 0.18f, 0.25f, 0.4f, 0.5f, 0.6f, 0.75f, 0.82f, 0.92f, 0.99f };

		TArray<TSharedPtr<FJsonValue>> Samples;
		for (const FVector2f& Size : Sizes)
		{
			for (const float Fx : Fractions)
			{
				for (const float Fy : Fractions)
				{
					const float X = Fx * Size.X;
					const float Y = Fy * Size.Y;
					const TOptional<EUnrealCanvasFaceDropEdge> Edge = UnrealCanvasFaceEdits::DropZoneAt(X, Y, Size.X, Size.Y);

					TSharedRef<FJsonObject> Sample = MakeShared<FJsonObject>();
					Sample->SetNumberField(TEXT("w"), Size.X);
					Sample->SetNumberField(TEXT("h"), Size.Y);
					// The coordinates the C++ actually used, not the fractions, so the JS resolves the
					// same point rather than re-deriving one that rounds differently.
					Sample->SetNumberField(TEXT("x"), X);
					Sample->SetNumberField(TEXT("y"), Y);
					if (Edge.IsSet())
					{
						Sample->SetStringField(TEXT("edge"), EdgeName(Edge.GetValue()));
					}
					else
					{
						Sample->SetField(TEXT("edge"), MakeShared<FJsonValueNull>());
					}
					Samples.Add(MakeShared<FJsonValueObject>(Sample));
				}
			}
		}
		return Samples;
	}

	/** Writes the cross-check artifact, or explains why it could not. Both halves go in one file so a
	 *  single run produces everything `face-edit-check.mjs` needs. */
	void WriteDump(
		FAutomationTestBase& Test,
		const FString& DumpPath,
		const TArray<TSharedPtr<FJsonValue>>& Faces,
		const TArray<TSharedPtr<FJsonValue>>& DropZones)
	{
		if (DumpPath.IsEmpty())
		{
			return;
		}

		TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
		Root->SetArrayField(TEXT("faces"), Faces);
		Root->SetArrayField(TEXT("dropZones"), DropZones);

		FString Serialised;
		const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Serialised);
		FJsonSerializer::Serialize(Root, Writer);
		if (FFileHelper::SaveStringToFile(Serialised, *DumpPath))
		{
			Test.AddInfo(FString::Printf(
				TEXT("Wrote %d edited face(s) and %d drop-zone sample(s) to '%s' for the JS cross-check."),
				Faces.Num(), DropZones.Num(), *DumpPath));
		}
		else
		{
			Test.AddError(FString::Printf(TEXT("could not write the face-edit dump to '%s'"), *DumpPath));
		}
	}

	bool FirstNestedSplitPath(const FLayoutPtr& Node, TArray<int32>& OutPath)
	{
		if (!Node.IsValid() || Node->bLeaf)
		{
			return false;
		}
		for (int32 Index = 0; Index < Node->Children.Num(); ++Index)
		{
			const FLayoutPtr& Child = Node->Children[Index].Node;
			if (Child.IsValid() && !Child->bLeaf)
			{
				OutPath.Add(Index);
				return true;
			}
		}
		for (int32 Index = 0; Index < Node->Children.Num(); ++Index)
		{
			TArray<int32> Sub;
			if (FirstNestedSplitPath(Node->Children[Index].Node, Sub))
			{
				OutPath.Add(Index);
				OutPath.Append(Sub);
				return true;
			}
		}
		return false;
	}
}

// ── The operations ───────────────────────────────────────────────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasFaceEditsOpsTest, "UnrealCanvas.FaceEdits.Ops", UnrealCanvasTest::Flags)

bool FUnrealCanvasFaceEditsOpsTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasFaceEditsTest;
	using namespace UnrealCanvasFaceEdits;

	// ── Splitting a leaf. The edge decides both the axis and which side the newcomer lands on, and the
	// existing content keeps 1 - weight rather than being re-solved.
	{
		const FLayoutPtr Leaf = Layout(LeafJson(TEXT("a")));
		if (!TestTrue(TEXT("the lone leaf parses"), Leaf.IsValid()))
		{
			return false;
		}

		const FLayoutPtr Right = SplitAtLeaf(Leaf, NodeRef(TEXT("a")), EUnrealCanvasFaceDropEdge::Right, NodeRef(TEXT("b")));
		if (TestTrue(TEXT("a right drop makes a split"), Right.IsValid() && !Right->bLeaf))
		{
			TestTrue(TEXT("a right drop makes a ROW"), Right->Direction == EUnrealCanvasFaceAxis::Row);
			ExpectKeys(*this, TEXT("a right drop puts the newcomer second"), Right, TEXT("node:a | node:b"));
			TestEqual(TEXT("the existing content keeps the remainder"), Right->Children[0].Weight, 0.65f, 0.0001f);
			TestEqual(TEXT("the newcomer takes the drop weight"), Right->Children[1].Weight, 0.35f, 0.0001f);
		}

		// Left and top are the LEADING edges: same split, newcomer first.
		const FLayoutPtr Left = SplitAtLeaf(Leaf, NodeRef(TEXT("a")), EUnrealCanvasFaceDropEdge::Left, NodeRef(TEXT("b")));
		ExpectKeys(*this, TEXT("a left drop puts the newcomer first"), Left, TEXT("node:b | node:a"));

		const FLayoutPtr Top = SplitAtLeaf(Leaf, NodeRef(TEXT("a")), EUnrealCanvasFaceDropEdge::Top, NodeRef(TEXT("b")));
		if (TestTrue(TEXT("a top drop makes a split"), Top.IsValid() && !Top->bLeaf))
		{
			TestTrue(TEXT("a top drop makes a COLUMN"), Top->Direction == EUnrealCanvasFaceAxis::Column);
			ExpectKeys(*this, TEXT("a top drop puts the newcomer first"), Top, TEXT("node:b | node:a"));
		}

		// The source tree is untouched -- operations are persistent, and a live drag preview depends on
		// being able to hand the drag-start tree back unchanged when the user presses Escape.
		ExpectKeys(*this, TEXT("the original tree is unchanged"), Leaf, TEXT("node:a"));

		// A target that is not in the tree changes nothing. This is the drop that lands on a tile which
		// was removed by a collaborator (or by an undo) between hover and release.
		const FLayoutPtr Miss = SplitAtLeaf(Right, NodeRef(TEXT("nope")), EUnrealCanvasFaceDropEdge::Right, NodeRef(TEXT("c")));
		ExpectKeys(*this, TEXT("an unknown target is a no-op"), Miss, TEXT("node:a | node:b"));
	}

	// ── A ref's identity is kind AND id. A node's viewer tile and its Generate button share a node id
	// and must never be mistaken for each other -- splitting one has to leave the other alone.
	{
		const FLayoutPtr Both = Layout(TEXT(R"({ "type": "split", "direction": "column", "children": [
			{ "weight": 1, "node": { "type": "leaf", "ref": { "kind": "node", "nodeId": "gen" } } },
			{ "weight": 1, "node": { "type": "leaf", "ref": { "kind": "trigger", "nodeId": "gen" } } } ] })"));

		const FLayoutPtr Split = SplitAtLeaf(Both, TriggerRef(TEXT("gen")), EUnrealCanvasFaceDropEdge::Right, NodeRef(TEXT("x")));
		ExpectKeys(*this, TEXT("splitting the button leaves the tile alone"), Split,
			TEXT("node:gen | trigger:gen | node:x"));

		const FLayoutPtr Removed = RemoveLeaf(Both, TriggerRef(TEXT("gen")));
		ExpectKeys(*this, TEXT("removing the button leaves the tile"), Removed, TEXT("node:gen"));
	}

	// ── A new root band. When the root already runs the same way the leaf JOINS it rather than nesting
	// a redundant split, and its weight is derived from the sum it is joining.
	{
		// Three equal children, sum 3. For the newcomer to take 0.35 of the result its weight must be
		// 3 * 0.35 / 0.65 = 1.6154 -- against a new total of 4.6154, which is exactly 0.35. A naive
		// weight of 0.35 here would have given it 0.35/3.35 = 10% of the face instead of 35%.
		const FLayoutPtr Row = Layout(FString::Printf(TEXT(R"({ "type": "split", "direction": "row", "children": [
			{ "weight": 1, "node": %s }, { "weight": 1, "node": %s }, { "weight": 1, "node": %s } ] })"),
			*LeafJson(TEXT("a")), *LeafJson(TEXT("b")), *LeafJson(TEXT("c"))));

		const FLayoutPtr Joined = SplitRoot(Row, EUnrealCanvasFaceDropEdge::Right, NodeRef(TEXT("d")));
		if (TestTrue(TEXT("joining keeps one split"), Joined.IsValid() && !Joined->bLeaf))
		{
			TestEqual(TEXT("the newcomer joined rather than nested"), Joined->Children.Num(), 4);
			ExpectKeys(*this, TEXT("a right band joins at the end"), Joined, TEXT("node:a | node:b | node:c | node:d"));

			const float Added = Joined->Children[3].Weight;
			TestEqual(TEXT("the joined weight is S*f/(1-f)"), Added, 3.f * 0.35f / 0.65f, 0.0001f);

			float Total = 0.f;
			for (const FUnrealCanvasFaceChild& Child : Joined->Children)
			{
				Total += Child.Weight;
			}
			TestEqual(TEXT("which is 35% of the new total"), Added / Total, 0.35f, 0.0001f);
		}

		const FLayoutPtr JoinedFirst = SplitRoot(Row, EUnrealCanvasFaceDropEdge::Left, NodeRef(TEXT("d")));
		ExpectKeys(*this, TEXT("a left band joins at the start"), JoinedFirst, TEXT("node:d | node:a | node:b | node:c"));

		// A band ACROSS the root's axis has to nest, because it spans all of it.
		const FLayoutPtr Nested = SplitRoot(Row, EUnrealCanvasFaceDropEdge::Bottom, NodeRef(TEXT("d")));
		if (TestTrue(TEXT("a cross-axis band nests"), Nested.IsValid() && !Nested->bLeaf))
		{
			TestTrue(TEXT("the new root stacks"), Nested->Direction == EUnrealCanvasFaceAxis::Column);
			TestEqual(TEXT("the whole old face is one child"), Nested->Children.Num(), 2);
			TestEqual(TEXT("the old face keeps the remainder"), Nested->Children[0].Weight, 0.65f, 0.0001f);
			ExpectKeys(*this, TEXT("a bottom band lands last"), Nested, TEXT("node:a | node:b | node:c | node:d"));
		}

		// An empty face: the tile simply becomes the layout, rather than a split with one child.
		const FLayoutPtr FromNothing = SplitRoot(nullptr, EUnrealCanvasFaceDropEdge::Bottom, NodeRef(TEXT("first")));
		TestTrue(TEXT("the first tile on an empty face is the whole layout"),
			FromNothing.IsValid() && FromNothing->bLeaf);
	}

	// ── Removal collapses. A split that stops dividing anything is not a split, and the LAST leaf
	// leaving gives null -- a face that is authored and empty, which is a different thing from a
	// workflow that was never authored (the latter would re-migrate from the legacy grid).
	{
		const FLayoutPtr Nested = Layout(FString::Printf(TEXT(R"({ "type": "split", "direction": "row", "children": [
			{ "weight": 1, "node": { "type": "split", "direction": "column", "children": [
				{ "weight": 1, "node": %s }, { "weight": 1, "node": %s } ] } },
			{ "weight": 2, "node": %s } ] })"),
			*LeafJson(TEXT("a")), *LeafJson(TEXT("b")), *LeafJson(TEXT("c"))));

		const FLayoutPtr WithoutA = RemoveLeaf(Nested, NodeRef(TEXT("a")));
		if (TestTrue(TEXT("removal keeps a tree"), WithoutA.IsValid()))
		{
			ExpectKeys(*this, TEXT("only the removed leaf goes"), WithoutA, TEXT("node:b | node:c"));
			// The inner column had two children and now has one, so it collapsed to 'b' -- the outer row
			// still exists, and 'b' sits directly in it. Without the collapse the tree would keep a split
			// that divides nothing, which the solver would then charge a gap for.
			TestTrue(TEXT("the emptied split collapsed to its survivor"),
				!WithoutA->bLeaf && WithoutA->Children.Num() == 2
				&& WithoutA->Children[0].Node.IsValid() && WithoutA->Children[0].Node->bLeaf);
			TestEqual(TEXT("the survivor inherits its parent's weight, not its own"),
				WithoutA->Children[0].Weight, 1.f, 0.0001f);
		}

		// Down to nothing, one at a time.
		FLayoutPtr Draining = Nested;
		for (const TCHAR* Id : { TEXT("a"), TEXT("b"), TEXT("c") })
		{
			Draining = RemoveLeaf(Draining, NodeRef(Id));
		}
		TestFalse(TEXT("removing the last leaf empties the face"), Draining.IsValid());

		// Removing something that is not there is a no-op, not an empty face.
		ExpectKeys(*this, TEXT("removing an absent ref changes nothing"),
			RemoveLeaf(Nested, NodeRef(TEXT("zz"))), TEXT("node:a | node:b | node:c"));
	}

	// ── Pruning to a keep-set. Only ever removes: a ref in the set that is not already placed is NOT
	// added, which is what stops a newly-roled node from appearing on the face behind the author's back.
	{
		const FLayoutPtr Tree = Layout(FString::Printf(TEXT(R"({ "type": "split", "direction": "column", "children": [
			{ "weight": 1, "node": %s }, { "weight": 1, "node": %s }, { "weight": 1, "node": %s } ] })"),
			*LeafJson(TEXT("a")), *LeafJson(TEXT("b")), *LeafJson(TEXT("c"))));

		ExpectKeys(*this, TEXT("pruning keeps the named refs in order"),
			PruneToRefs(Tree, { NodeRef(TEXT("c")), NodeRef(TEXT("a")) }), TEXT("node:a | node:c"));

		ExpectKeys(*this, TEXT("a keep-set ref that is not placed is not added"),
			PruneToRefs(Tree, { NodeRef(TEXT("a")), NodeRef(TEXT("brand-new")) }), TEXT("node:a"));

		TestFalse(TEXT("pruning to nothing empties the face"), PruneToRefs(Tree, {}).IsValid());

		// The reset case: strip every tile but keep input previews, which the designer's palette does not
		// offer and so could never restore.
		const FLayoutPtr WithPreview = Layout(FString::Printf(TEXT(R"({ "type": "split", "direction": "column", "children": [
			{ "weight": 1, "node": %s },
			{ "weight": 1, "node": { "type": "leaf", "ref": { "kind": "preview", "pinId": "p1" } } } ] })"),
			*LeafJson(TEXT("a"))));
		ExpectKeys(*this, TEXT("a reset keeps preview leaves"),
			PruneToRefs(WithPreview, { PreviewRef(TEXT("p1")) }), TEXT("preview:p1"));
	}

	// ── Divider drags. The path names the split; a stale one must do nothing rather than reweight
	// whichever split it happens to land on.
	{
		const FLayoutPtr Tree = Layout(FString::Printf(TEXT(R"({ "type": "split", "direction": "row", "children": [
			{ "weight": 1, "node": { "type": "split", "direction": "column", "children": [
				{ "weight": 1, "node": %s }, { "weight": 1, "node": %s } ] } },
			{ "weight": 1, "node": %s } ] })"),
			*LeafJson(TEXT("a")), *LeafJson(TEXT("b")), *LeafJson(TEXT("c"))));

		const FLayoutPtr Root = SetWeightsAtPath(Tree, {}, { 3.f, 7.f });
		if (TestTrue(TEXT("the root reweights"), Root.IsValid() && !Root->bLeaf))
		{
			TestEqual(TEXT("root child 0"), Root->Children[0].Weight, 3.f, 0.0001f);
			TestEqual(TEXT("root child 1"), Root->Children[1].Weight, 7.f, 0.0001f);
			// And the inner split it did not name is untouched, by pointer.
			TestTrue(TEXT("an unnamed subtree is shared, not rebuilt"),
				Root->Children[0].Node == Tree->Children[0].Node);
		}

		const FLayoutPtr Inner = SetWeightsAtPath(Tree, { 0 }, { 2.f, 5.f });
		if (TestTrue(TEXT("a nested split reweights"), Inner.IsValid() && !Inner->bLeaf))
		{
			TestEqual(TEXT("inner child 0"), Inner->Children[0].Node->Children[0].Weight, 2.f, 0.0001f);
			TestEqual(TEXT("inner child 1"), Inner->Children[0].Node->Children[1].Weight, 5.f, 0.0001f);
			TestEqual(TEXT("the root's own weights are untouched"), Inner->Children[0].Weight, 1.f, 0.0001f);
		}

		// Arity mismatch: a no-op, not a partial write. This is the drag whose split lost a child while
		// the mouse was down.
		const FLayoutPtr Mismatch = SetWeightsAtPath(Tree, {}, { 4.f, 5.f, 6.f });
		TestEqual(TEXT("a wrong weight count writes nothing"), Mismatch->Children[0].Weight, 1.f, 0.0001f);

		// A path through a leaf, and a path off the end. Both no-ops.
		TestEqual(TEXT("a path into a leaf writes nothing"),
			SetWeightsAtPath(Tree, { 1, 0 }, { 9.f, 9.f })->Children[1].Weight, 1.f, 0.0001f);
		TestEqual(TEXT("a path past the last child writes nothing"),
			SetWeightsAtPath(Tree, { 5 }, { 9.f, 9.f })->Children[0].Weight, 1.f, 0.0001f);
	}

	// ── Move: one drag, one operation. The tile leaves its slot BEFORE the target is looked up, so the
	// face divides as the user will see it.
	{
		const FLayoutPtr Tree = Layout(FString::Printf(TEXT(R"({ "type": "split", "direction": "row", "children": [
			{ "weight": 1, "node": %s }, { "weight": 1, "node": %s }, { "weight": 1, "node": %s } ] })"),
			*LeafJson(TEXT("a")), *LeafJson(TEXT("b")), *LeafJson(TEXT("c"))));

		const FUnrealCanvasFaceTileRef Target = NodeRef(TEXT("a"));
		const FLayoutPtr Moved = MoveTile(Tree, NodeRef(TEXT("c")), &Target, EUnrealCanvasFaceDropEdge::Bottom);
		ExpectKeys(*this, TEXT("the tile left its old slot and split the target"), Moved,
			TEXT("node:a | node:c | node:b"));

		// Onto the face's edge instead of onto a tile.
		const FLayoutPtr Banded = MoveTile(Tree, NodeRef(TEXT("a")), nullptr, EUnrealCanvasFaceDropEdge::Bottom);
		ExpectKeys(*this, TEXT("a move to the face edge becomes a band"), Banded, TEXT("node:b | node:c | node:a"));

		// Onto ITSELF, which is the case that has to be REFUSED. The tile's old slot is gone by the
		// time the target is looked up, so the target is not found, the split does nothing, and a
		// naive remove-then-place would leave the tile deleted by a gesture that said "move". The web
		// never reaches this -- its designer filters the dragged tile out of its own hover targets --
		// but the operation must not depend on a caller two files away remembering to.
		const FUnrealCanvasFaceTileRef Self = NodeRef(TEXT("a"));
		const FLayoutPtr OntoSelf = MoveTile(Tree, NodeRef(TEXT("a")), &Self, EUnrealCanvasFaceDropEdge::Right);
		ExpectKeys(*this, TEXT("a tile dropped on itself is left alone, not deleted"), OntoSelf,
			TEXT("node:a | node:b | node:c"));
		TestTrue(TEXT("a refused move returns the tree it was given"), LayoutsEqual(OntoSelf, Tree));

		// Same refusal for a target that is not in the tree at all -- the tile whose target was
		// removed by an undo, or by another edit, while the mouse was down.
		const FUnrealCanvasFaceTileRef Gone = NodeRef(TEXT("evicted"));
		TestTrue(TEXT("a move onto a vanished target is refused"),
			LayoutsEqual(MoveTile(Tree, NodeRef(TEXT("a")), &Gone, EUnrealCanvasFaceDropEdge::Right), Tree));

		// The refusal must not swallow the legitimate single-leaf case: a face with ONE tile, moved
		// to a band, still lands (PlaceTile's empty-face branch puts it back as the whole layout).
		const FLayoutPtr Lone = Layout(LeafJson(TEXT("only")));
		ExpectKeys(*this, TEXT("the last tile can still be moved"),
			MoveTile(Lone, NodeRef(TEXT("only")), nullptr, EUnrealCanvasFaceDropEdge::Top), TEXT("node:only"));

		// PlaceTile's three-way choice, including the empty face.
		TestTrue(TEXT("placing onto an empty face gives a lone leaf"),
			PlaceTile(nullptr, nullptr, EUnrealCanvasFaceDropEdge::Right, NodeRef(TEXT("x")))->bLeaf);
	}

	// ── Drop zones. Corners resolve by NORMALISED distance, so a wide short tile's corner is not always
	// "top" -- which is the whole reason the zones are computed in fractions rather than pixels.
	{
		// 400 x 100, band 0.3: the left zone is 120px wide, the top zone only 30px tall.
		const TOptional<EUnrealCanvasFaceDropEdge> Corner = DropZoneAt(10.f, 10.f, 400.f, 100.f);
		if (TestTrue(TEXT("a corner is in a zone"), Corner.IsSet()))
		{
			// fx = 0.025, fy = 0.1 -- left is proportionally nearer, even though 10px == 10px.
			TestTrue(TEXT("a wide tile's corner resolves to the near EDGE, not the near pixel"),
				Corner.GetValue() == EUnrealCanvasFaceDropEdge::Left);
		}

		TestTrue(TEXT("the middle is a dead zone"), !DropZoneAt(200.f, 50.f, 400.f, 100.f).IsSet());
		TestTrue(TEXT("hard left"), DropZoneAt(2.f, 50.f, 400.f, 100.f).Get(EUnrealCanvasFaceDropEdge::Bottom) == EUnrealCanvasFaceDropEdge::Left);
		TestTrue(TEXT("hard right"), DropZoneAt(398.f, 50.f, 400.f, 100.f).Get(EUnrealCanvasFaceDropEdge::Left) == EUnrealCanvasFaceDropEdge::Right);
		TestTrue(TEXT("hard top"), DropZoneAt(200.f, 1.f, 400.f, 100.f).Get(EUnrealCanvasFaceDropEdge::Left) == EUnrealCanvasFaceDropEdge::Top);
		TestTrue(TEXT("hard bottom"), DropZoneAt(200.f, 99.f, 400.f, 100.f).Get(EUnrealCanvasFaceDropEdge::Left) == EUnrealCanvasFaceDropEdge::Bottom);

		// The band edge is inclusive, matching the web's `<=` / `>=`.
		TestTrue(TEXT("the band boundary is inside the zone"),
			DropZoneAt(120.f, 50.f, 400.f, 100.f).Get(EUnrealCanvasFaceDropEdge::Bottom) == EUnrealCanvasFaceDropEdge::Left);

		// A zero-sized tile has no zones rather than dividing by zero. This is the tile the solver
		// collapsed to nothing on an over-constrained face -- it is on screen and it can be hovered.
		TestFalse(TEXT("a collapsed tile has no drop zone"), DropZoneAt(0.f, 0.f, 0.f, 100.f).IsSet());
		TestFalse(TEXT("a zero-height tile has no drop zone"), DropZoneAt(10.f, 0.f, 400.f, 0.f).IsSet());
	}

	// ── Divider drags. Weights only -- where the grip IS is geometry, gated next door against the
	// leaf rects. The numbers below are worked from the web's own handler, and the point of most of
	// them is that a pixel of pointer movement must buy the same pixel of tile whatever the split's
	// weights happen to add up to.
	{
		// The plain case: half of 400px, dragged 100px right, is 300/100 -- so 1.5 against 0.5.
		const TArray<float> Even = DividerWeights({ 1.f, 1.f }, 0, 100.f, 400.f);
		TestEqual(TEXT("the leading child takes the drag"), Even[0], 1.5f);
		TestEqual(TEXT("its neighbour gives it up"), Even[1], 0.5f);

		// The same drag on a split whose weights total 3, not 2. If the conversion went through the
		// PAIR instead of the SUM this would come out at 141px instead of 150px, and the grip would
		// lag the pointer on every split with a third sibling -- which is most real faces.
		const TArray<float> Three = DividerWeights({ 1.f, 1.f, 1.f }, 0, 50.f, 300.f);
		TestEqual(TEXT("weights are relative, so the sum sets the exchange rate"), Three[0], 1.5f);
		TestEqual(TEXT("the pair's combined weight is held"), Three[0] + Three[1], 2.f);
		TestEqual(TEXT("a sibling outside the pair does not move"), Three[2], 1.f);

		// Dragged past the end. 8% of the pair is the floor, so a tile can be squeezed but not deleted.
		const TArray<float> Far = DividerWeights({ 1.f, 1.f }, 0, 10000.f, 400.f);
		TestEqual(TEXT("the neighbour keeps its floor"), Far[1], 0.16f);
		const TArray<float> Back = DividerWeights({ 1.f, 1.f }, 0, -10000.f, 400.f);
		TestEqual(TEXT("and so does the child being dragged"), Back[0], 0.16f);

		// A stored weight of 0 is legal in the document and would make the pair's combined weight 0
		// too -- every clamp collapses and the grip stops responding, which reads as a frozen UI. The
		// floor keeps it live: half and half becomes 60/40 for this drag.
		const TArray<float> Zeroed = DividerWeights({ 0.f, 0.f }, 0, 10.f, 100.f);
		const float ZeroedSum = Zeroed[0] + Zeroed[1];
		TestTrue(TEXT("a zero-weight split still responds"), ZeroedSum > 0.f);
		TestEqual(TEXT("and moves by the fraction dragged"), Zeroed[0] / ZeroedSum, 0.6f, 1e-4f);

		// Nonsense in, input out -- never a partial write. A stale index from a layout that changed
		// mid-drag must not reweight some other pair.
		TestEqual(TEXT("the last child has no divider after it"),
			DividerWeights({ 1.f, 1.f }, 1, 50.f, 400.f), TArray<float>({ 1.f, 1.f }));
		TestEqual(TEXT("an out-of-range index is a no-op"),
			DividerWeights({ 1.f, 1.f }, 7, 50.f, 400.f), TArray<float>({ 1.f, 1.f }));
		TestEqual(TEXT("a zero-extent split is a no-op"),
			DividerWeights({ 1.f, 1.f }, 0, 50.f, 0.f), TArray<float>({ 1.f, 1.f }));
	}

	// ── Round-tripping an edited tree back to the document. Serialisation is not a byte-inverse of the
	// reader (the reader canonicalises), but it must be a FIXPOINT -- otherwise saving a face twice
	// rewrites it twice and every canvas churns.
	{
		const FLayoutPtr Tree = Layout(FString::Printf(TEXT(R"({ "type": "split", "direction": "row", "children": [
			{ "weight": 1, "node": { "type": "split", "direction": "column", "children": [
				{ "weight": 1, "node": %s },
				{ "weight": 1, "node": { "type": "leaf", "ref": { "kind": "trigger", "nodeId": "a" } } } ] } },
			{ "weight": 2.5, "node": { "type": "leaf", "ref": { "kind": "preview", "pinId": "p1" } } } ] })"),
			*LeafJson(TEXT("a"))));

		const FLayoutPtr Reparsed = FUnrealCanvasFaceLayoutNode::FromJson(FUnrealCanvasFaceLayoutNode::ToJson(Tree));
		TestTrue(TEXT("a serialised tree reads back identical"), LayoutsEqual(Tree, Reparsed));

		const FLayoutPtr Twice = FUnrealCanvasFaceLayoutNode::FromJson(FUnrealCanvasFaceLayoutNode::ToJson(Reparsed));
		TestTrue(TEXT("serialisation is a fixpoint"), LayoutsEqual(Reparsed, Twice));

		// An emptied face stores an explicit null -- which is what keeps it marked as AUTHORED, so it
		// stays empty instead of silently re-deriving from the legacy grid.
		const TSharedPtr<FJsonValue> Null = FUnrealCanvasFaceLayoutNode::ToJson(nullptr);
		TestTrue(TEXT("an empty face serialises as JSON null"),
			Null.IsValid() && Null->Type == EJson::Null);

		// Equality is structural, not by pointer: a tree rebuilt from JSON is equal to one built by
		// operations, which is what lets a designer ask "did this drag change anything".
		TestFalse(TEXT("a reweighted tree is not equal"),
			LayoutsEqual(Tree, SetWeightsAtPath(Tree, {}, { 1.f, 9.f })));
		TestTrue(TEXT("a no-op reweight is equal"),
			LayoutsEqual(Tree, SetWeightsAtPath(Tree, { 9 }, { 1.f, 9.f })));
	}

	return true;
}

// ── The real corpus ──────────────────────────────────────────────────────────

/**
 * Every operation, on every face the product has actually produced.
 *
 * The fixtures above cover the rules someone thought of; this covers the trees real authoring makes
 * -- deeply nested splits, faces with a single leaf, faces naming the same ref twice, trigger buttons
 * beside their own tiles. Two things are asserted locally (an edit never produces a tree the solver
 * cannot lay out, and a serialised tree reads back identical), and everything is dumped for
 * `face-edit-check.mjs` to diff against the TypeScript running the same operations on the same trees.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasFaceEditsRealCorpusTest, "UnrealCanvas.FaceEdits.RealCorpus", UnrealCanvasTest::Flags)

bool FUnrealCanvasFaceEditsRealCorpusTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasFaceEditsTest;
	using namespace UnrealCanvasFaceEdits;

	const FString DumpPath = FPlatformMisc::GetEnvironmentVariable(TEXT("UNREALCANVAS_FACE_EDIT_DUMP"));
	const TArray<TSharedPtr<FJsonValue>> ZoneDump = BuildDropZoneSamples();
	TArray<TSharedPtr<FJsonValue>> Dump;

	// The drop-zone half needs no corpus, so a skip below still produces a usable artifact rather than
	// nothing at all.
	const FString StorageRoot = FPlatformMisc::GetEnvironmentVariable(TEXT("UNREALCANVAS_STORAGE_ROOT"));
	if (StorageRoot.IsEmpty())
	{
		AddInfo(TEXT("SKIP: set UNREALCANVAS_STORAGE_ROOT to a Unreal Canvas storage root to sweep the real face corpus."));
		WriteDump(*this, DumpPath, Dump, ZoneDump);
		return true;
	}

	const FString CanvasDir = FPaths::Combine(StorageRoot, TEXT("canvases"));
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *FPaths::Combine(CanvasDir, TEXT("*.json")), /*Files*/ true, /*Directories*/ false);
	if (Files.IsEmpty())
	{
		AddInfo(FString::Printf(TEXT("SKIP: no canvases found under '%s'."), *CanvasDir));
		WriteDump(*this, DumpPath, Dump, ZoneDump);
		return true;
	}

	// Two refs that cannot collide with anything in a real document, so a "place" is always a genuine
	// insertion and never an accidental duplicate of a leaf already on the face.
	const FUnrealCanvasFaceTileRef ProbeA = NodeRef(TEXT("__unrealcanvas_probe_a__"));
	const FUnrealCanvasFaceTileRef ProbeB = TriggerRef(TEXT("__unrealcanvas_probe_b__"));

	int32 FacesSwept = 0;
	int32 OpsApplied = 0;
	int32 SingleLeafFaces = 0;
	int32 NestedSplitFaces = 0;
	int32 EmptiedByRemoval = 0;
	int32 DividersSeen = 0;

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

		for (const TSharedPtr<FJsonValue>& Value : *Nodes)
		{
			const TSharedPtr<FJsonObject>* NodePtr = nullptr;
			if (!Value.IsValid() || !Value->TryGetObject(NodePtr) || !NodePtr)
			{
				continue;
			}

			const FUnrealCanvasFace Face = FUnrealCanvasFace::FromNodeJson(*NodePtr);
			if (!Face.IsValid() || !Face.Layout.IsValid())
			{
				continue;
			}

			++FacesSwept;

			TArray<FUnrealCanvasFaceTileRef> Refs;
			Face.Layout->CollectLeafRefs(Refs);
			if (Refs.Num() == 1)
			{
				++SingleLeafFaces;
			}

			const FUnrealCanvasFaceTileRef& First = Refs[0];
			const FUnrealCanvasFaceTileRef& Last = Refs.Last();

			// The move's target is the first leaf that is NOT the one being moved -- with a null target
			// (a band move) when there is no such leaf, which is a single-tile face or one naming the
			// same ref throughout. Deliberate: a self-drop is the one place the C++ diverges from the
			// TypeScript on purpose (MoveTile refuses rather than deleting), and a gate that compared
			// the two there would be asserting the divergence instead of the rules. It is asserted in
			// the fixtures above, where it belongs.
			const FUnrealCanvasFaceTileRef* MoveTarget = Refs.FindByPredicate(
				[&Last](const FUnrealCanvasFaceTileRef& Candidate) { return !RefsEqual(Candidate, Last); });

			// A deterministic script, derived from the face itself so the JS side can reproduce it
			// exactly with no shared random seed: drop onto the first leaf, drop onto the face's edge,
			// move the last leaf onto the first, take the first off, reweight the root, reweight the
			// first nested split, and prune to every other leaf. Each runs from the ORIGINAL tree so a
			// divergence names one operation instead of cascading; the chain at the end covers
			// composition.
			struct FStep
			{
				const TCHAR* Name;
				FLayoutPtr Result;
			};
			TArray<FStep> Steps;

			Steps.Add({ TEXT("placeOnFirstRight"),
				PlaceTile(Face.Layout, &First, EUnrealCanvasFaceDropEdge::Right, ProbeA) });
			Steps.Add({ TEXT("placeOnFirstTop"),
				PlaceTile(Face.Layout, &First, EUnrealCanvasFaceDropEdge::Top, ProbeA) });
			Steps.Add({ TEXT("placeRootBottom"),
				PlaceTile(Face.Layout, nullptr, EUnrealCanvasFaceDropEdge::Bottom, ProbeB) });
			Steps.Add({ TEXT("placeRootLeft"),
				PlaceTile(Face.Layout, nullptr, EUnrealCanvasFaceDropEdge::Left, ProbeB) });
			Steps.Add({ TEXT("moveLastOntoFirst"),
				MoveTile(Face.Layout, Last, MoveTarget, EUnrealCanvasFaceDropEdge::Bottom) });
			Steps.Add({ TEXT("removeFirst"), RemoveLeaf(Face.Layout, First) });

			TArray<float> RootWeights;
			if (!Face.Layout->bLeaf)
			{
				for (int32 Index = 0; Index < Face.Layout->Children.Num(); ++Index)
				{
					RootWeights.Add(static_cast<float>(Index + 1));
				}
			}
			Steps.Add({ TEXT("reweightRoot"), SetWeightsAtPath(Face.Layout, {}, RootWeights) });

			TArray<int32> NestedPath;
			if (FirstNestedSplitPath(Face.Layout, NestedPath))
			{
				++NestedSplitFaces;
			}
			TArray<float> NestedWeights;
			{
				// The arity of whatever the path lands on, so the reweight is a real one rather than an
				// arity-mismatch no-op. Resolved by walking the path, which the JS mirrors.
				const FUnrealCanvasFaceLayoutNode* At = Face.Layout.Get();
				for (const int32 Index : NestedPath)
				{
					At = (At && !At->bLeaf && At->Children.IsValidIndex(Index)) ? At->Children[Index].Node.Get() : nullptr;
				}
				if (At && !At->bLeaf)
				{
					for (int32 Index = 0; Index < At->Children.Num(); ++Index)
					{
						NestedWeights.Add(static_cast<float>(Index + 2));
					}
				}
			}
			Steps.Add({ TEXT("reweightNested"), SetWeightsAtPath(Face.Layout, NestedPath, NestedWeights) });

			TArray<FUnrealCanvasFaceTileRef> Keep;
			for (int32 Index = 0; Index < Refs.Num(); Index += 2)
			{
				Keep.Add(Refs[Index]);
			}
			Steps.Add({ TEXT("pruneAlternate"), PruneToRefs(Face.Layout, Keep) });

			// A divider drag, taken from the arrangement the widget would actually put grips on rather
			// than from an invented path -- so the split being reweighted is one a user can really grab.
			//
			// Only half of this crosses to the JS, deliberately. The GEOMETRY half (which seam, how long
			// the split is) has no web counterpart to diff against: the web's dividers ARE the flex gaps,
			// in-flow items the browser positions, so it never computes a divider rect and there is
			// nothing there to disagree with. What was ported is the WEIGHT rule, and that is what gets
			// dumped -- with the numbers this solve fed it, so the JS reproduces the drag without having
			// to re-derive a geometry it does not have. Divider geometry is gated separately, against the
			// leaf rects, in UnrealCanvas.FaceLayout.Dividers.
			TArray<int32> DividerPath;
			int32 DividerIndex = INDEX_NONE;
			TArray<float> DividerIn;
			float DividerExtent = 0.f;
			constexpr float DividerDelta = 37.f;
			{
				const FUnrealCanvasFaceArrangement Arrangement =
					Face.SolveArrangement(640.f, 480.f, UnrealCanvasFace::TileGap);
				// EVERY divider, before picking one -- a loop that validated only up to the first
				// adjustable seam would leave most of the corpus's grips unchecked, and the fixed-
				// neighbour ones are exactly where a path is most likely to be wrong.
				for (const FUnrealCanvasFaceDivider& Divider : Arrangement.Dividers)
				{
					// The one property a drag depends on: that the path and the weights a divider
					// reports name ITS OWN split. Writing a divider's own weights back must change
					// nothing -- if it does, the path points somewhere else, and the first drag would
					// reweight a split the user is not touching. Needs no web counterpart, because it
					// is a claim about the tree rather than about the rules.
					if (!LayoutsEqual(Face.Layout, SetWeightsAtPath(Face.Layout, Divider.Path, Divider.Weights)))
					{
						AddError(FString::Printf(
							TEXT("%s: the divider at seam %d does not name the split it sits in"),
							*File, Divider.Index));
					}
					++DividersSeen;
				}

				for (const FUnrealCanvasFaceDivider& Divider : Arrangement.Dividers)
				{
					// Skipping the fixed-neighbour ones matches what the designer offers: a grip that
					// cannot move is not drawn, so dragging it is not a case that exists.
					if (!Divider.bAdjustable)
					{
						continue;
					}
					DividerPath = Divider.Path;
					DividerIndex = Divider.Index;
					DividerIn = Divider.Weights;
					DividerExtent = Divider.SplitExtent;
					break;
				}
			}
			Steps.Add({ TEXT("dragFirstDivider"), DividerIndex == INDEX_NONE
				? Face.Layout
				: SetWeightsAtPath(Face.Layout, DividerPath,
					DividerWeights(DividerIn, DividerIndex, DividerDelta, DividerExtent)) });

			// Composition: place, then move, then remove, each on the last result.
			{
				FLayoutPtr Chained = PlaceTile(Face.Layout, &First, EUnrealCanvasFaceDropEdge::Right, ProbeA);
				Chained = MoveTile(Chained, ProbeA, nullptr, EUnrealCanvasFaceDropEdge::Top);
				Chained = RemoveLeaf(Chained, Last);
				Steps.Add({ TEXT("chained"), Chained });
			}

			// Removing every leaf must reach exactly null, never a husk split with no children -- a husk
			// would read back as a face that is still authored but cannot be drawn.
			{
				FLayoutPtr Draining = Face.Layout;
				for (const FUnrealCanvasFaceTileRef& Ref : Refs)
				{
					Draining = RemoveLeaf(Draining, Ref);
				}
				if (Draining.IsValid())
				{
					AddError(FString::Printf(TEXT("%s: removing every leaf left a tree behind (%s)"),
						*File, *KeyList(Draining)));
				}
				else
				{
					++EmptiedByRemoval;
				}
			}

			TSharedRef<FJsonObject> Record = MakeShared<FJsonObject>();
			FString NodeId;
			(*NodePtr)->TryGetStringField(TEXT("id"), NodeId);
			Record->SetStringField(TEXT("canvas"), FPaths::GetBaseFilename(File));
			Record->SetStringField(TEXT("node"), NodeId);
			Record->SetField(TEXT("start"), FUnrealCanvasFaceLayoutNode::ToJson(Face.Layout));

			TSharedRef<FJsonObject> Results = MakeShared<FJsonObject>();
			for (const FStep& Step : Steps)
			{
				++OpsApplied;

				// Locally: whatever an operation produced, the solver must still be able to lay it out.
				// An edit that mints a NaN or a negative extent would otherwise only surface as a tile
				// drawn off the node, hours later, in the designer.
				if (Step.Result.IsValid())
				{
					FUnrealCanvasFace Edited = Face;
					Edited.Layout = Step.Result;
					for (const TPair<FString, FBox2f>& Rect : Edited.SolveLeafRects(640.f, 480.f, UnrealCanvasFace::TileGap))
					{
						const FVector2f Size = Rect.Value.GetSize();
						if (!FMath::IsFinite(Size.X) || !FMath::IsFinite(Size.Y) || Size.X < 0.f || Size.Y < 0.f)
						{
							AddError(FString::Printf(TEXT("%s: after %s, leaf '%s' solves to (%f, %f)"),
								*File, Step.Name, *Rect.Key, Size.X, Size.Y));
						}
					}

					// And it must survive the document: an edited tree that does not read back is a tree
					// the designer could author but never save.
					if (!LayoutsEqual(Step.Result, FUnrealCanvasFaceLayoutNode::FromJson(FUnrealCanvasFaceLayoutNode::ToJson(Step.Result))))
					{
						AddError(FString::Printf(TEXT("%s: after %s, the tree does not survive a save/load"),
							*File, Step.Name));
					}
				}

				Results->SetField(Step.Name, FUnrealCanvasFaceLayoutNode::ToJson(Step.Result));
			}

			// The inputs the JS side needs to reproduce the script without re-deriving it.
			TSharedRef<FJsonObject> Script = MakeShared<FJsonObject>();
			Script->SetStringField(TEXT("firstRef"), First.Key());
			Script->SetStringField(TEXT("lastRef"), Last.Key());
			if (MoveTarget)
			{
				Script->SetStringField(TEXT("moveTarget"), MoveTarget->Key());
			}
			else
			{
				Script->SetField(TEXT("moveTarget"), MakeShared<FJsonValueNull>());
			}
			TArray<TSharedPtr<FJsonValue>> PathJson;
			for (const int32 Index : NestedPath)
			{
				PathJson.Add(MakeShared<FJsonValueNumber>(Index));
			}
			Script->SetArrayField(TEXT("nestedPath"), PathJson);

			TArray<TSharedPtr<FJsonValue>> DividerPathJson;
			for (const int32 Index : DividerPath)
			{
				DividerPathJson.Add(MakeShared<FJsonValueNumber>(Index));
			}
			TArray<TSharedPtr<FJsonValue>> DividerWeightsJson;
			for (const float Weight : DividerIn)
			{
				DividerWeightsJson.Add(MakeShared<FJsonValueNumber>(Weight));
			}
			Script->SetArrayField(TEXT("dividerPath"), DividerPathJson);
			Script->SetNumberField(TEXT("dividerIndex"), DividerIndex);
			Script->SetArrayField(TEXT("dividerWeights"), DividerWeightsJson);
			Script->SetNumberField(TEXT("dividerExtent"), DividerExtent);
			Script->SetNumberField(TEXT("dividerDelta"), DividerDelta);

			Record->SetObjectField(TEXT("script"), Script);
			Record->SetObjectField(TEXT("results"), Results);
			Dump.Add(MakeShared<FJsonValueObject>(Record));
		}
	}

	AddInfo(FString::Printf(TEXT("Edits: %d operation(s) over %d face(s) -- %d single-leaf, %d with a nested split."),
		OpsApplied, FacesSwept, SingleLeafFaces, NestedSplitFaces));
	AddInfo(FString::Printf(TEXT("%d/%d face(s) empty cleanly when every leaf is removed."),
		EmptiedByRemoval, FacesSwept));
	AddInfo(FString::Printf(TEXT("%d divider(s) each name the split they sit in."), DividersSeen));

	WriteDump(*this, DumpPath, Dump, ZoneDump);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
