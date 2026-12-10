// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Vendored copy of GraphDslLayeredLayoutPropertyTest.cpp from the GraphDsl plugin.
// Renamed to avoid symbol and reflection collisions when both
// copies link into one editor. Expected to be dropped for the original once
// that lands, so upstream differences are tracked deliberately.
//
// To change this file: wrap the edit in "// BEGIN DIV-<short-tag>" /
// "// END DIV-<short-tag>", say why on the BEGIN line, and check in. That is
// the whole obligation -- the divergence index is maintained outside the depot
// and can be caught up afterwards. An edit NOT inside such a block is what
// costs us the ability to re-sync, because it becomes indistinguishable from
// upstream's own code.
/** Seeded property tests for determinism, pinned positions, non-overlap, flow direction,
 * comment-box containment, and bounded coordinates. Failures include the reproducible seed.
 * Checks exclude geometry controlled by multiple independent pins, where authored positions
 * can conflict with automatic placement guarantees. */

#include "Math/RandomStream.h"
#include "Misc/AutomationTest.h"
#include "LayeredGraphLayout.h"
#include "Tests/LayeredGraphLayoutTestFlags.h"

#if WITH_DEV_AUTOMATION_TESTS

// Unity builds concatenate files; scoping keeps these using-directives out of later files.
namespace LayeredGraphLayoutPropertyTestScope
{

using namespace UE::EditorToolset;

namespace
{
	struct FCase
	{
		TArray<FLayeredLayoutNode> Nodes;
		TArray<FLayeredLayoutEdge> Edges;
		TArray<int32> ClusterParents;
	};

	// Half-open node body rectangle with a top-left origin.
	struct FBody
	{
		int32 MinX, MinY, MaxX, MaxY;
		FBody(const FIntPoint& Pos, const FIntPoint& Size)
			: MinX(Pos.X), MinY(Pos.Y), MaxX(Pos.X + Size.X), MaxY(Pos.Y + Size.Y)
		{
		}
		bool Overlaps(const FBody& Other) const
		{
			return MinX < Other.MaxX && Other.MinX < MaxX && MinY < Other.MaxY && Other.MinY < MaxY;
		}
	};

	int32 RootCluster(const FCase& Case, int32 Cluster)
	{
		// Bound the walk so malformed parent cycles cannot hang the test.
		for (int32 Hops = 0; Hops < Case.ClusterParents.Num() + 1; ++Hops)
		{
			const int32 Parent = Case.ClusterParents.IsValidIndex(Cluster)
				? Case.ClusterParents[Cluster] : INDEX_NONE;
			if (Parent == INDEX_NONE)
			{
				return Cluster;
			}
			Cluster = Parent;
		}
		return Cluster;
	}

	// Boxed nodes use their root cluster; unboxed nodes use a disjoint per-node ID range.
	int32 CellOf(const FCase& Case, int32 NodeIndex)
	{
		const FLayeredLayoutNode& Node = Case.Nodes[NodeIndex];
		if (Node.bBoxedCluster)
		{
			return RootCluster(Case, Node.Cluster);
		}
		return Case.ClusterParents.Num() + NodeIndex;
	}

	// Members of each boxed cluster and all of its descendants.
	TMap<int32, TArray<int32>> BoxClosures(const FCase& Case)
	{
		TMap<int32, TArray<int32>> Out;
		for (int32 NodeIndex = 0; NodeIndex < Case.Nodes.Num(); ++NodeIndex)
		{
			const FLayeredLayoutNode& Node = Case.Nodes[NodeIndex];
			if (!Node.bBoxedCluster)
			{
				continue;
			}
			// Bound the walk so malformed parent cycles cannot hang the test.
			int32 Cluster = Node.Cluster;
			for (int32 Hops = 0; Cluster != INDEX_NONE && Hops < Case.ClusterParents.Num() + 1; ++Hops)
			{
				Out.FindOrAdd(Cluster).Add(NodeIndex);
				Cluster = Case.ClusterParents.IsValidIndex(Cluster) ? Case.ClusterParents[Cluster] : INDEX_NONE;
			}
		}
		return Out;
	}

