// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Exact, table-driven geometry tests for the shared layered layout.

#include "Misc/AutomationTest.h"
#include "GraphDsl/GraphDslLayeredLayout.h"
#include "GraphDsl/GraphDslLayoutLibrary.h"
#include "Tests/GraphDslTestFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

using namespace UE::GraphDsl;

namespace LayeredLayoutTest
{
	FLayeredLayoutNode Free(int32 Cluster = 0, bool bBoxed = false, bool bLonely = false)
	{
		FLayeredLayoutNode Node;
		Node.Cluster = Cluster;
		Node.bBoxedCluster = bBoxed;
		Node.bLonely = bLonely;
		return Node;
	}

	FLayeredLayoutNode Pinned(int32 X, int32 Y, int32 Cluster = 0, bool bBoxed = false)
	{
		FLayeredLayoutNode Node;
		Node.Cluster = Cluster;
		Node.bBoxedCluster = bBoxed;
		Node.bPinned = true;
		Node.Position = FIntPoint(X, Y);
		return Node;
	}
}

BEGIN_DEFINE_SPEC(FGraphDslLayeredLayoutSpec, "GraphDsl.LayeredLayout", GraphDslTest::Flags)
	void ExpectPos(const TCHAR* What, const FIntPoint& Actual, const FIntPoint& Expected)
	{
		TestTrue(FString::Printf(TEXT("%s: got (%d, %d), expected (%d, %d)"),
			What, Actual.X, Actual.Y, Expected.X, Expected.Y), Actual == Expected);
	}
END_DEFINE_SPEC(FGraphDslLayeredLayoutSpec)