	// A pin freezes its root box subtree because the entire box moves as one unit.
	TArray<bool> FrozenNodes(const FCase& Case, const TMap<int32, TArray<int32>>& Closures)
	{
		TArray<bool> Frozen;
		Frozen.Init(false, Case.Nodes.Num());
		for (int32 NodeIndex = 0; NodeIndex < Case.Nodes.Num(); ++NodeIndex)
		{
			Frozen[NodeIndex] = Case.Nodes[NodeIndex].bPinned;
		}
		for (const TPair<int32, TArray<int32>>& Closure : Closures)
		{
			// Only the outermost box is translated by its anchor.
			if (RootCluster(Case, Closure.Key) != Closure.Key)
			{
				continue;
			}
			bool bAnyPin = false;
			for (const int32 Member : Closure.Value)
			{
				bAnyPin |= Case.Nodes[Member].bPinned;
			}
			if (bAnyPin)
			{
				for (const int32 Member : Closure.Value)
				{
					Frozen[Member] = true;
				}
			}
		}
		return Frozen;
	}

	/** Strongly connected components of the unfrozen cross-cell edge graph. Cyclic edges are
	 * excluded from directional checks because their cells intentionally sit side by side. */
	TMap<int32, int32> CellSccIds(const FCase& Case, const TArray<bool>& Frozen)
	{
		TSet<int32> CellSet;
		TMap<int32, TArray<int32>> Succ;
		for (int32 NodeIndex = 0; NodeIndex < Case.Nodes.Num(); ++NodeIndex)
		{
			CellSet.Add(CellOf(Case, NodeIndex));
		}
		for (const FLayeredLayoutEdge& Edge : Case.Edges)
		{
			if (Frozen[Edge.Src] || Frozen[Edge.Dst])
			{
				continue;
			}
			const int32 SrcCell = CellOf(Case, Edge.Src);
			const int32 DstCell = CellOf(Case, Edge.Dst);
			if (SrcCell != DstCell)
			{
				Succ.FindOrAdd(SrcCell).AddUnique(DstCell);
			}
		}
		TMap<int32, int32> Component;
		TMap<int32, int32> Index;
		TMap<int32, int32> LowLink;
		TArray<int32> Stack;
		TSet<int32> OnStack;
		int32 NextIndex = 0;
		int32 NextComponent = 0;
		struct FFrame
		{
			int32 Cell;
			int32 NextSucc;
		};
		for (const int32 Seed : CellSet)
		{
			if (Index.Contains(Seed))
			{
				continue;
			}
			TArray<FFrame> Frames;
			Frames.Push({Seed, 0});
			Index.Add(Seed, NextIndex);
			LowLink.Add(Seed, NextIndex);
			++NextIndex;
			Stack.Push(Seed);
			OnStack.Add(Seed);
			while (Frames.Num() > 0)
			{
				FFrame& Frame = Frames.Last();
				const TArray<int32>* Successors = Succ.Find(Frame.Cell);
				if (Successors && Frame.NextSucc < Successors->Num())
				{
					const int32 Next = (*Successors)[Frame.NextSucc++];
					if (!Index.Contains(Next))
					{
						Frames.Push({Next, 0});
						Index.Add(Next, NextIndex);
						LowLink.Add(Next, NextIndex);
						++NextIndex;
						Stack.Push(Next);
						OnStack.Add(Next);
					}
					else if (OnStack.Contains(Next))
					{
						LowLink[Frame.Cell] = FMath::Min(LowLink[Frame.Cell], Index[Next]);
					}
					continue;
				}
				const int32 Cell = Frame.Cell;
				Frames.Pop();
				if (Frames.Num() > 0)
				{
					LowLink[Frames.Last().Cell] = FMath::Min(LowLink[Frames.Last().Cell], LowLink[Cell]);
				}
				if (LowLink[Cell] == Index[Cell])
				{
					int32 Popped;
					do
					{
						Popped = Stack.Pop();
						OnStack.Remove(Popped);
						Component.Add(Popped, NextComponent);
					}
					while (Popped != Cell);
					++NextComponent;
				}
			}
		}
		return Component;
	}

	FString DescribeCase(const FCase& Case)
	{
		FString Out;
		for (int32 NodeIndex = 0; NodeIndex < Case.Nodes.Num(); ++NodeIndex)
		{
			const FLayeredLayoutNode& Node = Case.Nodes[NodeIndex];
			Out += FString::Printf(TEXT("  n%d: cl=%d%s%s%s %dx%d%s\n"), NodeIndex, Node.Cluster,
				Node.bBoxedCluster ? TEXT(" box") : TEXT(""),
				Node.bLonely ? TEXT(" lonely") : TEXT(""),
				Node.bPinned ? *FString::Printf(TEXT(" pin(%d,%d)"), Node.Position.X, Node.Position.Y) : TEXT(""),
				Node.Size.X, Node.Size.Y, TEXT(""));
		}
		for (const FLayeredLayoutEdge& Edge : Case.Edges)
		{
			Out += FString::Printf(TEXT("  e %d->%d w=%d a=(%d,%d)\n"), Edge.Src, Edge.Dst,
				Edge.RowWeight, Edge.SrcAnchorOffsetY, Edge.DstAnchorOffsetY);
		}
		for (int32 Cluster = 0; Cluster < Case.ClusterParents.Num(); ++Cluster)
		{
			if (Case.ClusterParents[Cluster] != INDEX_NONE)
			{
				Out += FString::Printf(TEXT("  parent cl%d -> cl%d\n"), Cluster, Case.ClusterParents[Cluster]);
			}
		}
		return Out;
	}