void FGraphDslLayeredLayoutSpec::Define()
{
	Describe(TEXT("RunLayeredLayout"), [this]()
	{
		It(TEXT("lays a nested box out INSIDE its parent's arrangement (';;' cluster parents)"), [this]()
		{
			// The nested box containing b is a rigid middle cell in the a -> b -> c chain.
			TArray<FLayeredLayoutNode> Nodes = { LayeredLayoutTest::Free(0, true), LayeredLayoutTest::Free(1, true), LayeredLayoutTest::Free(0, true) };
			TArray<FLayeredLayoutEdge> Edges;
			Edges.AddDefaulted_GetRef() = { 0, 1 };
			Edges.AddDefaulted_GetRef() = { 1, 2 };
			const TArray<int32> ClusterParents = { INDEX_NONE, 0 };
			TArray<FIntPoint> Out;
			RunLayeredLayout(Nodes, Edges, &ClusterParents, Out);
			// Each box adds BoxSideInflation around its members.
			ExpectPos(TEXT("a heads the in-box chain"), Out[0], FIntPoint(50, 0));
			ExpectPos(TEXT("b (the inner box) mid-chain"), Out[1], FIntPoint(450, 0));
			ExpectPos(TEXT("c one stride further"), Out[2], FIntPoint(850, 0));
		});

		It(TEXT("keeps sibling boxes that hold only boxes apart"), [this]()
		{
			// Boxes 0 and 1 hold no nodes; box 0 holds boxes 2 and 4, box 1 holds box 3. Wires run a -> b -> c.
			TArray<FLayeredLayoutNode> Nodes = { LayeredLayoutTest::Free(2, true), LayeredLayoutTest::Free(3, true), LayeredLayoutTest::Free(4, true) };
			TArray<FLayeredLayoutEdge> Edges;
			Edges.AddDefaulted_GetRef() = { 0, 1 };
			Edges.AddDefaulted_GetRef() = { 1, 2 };
			const TArray<int32> ClusterParents = { INDEX_NONE, INDEX_NONE, 0, 1, 0 };
			TArray<FIntPoint> Out;
			RunLayeredLayout(Nodes, Edges, &ClusterParents, Out);
			const FIntRect Outer0(Out[0].ComponentMin(Out[2]), Out[0].ComponentMax(Out[2]) + Nodes[0].Size);
			const FIntRect Outer1(Out[1], Out[1] + Nodes[1].Size);
			TestFalse(FString::Printf(TEXT("box 0 spans (%d, %d)-(%d, %d) and must not cover b at (%d, %d)"),
				Outer0.Min.X, Outer0.Min.Y, Outer0.Max.X, Outer0.Max.Y, Out[1].X, Out[1].Y), Outer0.Intersect(Outer1));
		});

		/** The script-facing nested-layout entry point accepts caller-supplied cluster IDs and parent
		 * links. These malformed inputs verify bounded, crash-free behavior rather than exact geometry. */
		It(TEXT("tolerates a cluster id at MAX_int32 without corrupting the cluster table"), [this]()
		{
			TArray<FLayeredLayoutNode> Nodes = { LayeredLayoutTest::Free(MAX_int32) };
			TArray<FLayeredLayoutEdge> Edges;
			const TArray<int32> ClusterParents = { INDEX_NONE };
			TArray<FIntPoint> Out;
			RunLayeredLayout(Nodes, Edges, &ClusterParents, Out);
			TestEqual(TEXT("one position returned"), Out.Num(), 1);
		});

		It(TEXT("tolerates a huge cluster id without allocating a table that size"), [this]()
		{
			TArray<FLayeredLayoutNode> Nodes = { LayeredLayoutTest::Free(200000000) };
			TArray<FLayeredLayoutEdge> Edges;
			TArray<FIntPoint> Out;
			RunLayeredLayout(Nodes, Edges, Out);
			TestEqual(TEXT("one position returned"), Out.Num(), 1);
		});

		It(TEXT("tolerates a negative cluster id on the core entry point"), [this]()
		{
			// The script-facing library clamps negative ids (tested separately); the core does not.
			TArray<FLayeredLayoutNode> Nodes = { LayeredLayoutTest::Free(-7) };
			TArray<FLayeredLayoutEdge> Edges;
			TArray<FIntPoint> Out;
			RunLayeredLayout(Nodes, Edges, Out);
			TestEqual(TEXT("one position returned"), Out.Num(), 1);
		});

		It(TEXT("ignores an out-of-range ClusterParents hop instead of indexing out of bounds"), [this]()
		{
			TArray<FLayeredLayoutNode> Nodes = { LayeredLayoutTest::Free(0, /*bBoxed*/ true) };
			TArray<FLayeredLayoutEdge> Edges;
			const TArray<int32> ClusterParents = { 5 }; // cluster 0's parent, 5, does not exist
			TArray<FIntPoint> Out;
			RunLayeredLayout(Nodes, Edges, &ClusterParents, Out);
			TestEqual(TEXT("one position returned"), Out.Num(), 1);
			TestTrue(TEXT("position stays sane"), FMath::Abs(Out[0].X) < 100000 && FMath::Abs(Out[0].Y) < 100000);
		});

		It(TEXT("treats a ClusterParents cycle as no relationship instead of folding every cluster away"), [this]()
		{
			// A parent cycle must not leave nodes without placement cells.
			TArray<FLayeredLayoutNode> Nodes = { LayeredLayoutTest::Free(0, true), LayeredLayoutTest::Free(1, true), LayeredLayoutTest::Free(2, true) };
			TArray<FLayeredLayoutEdge> Edges;
			const TArray<int32> ClusterParents = { 1, 2, 1 };
			TArray<FIntPoint> Out;
			RunLayeredLayout(Nodes, Edges, &ClusterParents, Out);
			TestEqual(TEXT("three positions returned"), Out.Num(), 3);
			for (const FIntPoint& Pos : Out)
			{
				TestTrue(TEXT("position stays sane"), FMath::Abs(Pos.X) < 100000 && FMath::Abs(Pos.Y) < 100000);
			}
			TestTrue(TEXT("each cluster got its own cell, not a shared or missing one"),
				Out[0] != Out[1] && Out[1] != Out[2] && Out[0] != Out[2]);
		});

		It(TEXT("flows a chain left to right, its pure-source head tucked under the first consumer"), [this]()
		{
			// The single-consumer feeder a is absorbed beneath b.
			TArray<FLayeredLayoutNode> Nodes = { LayeredLayoutTest::Free(), LayeredLayoutTest::Free(), LayeredLayoutTest::Free() };
			TArray<TPair<int32, int32>> Edges = { {0, 1}, {1, 2} };
			TArray<FIntPoint> Out;
			RunLayeredLayout(Nodes, Edges, Out);
			ExpectPos(TEXT("b heads the chain"), Out[1], FIntPoint(0, 0));
			ExpectPos(TEXT("a tucked beneath b"), Out[0], FIntPoint(0, LayeredLayout::RowStride));
			ExpectPos(TEXT("c one stride right"), Out[2], FIntPoint(LayeredLayout::ColumnStride, 0));
		});

		It(TEXT("tucks dedicated feeders beneath their consumer"), [this]()
		{
			// Both single-consumer feeders tuck beneath c in document order.
			TArray<FLayeredLayoutNode> Nodes = { LayeredLayoutTest::Free(), LayeredLayoutTest::Free(), LayeredLayoutTest::Free() };
			TArray<TPair<int32, int32>> Edges = { {0, 2}, {1, 2} };
			TArray<FIntPoint> Out;
			RunLayeredLayout(Nodes, Edges, Out);
			ExpectPos(TEXT("c on top"), Out[2], FIntPoint(0, 0));
			ExpectPos(TEXT("a tucked first"), Out[0], FIntPoint(0, LayeredLayout::RowStride));
			ExpectPos(TEXT("b tucked second"), Out[1], FIntPoint(0, 2 * LayeredLayout::RowStride));
		});

		It(TEXT("pulls a SHARED feeder next to its consumers (ALAP)"), [this]()
		{
			// The shared feeder c remains independent while a is absorbed beneath b.
			TArray<FLayeredLayoutNode> Nodes = { LayeredLayoutTest::Free(), LayeredLayoutTest::Free(), LayeredLayoutTest::Free(), LayeredLayoutTest::Free(), LayeredLayoutTest::Free() };
			TArray<TPair<int32, int32>> Edges = { {0, 1}, {1, 3}, {2, 3}, {1, 4}, {2, 4} };
			TArray<FIntPoint> Out;
			RunLayeredLayout(Nodes, Edges, Out);
			ExpectPos(TEXT("b at the origin"), Out[1], FIntPoint(0, 0));
			ExpectPos(TEXT("a tucked beneath b"), Out[0], FIntPoint(0, LayeredLayout::RowStride));
			ExpectPos(TEXT("c stacks below the pair"), Out[2], FIntPoint(0, 2 * LayeredLayout::RowStride));
			ExpectPos(TEXT("g on the barycenter row"), Out[3], FIntPoint(LayeredLayout::ColumnStride, LayeredLayout::RowStride));
			ExpectPos(TEXT("g2 stacks below g"), Out[4], FIntPoint(LayeredLayout::ColumnStride, 2 * LayeredLayout::RowStride));
		});

		It(TEXT("lays a cross-unit cycle out side by side (SCC condensation)"), [this]()
		{
			// A two-cell cycle is condensed and placed side by side in document order.
			TArray<FLayeredLayoutNode> Nodes = { LayeredLayoutTest::Free(0, /*bBoxed*/ true), LayeredLayoutTest::Free(1, /*bBoxed*/ true) };
			TArray<TPair<int32, int32>> Edges = { {0, 1}, {1, 0} };
			TArray<FIntPoint> Out;
			RunLayeredLayout(Nodes, Edges, Out);
			// Each single-member box is one inflated cell.
			ExpectPos(TEXT("first in doc order at column 0, inset"), Out[0], FIntPoint(50, 0));
			ExpectPos(TEXT("second one box-column right"), Out[1], FIntPoint(500, 0));
		});

		It(TEXT("spills a column past the height budget one column right"), [this]()
		{
			// The first node beyond ColumnHeightBudget starts a new column.
			TArray<FLayeredLayoutNode> Nodes;
			for (int32 Index = 0; Index < 10; ++Index)
			{
				Nodes.Add(LayeredLayoutTest::Free(0, false, /*bLonely*/ true));
			}
			TArray<TPair<int32, int32>> Edges;
			TArray<FIntPoint> Out;
			RunLayeredLayout(Nodes, Edges, Out);
			ExpectPos(TEXT("ninth still inside the budget"), Out[8], FIntPoint(0, 8 * LayeredLayout::RowStride));
			ExpectPos(TEXT("tenth spills right"), Out[9], FIntPoint(LayeredLayout::ColumnStride, 0));
		});

		It(TEXT("echoes a pinned node and places free nodes clear of it"), [this]()
		{
			TArray<FLayeredLayoutNode> Nodes = { LayeredLayoutTest::Pinned(0, 100), LayeredLayoutTest::Free(0, false, /*bLonely*/ true) };
			TArray<TPair<int32, int32>> Edges;
			TArray<FIntPoint> Out;
			RunLayeredLayout(Nodes, Edges, Out);
			ExpectPos(TEXT("pinned position echoes"), Out[0], FIntPoint(0, 100));
			ExpectPos(TEXT("free node steps below the obstacle"), Out[1], FIntPoint(0, 100 + LayeredLayout::RowStride));
		});

		It(TEXT("a pinned member anchors its box; unpinned members follow the pin"), [this]()
		{
			// The first pinned member anchors the box; unpinned members retain relative placement.
			TArray<FLayeredLayoutNode> Nodes = {
				LayeredLayoutTest::Pinned(0, 600, /*Cluster*/ 0, /*bBoxed*/ true),
				LayeredLayoutTest::Free(0, /*bBoxed*/ true),
				LayeredLayoutTest::Free(1, false, /*bLonely*/ true),
			};
			TArray<TPair<int32, int32>> Edges;
			TArray<FIntPoint> Out;
			RunLayeredLayout(Nodes, Edges, Out);
			ExpectPos(TEXT("pinned member echoes"), Out[0], FIntPoint(0, 600));
			ExpectPos(TEXT("unpinned member follows its box to the pin"), Out[1], FIntPoint(0, 600 + LayeredLayout::RowStride));
			ExpectPos(TEXT("free node takes the vacated column top"), Out[2], FIntPoint(0, 0));
		});

		It(TEXT("additional pinned members stretch the box without moving it"), [this]()
		{
			// The first pin anchors the box; later pins remain fixed and enlarge its obstacle bounds.
			TArray<FLayeredLayoutNode> Nodes = {
				LayeredLayoutTest::Pinned(500, 600, /*Cluster*/ 0, /*bBoxed*/ true),
				LayeredLayoutTest::Free(0, /*bBoxed*/ true),
				LayeredLayoutTest::Pinned(500, 1200, /*Cluster*/ 0, /*bBoxed*/ true),
				LayeredLayoutTest::Free(1, false, /*bLonely*/ true),
			};
			TArray<TPair<int32, int32>> Edges;
			TArray<FIntPoint> Out;
			RunLayeredLayout(Nodes, Edges, Out);
			ExpectPos(TEXT("first pin echoes"), Out[0], FIntPoint(500, 600));
			ExpectPos(TEXT("unpinned member follows the FIRST pin"), Out[1], FIntPoint(500, 600 + LayeredLayout::RowStride));
			ExpectPos(TEXT("second pin echoes, unmoved by the solve"), Out[2], FIntPoint(500, 1200));
			ExpectPos(TEXT("free node ignores the box's far-away rect"), Out[3], FIntPoint(0, 0));
		});

		It(TEXT("is deterministic (same input, same output)"), [this]()
		{
			TArray<FLayeredLayoutNode> Nodes = { LayeredLayoutTest::Free(), LayeredLayoutTest::Free(), LayeredLayoutTest::Free(), LayeredLayoutTest::Free() };
			TArray<TPair<int32, int32>> Edges = { {0, 1}, {1, 3}, {2, 3} };
			TArray<FIntPoint> First;
			TArray<FIntPoint> Second;
			RunLayeredLayout(Nodes, Edges, First);
			RunLayeredLayout(Nodes, Edges, Second);
			TestTrue(TEXT("identical runs"), First == Second);
		});
	});

	Describe(TEXT("steering and sizes"), [this]()
	{
		It(TEXT("default-valued typed edges reproduce the plain-pair geometry"), [this]()
		{
			// Default typed edges must match the plain edge overload.
			TArray<FLayeredLayoutNode> Nodes = { LayeredLayoutTest::Free(), LayeredLayoutTest::Free(), LayeredLayoutTest::Free() };
			TArray<TPair<int32, int32>> Pairs = { {0, 2}, {1, 2} };
			TArray<FLayeredLayoutEdge> Typed;
			for (const TPair<int32, int32>& Pair : Pairs)
			{
				FLayeredLayoutEdge& Edge = Typed.AddDefaulted_GetRef();
				Edge.Src = Pair.Key;
				Edge.Dst = Pair.Value;
			}
			TArray<FIntPoint> FromPairs;
			TArray<FIntPoint> FromTyped;
			RunLayeredLayout(Nodes, Pairs, FromPairs);
			RunLayeredLayout(Nodes, Typed, FromTyped);
			TestTrue(TEXT("identical geometry"), FromPairs == FromTyped);
		});

		It(TEXT("a heavy exec edge holds the chain's row against a data edge's pull"), [this]()
		{
			/** Heavy exec edges keep the statement chain straight while the shared data feeder
			 * relocates beside its first consumer. */
			TArray<FLayeredLayoutNode> Nodes = { LayeredLayoutTest::Free(), LayeredLayoutTest::Free(), LayeredLayoutTest::Free(), LayeredLayoutTest::Free(), LayeredLayoutTest::Free() };
			TArray<FLayeredLayoutEdge> Edges;
			{
				FLayeredLayoutEdge& ExecA = Edges.AddDefaulted_GetRef();
				ExecA.Src = 0;
				ExecA.Dst = 1;
				ExecA.RowWeight = 100;
				FLayeredLayoutEdge& ExecB = Edges.AddDefaulted_GetRef();
				ExecB.Src = 1;
				ExecB.Dst = 2;
				ExecB.RowWeight = 100;
				FLayeredLayoutEdge& ExecC = Edges.AddDefaulted_GetRef();
				ExecC.Src = 2;
				ExecC.Dst = 3;
				ExecC.RowWeight = 100;
				FLayeredLayoutEdge& DataA = Edges.AddDefaulted_GetRef();
				DataA.Src = 4;
				DataA.Dst = 2;
				FLayeredLayoutEdge& DataB = Edges.AddDefaulted_GetRef();
				DataB.Src = 4;
				DataB.Dst = 3;
			}
			TArray<FIntPoint> Out;
			RunLayeredLayout(Nodes, Edges, Out);
			ExpectPos(TEXT("entry absorbed beside its statement"), Out[0], FIntPoint(0, 0));
			ExpectPos(TEXT("first statement on the entry row"), Out[1], FIntPoint(LayeredLayout::ColumnStride, 0));
			ExpectPos(TEXT("shared feeder pulled beside the spine"), Out[4], FIntPoint(LayeredLayout::ColumnStride, LayeredLayout::RowStride));
			ExpectPos(TEXT("second statement holds the exec row"), Out[2], FIntPoint(2 * LayeredLayout::ColumnStride, 2));
			ExpectPos(TEXT("third statement holds the exec row"), Out[3], FIntPoint(3 * LayeredLayout::ColumnStride, 4));
		});

		It(TEXT("pin anchor offsets align pins instead of node origins"), [this]()
		{
			// Anchor offsets align connected pins rather than node origins.
			TArray<FLayeredLayoutNode> Nodes = { LayeredLayoutTest::Free(), LayeredLayoutTest::Free(), LayeredLayoutTest::Free() };
			TArray<FLayeredLayoutEdge> Edges;
			{
				FLayeredLayoutEdge& First = Edges.AddDefaulted_GetRef();
				First.Src = 0;
				First.Dst = 1;
				First.SrcAnchorOffsetY = 76;
				First.DstAnchorOffsetY = 62;
				FLayeredLayoutEdge& Second = Edges.AddDefaulted_GetRef();
				Second.Src = 0;
				Second.Dst = 2;
				Second.SrcAnchorOffsetY = 300;
			}
			TArray<FIntPoint> Out;
			RunLayeredLayout(Nodes, Edges, Out);
			ExpectPos(TEXT("consumer 1 aligns the pins"), Out[1], FIntPoint(LayeredLayout::ColumnStride, 14));
			ExpectPos(TEXT("consumer 2 follows its source anchor"), Out[2], FIntPoint(LayeredLayout::ColumnStride, 300));
		});

		It(TEXT("columns adopt their widest member's width, wide and narrow"), [this]()
		{
			// Column positions use the widest cell in each column, not a fixed stride.
			TArray<FLayeredLayoutNode> Nodes = { LayeredLayoutTest::Free(), LayeredLayoutTest::Free(), LayeredLayoutTest::Free(), LayeredLayoutTest::Free(), LayeredLayoutTest::Free() };
			Nodes[0].Size = FIntPoint(500, 200);
			Nodes[2].Size = FIntPoint(100, 200);
			TArray<TPair<int32, int32>> Edges = { {0, 1}, {1, 2}, {2, 3}, {4, 0} };
			TArray<FIntPoint> Out;
			RunLayeredLayout(Nodes, Edges, Out);
			ExpectPos(TEXT("wide head"), Out[0], FIntPoint(0, 0));
			ExpectPos(TEXT("feeder tucked in the wide column"), Out[4], FIntPoint(0, LayeredLayout::RowStride));
			ExpectPos(TEXT("after the wide column"), Out[1], FIntPoint(600, 0));
			ExpectPos(TEXT("after a default column"), Out[2], FIntPoint(950, 0));
			ExpectPos(TEXT("after the narrow column"), Out[3], FIntPoint(1150, 0));
		});

		It(TEXT("obstacle bodies gate on true X overlap, gap zones included"), [this]()
		{
			// Pinned obstacles gate only columns whose body ranges overlap in X.
			{
				TArray<FLayeredLayoutNode> Nodes = { LayeredLayoutTest::Pinned(300, 0), LayeredLayoutTest::Free(0, false, /*bLonely*/ true) };
				TArray<TPair<int32, int32>> Edges;
				TArray<FIntPoint> Out;
				RunLayeredLayout(Nodes, Edges, Out);
				ExpectPos(TEXT("gap-zone pin does not gate column 0"), Out[1], FIntPoint(0, 0));
			}
			{
				TArray<FLayeredLayoutNode> Nodes = { LayeredLayoutTest::Pinned(200, 0), LayeredLayoutTest::Free(0, false, /*bLonely*/ true) };
				TArray<TPair<int32, int32>> Edges;
				TArray<FIntPoint> Out;
				RunLayeredLayout(Nodes, Edges, Out);
				ExpectPos(TEXT("overlapping pin gates column 0"), Out[1], FIntPoint(0, LayeredLayout::RowStride));
			}
		});

		It(TEXT("an absorbed feeder rides with its displaced consumer"), [this]()
		{
			// An absorbed feeder and consumer move below obstacles as one rigid unit.
			TArray<FLayeredLayoutNode> Nodes = { LayeredLayoutTest::Free(), LayeredLayoutTest::Free(), LayeredLayoutTest::Pinned(0, 0), LayeredLayoutTest::Pinned(0, 250) };
			TArray<TPair<int32, int32>> Edges = { {0, 1} };
			TArray<FIntPoint> Out;
			RunLayeredLayout(Nodes, Edges, Out);
			ExpectPos(TEXT("consumer displaced below the pins"), Out[1], FIntPoint(0, 500));
			ExpectPos(TEXT("feeder tucked beneath it"), Out[0], FIntPoint(0, 750));
		});

		It(TEXT("refuses a re-seat farther than the displacement cap"), [this]()
		{
			// Relaxation refuses a move when every clear position exceeds its distance cap.
			TArray<FLayeredLayoutNode> Nodes = { LayeredLayoutTest::Free(), LayeredLayoutTest::Pinned(350, 1000),
				LayeredLayoutTest::Pinned(0, 400), LayeredLayoutTest::Pinned(0, 650), LayeredLayoutTest::Pinned(0, 900), LayeredLayoutTest::Pinned(0, 1150),
				LayeredLayoutTest::Pinned(0, 1400), LayeredLayoutTest::Pinned(0, 1650), LayeredLayoutTest::Pinned(0, 1900) };
			TArray<TPair<int32, int32>> Edges = { {0, 1} };
			TArray<FIntPoint> Out;
			RunLayeredLayout(Nodes, Edges, Out);
			ExpectPos(TEXT("pinned consumer echoes"), Out[1], FIntPoint(350, 1000));
			ExpectPos(TEXT("feeder stays in its stack"), Out[0], FIntPoint(0, 0));
		});

		It(TEXT("a walled-out single-consumer feeder is absorbed and travels WITH its consumer"), [this]()
		{
			// A tucked pair clears a full pin wall as one unit without crossing wires.
			TArray<FLayeredLayoutNode> Nodes = { LayeredLayoutTest::Free(), LayeredLayoutTest::Free(),
				LayeredLayoutTest::Pinned(350, 0), LayeredLayoutTest::Pinned(350, 250), LayeredLayoutTest::Pinned(350, 500), LayeredLayoutTest::Pinned(350, 750),
				LayeredLayoutTest::Pinned(0, 400), LayeredLayoutTest::Pinned(0, 650), LayeredLayoutTest::Pinned(0, 900), LayeredLayoutTest::Pinned(0, 1150), LayeredLayoutTest::Pinned(0, 1400) };
			TArray<TPair<int32, int32>> Edges = { {0, 1} };
			TArray<FIntPoint> Out;
			RunLayeredLayout(Nodes, Edges, Out);
			ExpectPos(TEXT("consumer below the wall"), Out[1], FIntPoint(0, 1650));
			ExpectPos(TEXT("feeder tucked beneath it"), Out[0], FIntPoint(0, 1900));
		});

		It(TEXT("compaction slides a consumer left past a companion outside its rows"), [this]()
		{
			/** Compaction may cross an unrelated cycle member's column when their rows do not overlap.
			 * Pins use separate clusters so they remain obstacles rather than box members. */
			TArray<FLayeredLayoutNode> Nodes = { LayeredLayoutTest::Free(0, /*bBoxed*/ true), LayeredLayoutTest::Free(1, /*bBoxed*/ true),
				LayeredLayoutTest::Free(2), LayeredLayoutTest::Pinned(350, 300, /*Cluster*/ 3), LayeredLayoutTest::Pinned(350, -400, /*Cluster*/ 4),
				LayeredLayoutTest::Pinned(1050, -700, /*Cluster*/ 5) };
			TArray<TPair<int32, int32>> Edges = { {0, 1}, {1, 0}, {0, 2}, {0, 5} };
			TArray<FIntPoint> Out;
			RunLayeredLayout(Nodes, Edges, Out);
			// Box cells include their side inflation when columns are spaced.
			ExpectPos(TEXT("x below the pin gating its column"), Out[0], FIntPoint(50, 700));
			ExpectPos(TEXT("y swept below the x -> z lane"), Out[1], FIntPoint(500, 1100));
			ExpectPos(TEXT("z slides left beside x"), Out[2], FIntPoint(500, 700));
		});

		It(TEXT("compaction never slides a unit left of its producer"), [this]()
		{
			// Relaxation moves a consumer to the nearest clear row without crossing its producer.
			TArray<FLayeredLayoutNode> Nodes = { LayeredLayoutTest::Free(), LayeredLayoutTest::Free(), LayeredLayoutTest::Free(),
				LayeredLayoutTest::Pinned(350, 0), LayeredLayoutTest::Pinned(350, 250) };
			TArray<TPair<int32, int32>> Edges = { {0, 1}, {0, 2} };
			TArray<FIntPoint> Out;
			RunLayeredLayout(Nodes, Edges, Out);
			ExpectPos(TEXT("consumer 1 stays right of its producer"), Out[1], FIntPoint(LayeredLayout::ColumnStride, 500));
			ExpectPos(TEXT("consumer 2 hops above the wall, still in its column"), Out[2], FIntPoint(LayeredLayout::ColumnStride, -250));
			ExpectPos(TEXT("feeder holds its seat"), Out[0], FIntPoint(0, 0));
		});

		It(TEXT("a bypass edge reserves its lane; the chain under it drops a row"), [this]()
		{
			// A long bypass edge reserves a lane and pushes the intermediate chain below it.
			TArray<FLayeredLayoutNode> Nodes = { LayeredLayoutTest::Free(), LayeredLayoutTest::Free(), LayeredLayoutTest::Free(), LayeredLayoutTest::Free() };
			TArray<TPair<int32, int32>> Edges = { {0, 1}, {0, 2}, {2, 3}, {3, 1} };
			TArray<FIntPoint> Out;
			RunLayeredLayout(Nodes, Edges, Out);
			ExpectPos(TEXT("a"), Out[0], FIntPoint(0, 0));
			ExpectPos(TEXT("b on a's row, the wire's lane clear"), Out[1], FIntPoint(3 * LayeredLayout::ColumnStride, 0));
			ExpectPos(TEXT("c drops below the lane"), Out[2], FIntPoint(LayeredLayout::ColumnStride, LayeredLayout::RowStride));
			ExpectPos(TEXT("d drops below the lane"), Out[3], FIntPoint(2 * LayeredLayout::ColumnStride, LayeredLayout::RowStride));
		});

		It(TEXT("tucks a dedicated feeder beneath its consumer INSIDE a box"), [this]()
		{
			// Recursive box layout applies the same feeder absorption as the outer layout.
			TArray<FLayeredLayoutNode> Nodes = {
				LayeredLayoutTest::Free(0, /*bBoxed*/ true), LayeredLayoutTest::Free(0, /*bBoxed*/ true), LayeredLayoutTest::Free(0, /*bBoxed*/ true) };
			TArray<TPair<int32, int32>> Edges = { {0, 1}, {1, 2} };
			TArray<FIntPoint> Out;
			RunLayeredLayout(Nodes, Edges, Out);
			// Members are inset by the box's side inflation.
			ExpectPos(TEXT("b heads the box"), Out[1], FIntPoint(50, 0));
			ExpectPos(TEXT("a tucked beneath b inside the box"), Out[0], FIntPoint(50, LayeredLayout::RowStride));
			ExpectPos(TEXT("c on the box's second column"), Out[2], FIntPoint(50 + LayeredLayout::ColumnStride, 0));
		});

		It(TEXT("aligns consumer rows to their sources INSIDE a box"), [this]()
		{
			// Recursive relaxation aligns x and y with their respective sources despite document order.
			TArray<FLayeredLayoutNode> Nodes = {
				LayeredLayoutTest::Free(0, /*bBoxed*/ true), LayeredLayoutTest::Free(0, /*bBoxed*/ true), LayeredLayoutTest::Free(0, /*bBoxed*/ true),
				LayeredLayoutTest::Free(0, /*bBoxed*/ true), LayeredLayoutTest::Free(0, /*bBoxed*/ true) };
			// z=0, a=1, b=2, x=3, y=4.
			TArray<TPair<int32, int32>> Edges = { {0, 1}, {0, 2}, {2, 3}, {1, 4} };
			TArray<FIntPoint> Out;
			RunLayeredLayout(Nodes, Edges, Out);
			// Members are inset by the box's side inflation.
			ExpectPos(TEXT("z at the box origin"), Out[0], FIntPoint(50, 0));
			ExpectPos(TEXT("a on z's row"), Out[1], FIntPoint(50 + LayeredLayout::ColumnStride, 0));
			ExpectPos(TEXT("b a row below"), Out[2], FIntPoint(50 + LayeredLayout::ColumnStride, LayeredLayout::RowStride));
			ExpectPos(TEXT("y on a's row despite authoring after x"), Out[4], FIntPoint(50 + 2 * LayeredLayout::ColumnStride, 0));
			ExpectPos(TEXT("x on b's row"), Out[3], FIntPoint(50 + 2 * LayeredLayout::ColumnStride, LayeredLayout::RowStride));
		});

		It(TEXT("pulls a source-less cell right across a fat column to hug its consumers"), [this]()
		{
			// Slack relocation moves a shared feeder across unused space in a wide column.
			TArray<FLayeredLayoutNode> Nodes = { LayeredLayoutTest::Free(), LayeredLayoutTest::Free(), LayeredLayoutTest::Free(), LayeredLayoutTest::Free() };
			Nodes[0].Size = FIntPoint(600, 200);
			// Node 0 remains independent; feeder 1 serves both consumers.
			TArray<TPair<int32, int32>> Edges = { {0, 2}, {0, 3}, {1, 2}, {1, 3} };
			TArray<FIntPoint> Out;
			RunLayeredLayout(Nodes, Edges, Out);
			ExpectPos(TEXT("wide source at the fat column's origin"), Out[0], FIntPoint(0, 0));
			ExpectPos(TEXT("feeder pulled right across the fat column"), Out[1], FIntPoint(350, 250));
			ExpectPos(TEXT("consumer 1 after the fat column"), Out[2], FIntPoint(700, 125));
			ExpectPos(TEXT("consumer 2 stacks below"), Out[3], FIntPoint(700, 375));
		});

		It(TEXT("a tall node claims its own height of clearance in the stack"), [this]()
		{
			// Tall nodes advance the next row by their height plus VerticalGap.
			TArray<FLayeredLayoutNode> Nodes = { LayeredLayoutTest::Free(0, false, /*bLonely*/ true), LayeredLayoutTest::Free(0, false, /*bLonely*/ true) };
			Nodes[0].Size = FIntPoint(250, 400);
			TArray<TPair<int32, int32>> Edges;
			TArray<FIntPoint> Out;
			RunLayeredLayout(Nodes, Edges, Out);
			ExpectPos(TEXT("tall node first"), Out[0], FIntPoint(0, 0));
			ExpectPos(TEXT("neighbor clears its height"), Out[1], FIntPoint(0, 400 + LayeredLayout::VerticalGap));
		});
	});

	Describe(TEXT("layout kit"), [this]()
	{
		It(TEXT("estimates node sizes from text-derivable facts"), [this]()
		{
			// Size estimation combines title width and pin counts within its clamps.
			ExpectPos(TEXT("title-dominated"),
				LayeredLayout::EstimateNodeSize(TEXT("Print String"), 3, 2, 8, 11), FIntPoint(203, 132));
			ExpectPos(TEXT("min clamps"),
				LayeredLayout::EstimateNodeSize(TEXT("Ab"), 0, 0, 0, 0), FIntPoint(140, 80));
			ExpectPos(TEXT("max width clamp"),
				LayeredLayout::EstimateNodeSize(FString::ChrN(200, TEXT('x')), 1, 1, 0, 0), FIntPoint(600, 80));
			// Multi-line titles measure their longest line for either newline spelling.
			ExpectPos(TEXT("multi-line title"),
				LayeredLayout::EstimateNodeSize(TEXT("Attribute Maths Op\r\nAdd"), 2, 1, 3, 3), FIntPoint(214, 104));
			TestEqual(TEXT("pin row offsets"), LayeredLayout::EstimatedPinRowOffset(0), 62);
			TestEqual(TEXT("third pin row"), LayeredLayout::EstimatedPinRowOffset(2), 118);
		});

		It(TEXT("places created nodes by the incremental rule"), [this]()
		{
			// An anchored node starts one clearance beyond the deepest upstream body.
			TArray<FIntPoint> Occupied = { FIntPoint(0, 0), FIntPoint(700, 125) };
			ExpectPos(TEXT("beside the anchor"),
				LayeredLayout::PlaceCreatedNode(FIntPoint(700, 125), LayeredLayout::NodeWidth, Occupied),
				FIntPoint(700 + LayeredLayout::ColumnStride, 125));
			// Wide anchors use their actual body width.
			ExpectPos(TEXT("clear of a wide anchor's body"),
				LayeredLayout::PlaceCreatedNode(FIntPoint(700, 125), 600, Occupied),
				FIntPoint(700 + 600 + LayeredLayout::HorizontalGap, 125));
			// Row collisions advance by whole rows.
			Occupied.Add(FIntPoint(700 + LayeredLayout::ColumnStride, 100));
			ExpectPos(TEXT("steps past an occupied row"),
				LayeredLayout::PlaceCreatedNode(FIntPoint(700, 125), LayeredLayout::NodeWidth, Occupied),
				FIntPoint(700 + LayeredLayout::ColumnStride, 125 + LayeredLayout::RowStride));
			// Unanchored nodes start a fresh band at X=0.
			ExpectPos(TEXT("fresh band"),
				LayeredLayout::PlaceCreatedNode(TOptional<FIntPoint>(), LayeredLayout::NodeWidth, TArray<FIntPoint>{ FIntPoint(350, 400) }),
				FIntPoint(0, 400 + LayeredLayout::BandGap));
			ExpectPos(TEXT("empty graph still bands down"),
				LayeredLayout::PlaceCreatedNode(TOptional<FIntPoint>(), LayeredLayout::NodeWidth, TArray<FIntPoint>()),
				FIntPoint(0, LayeredLayout::BandGap));
		});
	});

	Describe(TEXT("LibraryAdapter"), [this]()
	{
		It(TEXT("the script-facing library reproduces the core chain and clamps negative clusters"), [this]()
		{
			TArray<FGraphDslLayoutNode> Nodes;
			Nodes.AddDefaulted(3);
			Nodes[0].Cluster = -3; // The adapter clamps this to cluster 0.
			TArray<FGraphDslLayoutEdge> Edges;
			Edges.AddDefaulted(2);
			Edges[0].Source = 0;
			Edges[0].Dest = 1;
			Edges[1].Source = 1;
			Edges[1].Dest = 2;
			const TArray<FIntPoint> Out = UGraphDslLayoutLibrary::RunLayeredLayout(Nodes, Edges);
			if (TestEqual(TEXT("one position per node"), Out.Num(), 3))
			{
				ExpectPos(TEXT("b heads the chain"), Out[1], FIntPoint(0, 0));
				ExpectPos(TEXT("a tucked beneath b"), Out[0], FIntPoint(0, LayeredLayout::RowStride));
				ExpectPos(TEXT("c one stride right"), Out[2], FIntPoint(LayeredLayout::ColumnStride, 0));
			}
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