	// Returns every invariant violation so the checker itself can be tested with bad output.
	TArray<FString> CheckInvariants(const FCase& Case, const TArray<FIntPoint>& Positions)
	{
		TArray<FString> Violations;
		const int32 NodeCount = Case.Nodes.Num();
		if (Positions.Num() != NodeCount)
		{
			Violations.Add(FString::Printf(TEXT("output size %d != node count %d"), Positions.Num(), NodeCount));
			return Violations;
		}
		const TMap<int32, TArray<int32>> Closures = BoxClosures(Case);
		const TArray<bool> Frozen = FrozenNodes(Case, Closures);

		// Pinned positions must be preserved exactly.
		for (int32 NodeIndex = 0; NodeIndex < NodeCount; ++NodeIndex)
		{
			if (Case.Nodes[NodeIndex].bPinned && Positions[NodeIndex] != Case.Nodes[NodeIndex].Position)
			{
				Violations.Add(FString::Printf(TEXT("pinned n%d moved to (%d,%d)"), NodeIndex,
					Positions[NodeIndex].X, Positions[NodeIndex].Y));
			}
		}

		// Authored geometry may overlap only when both nodes are frozen.
		for (int32 A = 0; A < NodeCount; ++A)
		{
			const FBody BodyA(Positions[A], Case.Nodes[A].Size);
			for (int32 B = A + 1; B < NodeCount; ++B)
			{
				if (Frozen[A] && Frozen[B])
				{
					continue;
				}
				if (BodyA.Overlaps(FBody(Positions[B], Case.Nodes[B].Size)))
				{
					Violations.Add(FString::Printf(TEXT("bodies overlap: n%d at (%d,%d) and n%d at (%d,%d)"),
						A, Positions[A].X, Positions[A].Y, B, Positions[B].X, Positions[B].Y));
				}
			}
		}

		// Acyclic cross-cell edges flow rightward; absorbed feeders may share a column.
		const TMap<int32, int32> Scc = CellSccIds(Case, Frozen);
		for (const FLayeredLayoutEdge& Edge : Case.Edges)
		{
			if (Edge.Src == Edge.Dst || Frozen[Edge.Src] || Frozen[Edge.Dst])
			{
				continue;
			}
			const int32 SrcCell = CellOf(Case, Edge.Src);
			const int32 DstCell = CellOf(Case, Edge.Dst);
			if (SrcCell == DstCell || Scc[SrcCell] == Scc[DstCell])
			{
				continue;
			}
			if (Positions[Edge.Src].X > Positions[Edge.Dst].X)
			{
				Violations.Add(FString::Printf(TEXT("flow reversed: edge %d->%d has Src.X %d > Dst.X %d"),
					Edge.Src, Edge.Dst, Positions[Edge.Src].X, Positions[Edge.Dst].X));
			}
		}

		/** A foreign node origin inside the inflated member bounds would join the box on read-back.
		 * Independently pinned boxes are excluded because authored geometry controls their bounds. */
		struct FBoxRect
		{
			int32 Cluster;
			FBody Rect;
			int32 PinCount;
			// Pins in the root box subtree.
			int32 RootPinCount;
		};
		TArray<FBoxRect> Boxes;
		for (const TPair<int32, TArray<int32>>& Closure : Closures)
		{
			int32 MinX = MAX_int32, MinY = MAX_int32, MaxX = MIN_int32, MaxY = MIN_int32;
			int32 PinCount = 0;
			for (const int32 Member : Closure.Value)
			{
				const FBody Body(Positions[Member], Case.Nodes[Member].Size);
				MinX = FMath::Min(MinX, Body.MinX);
				MinY = FMath::Min(MinY, Body.MinY);
				MaxX = FMath::Max(MaxX, Body.MaxX);
				MaxY = FMath::Max(MaxY, Body.MaxY);
				PinCount += Case.Nodes[Member].bPinned ? 1 : 0;
			}
			FBody Rect(FIntPoint(MinX - LayeredLayout::BoxSideInflation, MinY - LayeredLayout::BoxSideInflation),
				FIntPoint((MaxX - MinX) + 2 * LayeredLayout::BoxSideInflation,
					(MaxY - MinY) + 2 * LayeredLayout::BoxSideInflation));
			Boxes.Add({Closure.Key, Rect, PinCount, 0});
		}
		for (FBoxRect& Box : Boxes)
		{
			const int32 Root = RootCluster(Case, Box.Cluster);
			for (const FBoxRect& Other : Boxes)
			{
				if (Other.Cluster == Root)
				{
					Box.RootPinCount = Other.PinCount;
					break;
				}
			}
		}
		for (const FBoxRect& Box : Boxes)
		{
			if (Box.RootPinCount > 1)
			{
				continue;
			}
			// Anchored boxes cannot avoid other frozen geometry; unpinned boxes can.
			const bool bBoxFrozen = Box.RootPinCount > 0;
			const TArray<int32>& Members = Closures[Box.Cluster];
			for (int32 NodeIndex = 0; NodeIndex < NodeCount; ++NodeIndex)
			{
				if ((bBoxFrozen && Frozen[NodeIndex]) || Members.Contains(NodeIndex))
				{
					continue;
				}
				const FIntPoint& Origin = Positions[NodeIndex];
				if (Origin.X >= Box.Rect.MinX && Origin.X <= Box.Rect.MaxX
					&& Origin.Y >= Box.Rect.MinY && Origin.Y <= Box.Rect.MaxY)
				{
					Violations.Add(FString::Printf(
						TEXT("membership leak: n%d origin (%d,%d) inside box cl%d rect [%d,%d..%d,%d]"),
						NodeIndex, Origin.X, Origin.Y, Box.Cluster,
						Box.Rect.MinX, Box.Rect.MinY, Box.Rect.MaxX, Box.Rect.MaxY));
				}
			}
		}
		for (int32 A = 0; A < Boxes.Num(); ++A)
		{
			for (int32 B = A + 1; B < Boxes.Num(); ++B)
			{
				// Only compare independent root subtrees; nested boxes are arranged recursively.
				const bool bSameRootSubtree =
					RootCluster(Case, Boxes[A].Cluster) == RootCluster(Case, Boxes[B].Cluster);
				const bool bBothAnchored = Boxes[A].RootPinCount > 0 && Boxes[B].RootPinCount > 0;
				if (bSameRootSubtree || bBothAnchored || Boxes[A].RootPinCount > 1 || Boxes[B].RootPinCount > 1)
				{
					continue;
				}
				if (Boxes[A].Rect.Overlaps(Boxes[B].Rect))
				{
					Violations.Add(FString::Printf(TEXT("boxes cl%d and cl%d overlap"),
						Boxes[A].Cluster, Boxes[B].Cluster));
				}
			}
		}

		// Catch runaway coordinates without enforcing tight packing.
		int64 SumW = 0, SumH = 0, MaxPinX = 0, MaxPinY = 0;
		for (int32 NodeIndex = 0; NodeIndex < NodeCount; ++NodeIndex)
		{
			SumW += FMath::Max(Case.Nodes[NodeIndex].Size.X, LayeredLayout::NodeWidth);
			SumH += FMath::Max(Case.Nodes[NodeIndex].Size.Y, LayeredLayout::NodeHeight);
			if (Case.Nodes[NodeIndex].bPinned)
			{
				MaxPinX = FMath::Max(MaxPinX, (int64)FMath::Abs(Case.Nodes[NodeIndex].Position.X));
				MaxPinY = FMath::Max(MaxPinY, (int64)FMath::Abs(Case.Nodes[NodeIndex].Position.Y));
			}
		}
		// BEGIN DIV-bound-cast-order - each cast used to sit outside its addition, so the addition
		// still happened in int32 and only the result widened. Harmless at these node counts, but
		// static analysis (PVS-Studio V1028) reads it as a possible overflow and fails the build.
		const int64 BoundX = MaxPinX + 2 * (SumW + ((int64)NodeCount + 8) * LayeredLayout::ColumnStride) + 10000;
		const int64 BoundY = MaxPinY + 2 * (SumH + ((int64)NodeCount + 8) * LayeredLayout::RowStride)
			+ ((int64)Closures.Num() + 2) * 2 * LayeredLayout::BandGap + 10000;
		// END DIV-bound-cast-order
		for (int32 NodeIndex = 0; NodeIndex < NodeCount; ++NodeIndex)
		{
			if (Case.Nodes[NodeIndex].bPinned)
			{
				continue;
			}
			if (FMath::Abs((int64)Positions[NodeIndex].X) > BoundX
				|| FMath::Abs((int64)Positions[NodeIndex].Y) > BoundY)
			{
				Violations.Add(FString::Printf(TEXT("n%d at (%d,%d) exceeds bounds (|X|<=%lld, |Y|<=%lld)"),
					NodeIndex, Positions[NodeIndex].X, Positions[NodeIndex].Y, BoundX, BoundY));
			}
		}
		return Violations;
	}

	// Generates valid clustered input with bounded sizes and positions.
	FCase GenerateCase(int32 Seed, int32 MinNodes, int32 MaxNodes)
	{
		FRandomStream Rand(Seed);
		FCase Case;
		const int32 NodeCount = Rand.RandRange(MinNodes, MaxNodes);
		int32 NextCluster = 0;
		int32 NodeIndex = 0;
		while (NodeIndex < NodeCount)
		{
			const int32 RunLen = FMath::Min(Rand.RandRange(1, 6), NodeCount - NodeIndex);
			const bool bBoxed = Rand.FRand() < 0.4f;
			const int32 Outer = NextCluster++;
			Case.ClusterParents.Add(INDEX_NONE);
			int32 ChildStart = INDEX_NONE, ChildEnd = INDEX_NONE, Child = INDEX_NONE;
			if (bBoxed && RunLen >= 3 && Rand.FRand() < 0.3f)
			{
				// Leave at least one direct member in the outer box.
				const int32 ChildLen = Rand.RandRange(1, RunLen - 2);
				ChildStart = NodeIndex + Rand.RandRange(1, RunLen - 1 - ChildLen);
				ChildEnd = ChildStart + ChildLen;
				Child = NextCluster++;
				Case.ClusterParents.Add(Outer);
			}
			for (int32 InRun = 0; InRun < RunLen; ++InRun, ++NodeIndex)
			{
				FLayeredLayoutNode Node;
				const bool bInChild = Child != INDEX_NONE && NodeIndex >= ChildStart && NodeIndex < ChildEnd;
				Node.Cluster = bInChild ? Child : Outer;
				Node.bBoxedCluster = bBoxed;
				if (Rand.FRand() < 0.5f)
				{
					Node.Size = FIntPoint(Rand.RandRange(1, 600), Rand.RandRange(1, 400));
				}
				if (Rand.FRand() < 0.15f)
				{
					Node.bPinned = true;
					// Include authored collisions between pins.
					int32 PriorPin = INDEX_NONE;
					if (Rand.FRand() < 0.2f)
					{
						for (int32 Prior = 0; Prior < Case.Nodes.Num(); ++Prior)
						{
							if (Case.Nodes[Prior].bPinned)
							{
								PriorPin = Prior;
							}
						}
					}
					Node.Position = PriorPin != INDEX_NONE
						? Case.Nodes[PriorPin].Position
						: FIntPoint(Rand.RandRange(-20000, 20000), Rand.RandRange(-20000, 20000));
				}
				Case.Nodes.Add(Node);
			}
		}
		const int32 EdgeCount = Rand.RandRange(NodeCount / 2, 2 * NodeCount);
		for (int32 EdgeIndex = 0; EdgeIndex < EdgeCount; ++EdgeIndex)
		{
			FLayeredLayoutEdge Edge;
			Edge.Src = Rand.RandRange(0, NodeCount - 1);
			Edge.Dst = Rand.RandRange(0, NodeCount - 1);
			const int32 WeightPick = Rand.RandRange(0, 4);
			Edge.RowWeight = WeightPick == 0 ? 0 : (WeightPick == 4 ? 100 : 1);
			if (Rand.FRand() < 0.3f)
			{
				Edge.SrcAnchorOffsetY = Rand.RandRange(0, Case.Nodes[Edge.Src].Size.Y);
				Edge.DstAnchorOffsetY = Rand.RandRange(0, Case.Nodes[Edge.Dst].Size.Y);
			}
			Case.Edges.Add(Edge);
		}
		TArray<bool> Wired;
		Wired.Init(false, NodeCount);
		for (const FLayeredLayoutEdge& Edge : Case.Edges)
		{
			Wired[Edge.Src] = true;
			Wired[Edge.Dst] = true;
		}
		for (int32 Index = 0; Index < NodeCount; ++Index)
		{
			if (!Wired[Index] && Rand.FRand() < 0.5f)
			{
				Case.Nodes[Index].bLonely = true;
			}
		}
		return Case;
	}
}

BEGIN_DEFINE_SPEC(FEditorToolsetLayeredLayoutPropertySpec, "AIAssistant.Toolsets.BlueprintToolsets.LayeredLayoutProperties", EditorToolsetLayoutTest::Flags)
	// Runs one seed and stops the caller from reporting a cascade after the first failure.
	bool RunSeed(int32 Seed, int32 MinNodes, int32 MaxNodes)
	{
		const FCase Case = GenerateCase(Seed, MinNodes, MaxNodes);
		TArray<FIntPoint> Positions;
		RunLayeredLayout(Case.Nodes, Case.Edges, &Case.ClusterParents, Positions);
		TArray<FIntPoint> Second;
		RunLayeredLayout(Case.Nodes, Case.Edges, &Case.ClusterParents, Second);
		if (Positions != Second)
		{
			AddError(FString::Printf(TEXT("seed %d: nondeterministic output\n%s"), Seed, *DescribeCase(Case)));
			return false;
		}
		// The nested overload must agree with the flat overload when no parent is present.
		if (!Case.ClusterParents.ContainsByPredicate([](int32 Parent) { return Parent != INDEX_NONE; }))
		{
			TArray<FIntPoint> Flat;
			RunLayeredLayout(Case.Nodes, Case.Edges, Flat);
			if (Positions != Flat)
			{
				AddError(FString::Printf(TEXT("seed %d: nested overload with a flat table diverges from the flat overload\n%s"),
					Seed, *DescribeCase(Case)));
				return false;
			}
		}
		const TArray<FString> Violations = CheckInvariants(Case, Positions);
		if (Violations.Num() > 0)
		{
			FString Detail;
			for (int32 Index = 0; Index < FMath::Min(Violations.Num(), 5); ++Index)
			{
				Detail += TEXT("  ") + Violations[Index] + TEXT("\n");
			}
			AddError(FString::Printf(TEXT("seed %d: %d violation(s)\n%s%s"),
				Seed, Violations.Num(), *Detail, *DescribeCase(Case)));
			return false;
		}
		return true;
	}
END_DEFINE_SPEC(FEditorToolsetLayeredLayoutPropertySpec)

void FEditorToolsetLayeredLayoutPropertySpec::Define()
{

	Describe(TEXT("Invariants"), [this]()
	{
		It(TEXT("checkers detect seeded violations"), [this]()
		{
			// Prove each checker detects a hand-built violation before relying on random cases.
			FCase Case;
			Case.Nodes.SetNum(3);
			Case.Nodes[0].Cluster = 0;
			Case.Nodes[1].Cluster = 1;
			Case.Nodes[2].Cluster = 2;
			Case.Edges.AddDefaulted_GetRef() = {0, 1};
			Case.ClusterParents.Init(INDEX_NONE, 3);

			// Overlap: two default bodies at the same spot.
			TArray<FIntPoint> Bad = { FIntPoint(0, 0), FIntPoint(100, 50), FIntPoint(5000, 0) };
			TArray<FString> Violations = CheckInvariants(Case, Bad);
			TestTrue(TEXT("overlap detected"),
				Violations.ContainsByPredicate([](const FString& V) { return V.Contains(TEXT("bodies overlap")); }));

			// Flow reversal: consumer left of producer.
			Bad = { FIntPoint(1000, 0), FIntPoint(0, 600), FIntPoint(5000, 0) };
			Violations = CheckInvariants(Case, Bad);
			TestTrue(TEXT("reversal detected"),
				Violations.ContainsByPredicate([](const FString& V) { return V.Contains(TEXT("flow reversed")); }));

			/** Membership leak: a foreign origin just inside a box's inflated rect (the
			 * edge-touch class: body contact alone flips containment-derived membership). */
			FCase Boxed;
			Boxed.Nodes.SetNum(3);
			Boxed.Nodes[0].Cluster = 0;
			Boxed.Nodes[0].bBoxedCluster = true;
			Boxed.Nodes[1].Cluster = 0;
			Boxed.Nodes[1].bBoxedCluster = true;
			Boxed.Nodes[2].Cluster = 1;
			Boxed.ClusterParents.Init(INDEX_NONE, 2);
			Bad = { FIntPoint(0, 0), FIntPoint(0, 250), FIntPoint(280, 40) };
			Violations = CheckInvariants(Boxed, Bad);
			TestTrue(TEXT("membership leak detected"),
				Violations.ContainsByPredicate([](const FString& V) { return V.Contains(TEXT("membership leak")); }));

			// Runaway coordinates.
			Bad = { FIntPoint(0, 0), FIntPoint(900000, 0), FIntPoint(5000, 600) };
			Violations = CheckInvariants(Case, Bad);
			TestTrue(TEXT("bound breach detected"),
				Violations.ContainsByPredicate([](const FString& V) { return V.Contains(TEXT("exceeds bounds")); }));

			// Pinned echo.
			Case.Nodes[2].bPinned = true;
			Case.Nodes[2].Position = FIntPoint(7000, 0);
			Bad = { FIntPoint(0, 0), FIntPoint(1000, 0), FIntPoint(5000, 0) };
			Violations = CheckInvariants(Case, Bad);
			TestTrue(TEXT("pin move detected"),
				Violations.ContainsByPredicate([](const FString& V) { return V.Contains(TEXT("pinned n2 moved")); }));
		});

		It(TEXT("accepts the documented example shapes"), [this]()
		{
			// The checker must accept representative chains, boxes, pins, and cycles.
			auto Expect = [this](const TCHAR* What, const FCase& Case)
			{
				TArray<FIntPoint> Positions;
				RunLayeredLayout(Case.Nodes, Case.Edges, &Case.ClusterParents, Positions);
				const TArray<FString> Violations = CheckInvariants(Case, Positions);
				TestTrue(FString::Printf(TEXT("%s clean (first: %s)"), What,
					Violations.Num() > 0 ? *Violations[0] : TEXT("-")), Violations.Num() == 0);
			};

			FCase Chain;
			Chain.Nodes.SetNum(3);
			for (int32 Index = 0; Index < 3; ++Index)
			{
				Chain.Nodes[Index].Cluster = Index;
			}
			Chain.Edges.AddDefaulted_GetRef() = {0, 1};
			Chain.Edges.AddDefaulted_GetRef() = {1, 2};
			Chain.ClusterParents.Init(INDEX_NONE, 3);
			Expect(TEXT("chain"), Chain);

			FCase BoxedRun;
			BoxedRun.Nodes.SetNum(4);
			BoxedRun.Nodes[0].Cluster = 0;
			BoxedRun.Nodes[0].bBoxedCluster = true;
			BoxedRun.Nodes[1].Cluster = 0;
			BoxedRun.Nodes[1].bBoxedCluster = true;
			BoxedRun.Nodes[2].Cluster = 1;
			BoxedRun.Nodes[3].Cluster = 2;
			BoxedRun.Edges.AddDefaulted_GetRef() = {0, 1};
			BoxedRun.Edges.AddDefaulted_GetRef() = {1, 2};
			BoxedRun.Edges.AddDefaulted_GetRef() = {3, 0};
			BoxedRun.ClusterParents.Init(INDEX_NONE, 3);
			Expect(TEXT("boxed run"), BoxedRun);

			FCase PinnedObstacle;
			PinnedObstacle.Nodes.SetNum(3);
			for (int32 Index = 0; Index < 3; ++Index)
			{
				PinnedObstacle.Nodes[Index].Cluster = Index;
			}
			PinnedObstacle.Nodes[2].bPinned = true;
			PinnedObstacle.Nodes[2].Position = FIntPoint(0, 0);
			PinnedObstacle.Edges.AddDefaulted_GetRef() = {0, 1};
			PinnedObstacle.ClusterParents.Init(INDEX_NONE, 3);
			Expect(TEXT("pinned obstacle"), PinnedObstacle);

			FCase BoxCycle;
			BoxCycle.Nodes.SetNum(4);
			BoxCycle.Nodes[0].Cluster = 0;
			BoxCycle.Nodes[0].bBoxedCluster = true;
			BoxCycle.Nodes[1].Cluster = 0;
			BoxCycle.Nodes[1].bBoxedCluster = true;
			BoxCycle.Nodes[2].Cluster = 1;
			BoxCycle.Nodes[2].bBoxedCluster = true;
			BoxCycle.Nodes[3].Cluster = 1;
			BoxCycle.Nodes[3].bBoxedCluster = true;
			BoxCycle.Edges.AddDefaulted_GetRef() = {1, 2};
			BoxCycle.Edges.AddDefaulted_GetRef() = {3, 0};
			BoxCycle.ClusterParents.Init(INDEX_NONE, 2);
			Expect(TEXT("box cycle"), BoxCycle);
		});

		It(TEXT("holds across small random tables"), [this]()
		{
			for (int32 Seed = 1; Seed <= 240; ++Seed)
			{
				if (!RunSeed(Seed, 5, 15))
				{
					return;
				}
			}
		});

		It(TEXT("holds across larger mixed tables"), [this]()
		{
			for (int32 Seed = 1000; Seed < 1050; ++Seed)
			{
				if (!RunSeed(Seed, 16, 40))
				{
					return;
				}
			}
		});
	});
}
} // namespace LayeredGraphLayoutPropertyTestScope

#endif  // WITH_DEV_AUTOMATION_TESTS
