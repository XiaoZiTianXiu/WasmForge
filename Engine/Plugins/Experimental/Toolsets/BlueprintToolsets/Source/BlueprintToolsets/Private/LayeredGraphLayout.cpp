// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Vendored copy of GraphDslLayeredLayout.cpp from the GraphDsl plugin.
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
#include "LayeredGraphLayout.h"

namespace UE::EditorToolset
{
	namespace
	{
		using namespace LayeredLayout;

		// Clearance from member bodies that includes comment-box graphics and title height.
		constexpr int32 BoxMargin = BandGap - NodeHeight;

		int32 MarginFor(bool bBoxed)
		{
			return bBoxed ? BoxMargin : VerticalGap;
		}

		/** A placement cell is one rigid rectangle: a node, a recursively laid-out box, or an
		 * absorbed feeder group. Pinned cells are echoed and treated as fixed obstacles. */
		struct FCell
		{
			int32 W = NodeWidth;
			int32 H = NodeHeight;
			bool bBoxed = false;
			bool bPinned = false;

			// Pinned cells start authored or pin-solved; placement writes the rest.
			FIntPoint Position = FIntPoint::ZeroValue;

			// Smallest original node index, used for deterministic tie-breaking.
			int32 DocIndex = 0;

			// Row-movement scale derived from the tallest member, not the composite extent.
			int32 GapClass = RowStride;

			int32 Slot = 0;
			bool bPlaced = false;
		};

		// Claimed rectangles use the larger clearance; a lane owner may occupy its own lane.
		struct FObstacle
		{
			int32 MinX = 0;
			int32 MaxX = 0;
			int32 Top = 0;
			int32 Bottom = 0;
			int32 Margin = VerticalGap;
			int32 OwnerCell = INDEX_NONE;
			int32 OwnerCell2 = INDEX_NONE;
			bool bLane = false;
		};

		/** A lane reserves the row band of a long, nearly straight wire so intermediate cells avoid it.
		 * Its endpoints are the actual member nodes, not their containing box rectangles. */
		struct FLane
		{
			int32 MinX = 0;
			int32 MaxX = 0;
			int32 Top = 0;    // min endpoint body top
			int32 Bottom = 0; // max endpoint body bottom
			int32 SrcCell = INDEX_NONE;
			int32 DstCell = INDEX_NONE;
		};

		// Shared mutable state for all layout passes.
		struct FCellGraph
		{
			const TArray<FLayeredLayoutNode>& Nodes;
			const TArray<FLayeredLayoutEdge>& Edges; // original node-space edges (lanes read them)

			TArray<FCell> Cells;
			TArray<int32> CellOf;        // node -> cell (every node maps to exactly one cell)
			TArray<FIntPoint> NodeLocal; // node -> offset from its cell's Position

			// Anchor offsets preserve member-pin rows after endpoints collapse into composite cells.
			TArray<FLayeredLayoutEdge> CellEdges;

			// Deduplicated pairs layer cells; raw edges steer rows.
			TArray<TPair<int32, int32>> CrossEdges;
			TArray<TArray<int32>> IncomingByCell;
			TArray<TArray<int32>> ConsumersOf;

			// Spill propagation never follows edges within one strongly connected component.
			TArray<int32> ComponentOf;

			TArray<FObstacle> Obstacles;

			// Columns retain their maximum observed width; shrinking would invalidate placed X positions.
			TMap<int32, int32> ColWidth;
			TArray<int32> ColX;
			bool bColXDirty = true;

			explicit FCellGraph(const TArray<FLayeredLayoutNode>& InNodes,
				const TArray<FLayeredLayoutEdge>& InEdges)
				: Nodes(InNodes)
				, Edges(InEdges)
			{
			}

			int32 NodeW(int32 Index) const { return FMath::Max(1, Nodes[Index].Size.X); }
			int32 NodeH(int32 Index) const { return FMath::Max(1, Nodes[Index].Size.Y); }

			FIntPoint NodeWorld(int32 Index) const
			{
				return Cells[CellOf[Index]].Position + NodeLocal[Index];
			}

			int32 MarginOf(const FCell& Cell) const { return MarginFor(Cell.bBoxed); }

			int32 WidthOfSlot(int32 Slot) const
			{
				const int32* Width = ColWidth.Find(Slot);
				return Width ? *Width : NodeWidth;
			}

			int32 XOf(int32 Slot)
			{
				if (Slot < 0)
				{
					return Slot * ColumnStride; // only obstacles live left of the origin
				}
				if (bColXDirty)
				{
					ColX.Reset();
					bColXDirty = false;
				}
				while (ColX.Num() <= Slot)
				{
					const int32 Prev = ColX.Num() - 1;
					ColX.Add(Prev < 0 ? 0 : ColX[Prev] + WidthOfSlot(Prev) + HorizontalGap);
				}
				return ColX[Slot];
			}

			// Widens the assigned column to this cell; only empty columns use the default width.
			void FoldCellWidth(const FCell& Cell)
			{
				int32& Width = ColWidth.FindOrAdd(Cell.Slot, 0);
				if (Cell.W > Width)
				{
					Width = Cell.W;
					bColXDirty = true;
				}
			}
		};

		void RunLayeredLayoutImpl(const TArray<FLayeredLayoutNode>& Nodes,
			const TArray<FLayeredLayoutEdge>& Edges, const TArray<bool>* ExternallyFed,
			const TArray<int32>* ClusterParents, TArray<FIntPoint>& OutPositions);

		int32 EscapeNearest(const FCellGraph& G, const FCell& Cell, int32 CellIndex,
			int32 Left, int32 Right, int32 Desired, int32 Current);

		// Data feeders tuck below the root; exec-weight feeders stack to its left so flow remains rightward.
		void BuildGroupCell(FCellGraph& G, int32 Root, TArray<int32> Group,
			const TArray<int32>& MaxOutWeight)
		{
			Group.Sort();
			const int32 CellIndex = G.Cells.AddDefaulted();
			FCell& Cell = G.Cells[CellIndex];
			Cell.DocIndex = Group[0];

			TArray<int32> ExecFeeders;
			TArray<int32> Pills;
			for (const int32 Member : Group)
			{
				if (Member != Root)
				{
					(MaxOutWeight[Member] <= 1 ? Pills : ExecFeeders).Add(Member);
				}
			}
			int32 FeederColW = 0;
			for (const int32 Feeder : ExecFeeders)
			{
				FeederColW = FMath::Max(FeederColW, G.NodeW(Feeder));
			}
			const int32 RootX = ExecFeeders.Num() > 0 ? FeederColW + HorizontalGap : 0;

			const auto Set = [&G, CellIndex](int32 Node, int32 X, int32 Y)
			{
				G.CellOf[Node] = CellIndex;
				G.NodeLocal[Node] = FIntPoint(X, Y);
			};
			Set(Root, RootX, 0);
			int32 FeederY = 0;
			for (const int32 Feeder : ExecFeeders)
			{
				Set(Feeder, 0, FeederY);
				FeederY += G.NodeH(Feeder) + VerticalGap;
			}
			int32 PillY = G.NodeH(Root) + VerticalGap;
			for (const int32 Pill : Pills)
			{
				Set(Pill, RootX, PillY);
				PillY += G.NodeH(Pill) + VerticalGap;
			}

			Cell.W = 0;
			Cell.H = 0;
			// Short cells retain the default row-movement clearance.
			Cell.GapClass = RowStride;
			for (const int32 Member : Group)
			{
				const FIntPoint& Local = G.NodeLocal[Member];
				Cell.W = FMath::Max(Cell.W, Local.X + G.NodeW(Member));
				Cell.H = FMath::Max(Cell.H, Local.Y + G.NodeH(Member));
				Cell.GapClass = FMath::Max(Cell.GapClass, G.NodeH(Member) + VerticalGap);
			}
		}

		// Recursively lay out a box; the first pin anchors it and external inputs prevent absorption.
		void CollapseBoxCell(FCellGraph& G, int32 RootCluster, const TArray<int32>& Members,
			const TArray<bool>* ExternallyFed, const TArray<int32>* ClusterParents)
		{
			const TArray<FLayeredLayoutNode>& Nodes = G.Nodes;

			// Remap descendant boxes to deterministic local IDs and re-root direct children.
			TMap<int32, int32> LocalCluster;
			TArray<int32> LocalParents;
			LocalCluster.Add(RootCluster, 0);
			LocalParents.Add(INDEX_NONE);
			if (ClusterParents)
			{
				for (const int32 Member : Members)
				{
					const int32 Cluster = Nodes[Member].Cluster;
					if (!LocalCluster.Contains(Cluster))
					{
						LocalCluster.Add(Cluster, LocalParents.Num());
						LocalParents.Add(INDEX_NONE);
					}
				}
				for (const TPair<int32, int32>& Pair : LocalCluster)
				{
					if (Pair.Key == RootCluster)
					{
						continue;
					}
					const int32 Parent = ClusterParents->IsValidIndex(Pair.Key) ? (*ClusterParents)[Pair.Key] : INDEX_NONE;
					const int32* LocalParent = (Parent != RootCluster) ? LocalCluster.Find(Parent) : nullptr;
					LocalParents[Pair.Value] = LocalParent ? *LocalParent : INDEX_NONE;
				}
			}

			int32 FirstPin = INDEX_NONE;
			TArray<int32> SubToNode;
			TArray<int32> ExtraPins;
			for (const int32 Member : Members)
			{
				if (Nodes[Member].bPinned && FirstPin != INDEX_NONE)
				{
					ExtraPins.Add(Member);
					continue;
				}
				if (Nodes[Member].bPinned)
				{
					FirstPin = Member;
				}
				SubToNode.Add(Member);
			}

			TMap<int32, int32> NodeToSub;
			TArray<FLayeredLayoutNode> SubNodes;
			SubNodes.Reserve(SubToNode.Num());
			for (int32 SubIndex = 0; SubIndex < SubToNode.Num(); ++SubIndex)
			{
				const int32 Node = SubToNode[SubIndex];
				NodeToSub.Add(Node, SubIndex);
				FLayeredLayoutNode SubNode = Nodes[Node];
				const int32* Local = LocalCluster.Find(Nodes[Node].Cluster);
				SubNode.Cluster = Local ? *Local : 0;
				SubNode.bBoxedCluster = SubNode.Cluster != 0;
				SubNode.bPinned = false;
				SubNode.Position = FIntPoint::ZeroValue;
				SubNodes.Add(SubNode);
			}

			TArray<FLayeredLayoutEdge> SubEdges;
			TArray<bool> SubExternallyFed;
			SubExternallyFed.Init(false, SubNodes.Num());
			for (int32 SubIndex = 0; SubIndex < SubToNode.Num(); ++SubIndex)
			{
				if (ExternallyFed && (*ExternallyFed)[SubToNode[SubIndex]])
				{
					SubExternallyFed[SubIndex] = true;
				}
			}
			for (const FLayeredLayoutEdge& Edge : G.Edges)
			{
				if (!Nodes.IsValidIndex(Edge.Src) || !Nodes.IsValidIndex(Edge.Dst)
					|| Edge.Src == Edge.Dst)
				{
					continue;
				}
				const int32* SubDst = NodeToSub.Find(Edge.Dst);
				if (!SubDst)
				{
					continue;
				}
				if (const int32* SubSrc = NodeToSub.Find(Edge.Src))
				{
					FLayeredLayoutEdge SubEdge = Edge;
					SubEdge.Src = *SubSrc;
					SubEdge.Dst = *SubDst;
					SubEdges.Add(SubEdge);
				}
				else
				{
					SubExternallyFed[*SubDst] = true;
				}
			}

			TArray<FIntPoint> SubPositions;
			RunLayeredLayoutImpl(SubNodes, SubEdges, &SubExternallyFed,
				ClusterParents ? &LocalParents : nullptr, SubPositions);

			FIntPoint Min(MAX_int32, MAX_int32);
			FIntPoint Max(MIN_int32, MIN_int32);
			for (int32 SubIndex = 0; SubIndex < SubToNode.Num(); ++SubIndex)
			{
				const int32 Node = SubToNode[SubIndex];
				Min = Min.ComponentMin(SubPositions[SubIndex]);
				Max = Max.ComponentMax(SubPositions[SubIndex]
					+ FIntPoint(G.NodeW(Node), G.NodeH(Node)));
			}

			const int32 CellIndex = G.Cells.AddDefaulted();
			FCell& Cell = G.Cells[CellIndex];
			Cell.bBoxed = true;
			Cell.DocIndex = Members[0];
			Cell.GapClass = BandGap;

			if (FirstPin == INDEX_NONE)
			{
				// Include side inflation in column width so adjacent box graphics retain a full gap.
				Cell.W = (Max.X - Min.X) + 2 * BoxSideInflation;
				Cell.H = Max.Y - Min.Y;
				for (int32 SubIndex = 0; SubIndex < SubToNode.Num(); ++SubIndex)
				{
					const int32 Node = SubToNode[SubIndex];
					G.CellOf[Node] = CellIndex;
					G.NodeLocal[Node] = SubPositions[SubIndex] - Min + FIntPoint(BoxSideInflation, 0);
				}
				return;
			}

			/** Pin-solved: translate the local arrangement so the first pinned member lands on its
			 * pin, then stretch the avoid-rect over any additional pinned members. */
			const FIntPoint Shift = Nodes[FirstPin].Position - SubPositions[NodeToSub.FindChecked(FirstPin)];
			FIntPoint RectMin = Min + Shift - FIntPoint(BoxSideInflation, 0);
			FIntPoint RectMax = Max + Shift + FIntPoint(BoxSideInflation, 0);
			for (const int32 Pin : ExtraPins)
			{
				const FIntPoint At = Nodes[Pin].Position;
				RectMin = RectMin.ComponentMin(At);
				RectMax = RectMax.ComponentMax(At + FIntPoint(G.NodeW(Pin), G.NodeH(Pin)));
			}
			Cell.bPinned = true;
			Cell.Position = RectMin;
			Cell.W = RectMax.X - RectMin.X;
			Cell.H = RectMax.Y - RectMin.Y;
			for (int32 SubIndex = 0; SubIndex < SubToNode.Num(); ++SubIndex)
			{
				const int32 Node = SubToNode[SubIndex];
				G.CellOf[Node] = CellIndex;
				G.NodeLocal[Node] = SubPositions[SubIndex] + Shift - RectMin;
			}
			for (const int32 Pin : ExtraPins)
			{
				G.CellOf[Pin] = CellIndex;
				G.NodeLocal[Pin] = Nodes[Pin].Position - RectMin;
			}
		}

		// Absorb only free single-consumer feeders that do not cross a box boundary.
		void BuildCells(FCellGraph& G, const TArray<bool>* ExternallyFed,
			const TArray<int32>* ClusterParents)
		{
			const TArray<FLayeredLayoutNode>& Nodes = G.Nodes;
			G.CellOf.Init(INDEX_NONE, Nodes.Num());
			G.NodeLocal.SetNumZeroed(Nodes.Num());

			// BEGIN DIV-cluster-id-validation - Cluster is caller data and was never range checked.
			// Sizing in int32 let MAX_int32 overflow Cluster + 1 negative, leaving the table empty for
			// the loop below to index with MAX_int32; an id like 200,000,000 instead asked SetNum for
			// gigabytes; a negative id sized a table that excluded it and then indexed with a negative
			// subscript. Widen the measurement and cap it: a cluster needs at least one member, so no
			// more than Nodes.Num() of them can be occupied. Ids outside the capped range keep their
			// grouping through a bucket of their own, so equal ids still share a cluster.
			// Our own caller is the Blueprint adapter, which numbers clusters densely from zero and so
			// trips none of this -- see DIV-no-script-exposure, which removed the reflected entry point
			// that made arbitrary values reachable. The guard stays because upstream keeps that entry
			// point, and because a silent out-of-bounds write is not worth leaving to a caller's
			// good behaviour.
			int64 Widest = 0;
			for (const FLayeredLayoutNode& Node : Nodes)
			{
				if (Node.Cluster >= 0)
				{
					Widest = FMath::Max<int64>(Widest, int64(Node.Cluster) + 1);
				}
			}
			int32 ClusterCount = int32(FMath::Min<int64>(Widest, Nodes.Num()));
			TArray<TArray<int32>> ClusterMembers;
			ClusterMembers.SetNum(ClusterCount);
			TMap<int32, int32> BucketOfOutOfRangeCluster;
			for (int32 Index = 0; Index < Nodes.Num(); ++Index)
			{
				const int32 Cluster = Nodes[Index].Cluster;
				int32 Bucket = Cluster;
				if (Cluster < 0 || Cluster >= ClusterCount)
				{
					if (const int32* Existing = BucketOfOutOfRangeCluster.Find(Cluster))
					{
						Bucket = *Existing;
					}
					else
					{
						Bucket = ClusterMembers.AddDefaulted();
						BucketOfOutOfRangeCluster.Add(Cluster, Bucket);
					}
				}
				ClusterMembers[Bucket].Add(Index);
			}
			// Everything downstream sizes and bounds itself from ClusterCount, so it has to count
			// the appended buckets too.
			ClusterCount = ClusterMembers.Num();
			// END DIV-cluster-id-validation

			// Ignore self-edges; they cannot participate in feeder absorption or convergent layering.
			TArray<bool> bHasIncoming;
			TArray<int32> SoleConsumer;
			TArray<bool> bManyConsumers;
			TArray<int32> MaxOutWeight;
			bHasIncoming.Init(false, Nodes.Num());
			SoleConsumer.Init(INDEX_NONE, Nodes.Num());
			bManyConsumers.Init(false, Nodes.Num());
			MaxOutWeight.Init(MIN_int32, Nodes.Num());
			for (const FLayeredLayoutEdge& Edge : G.Edges)
			{
				if (!Nodes.IsValidIndex(Edge.Src) || !Nodes.IsValidIndex(Edge.Dst)
					|| Edge.Src == Edge.Dst)
				{
					continue;
				}
				bHasIncoming[Edge.Dst] = true;
				MaxOutWeight[Edge.Src] = FMath::Max(MaxOutWeight[Edge.Src], Edge.RowWeight);
				if (SoleConsumer[Edge.Src] == INDEX_NONE)
				{
					SoleConsumer[Edge.Src] = Edge.Dst;
				}
				else if (SoleConsumer[Edge.Src] != Edge.Dst)
				{
					bManyConsumers[Edge.Src] = true;
				}
			}
			if (ExternallyFed)
			{
				for (int32 Index = 0; Index < Nodes.Num(); ++Index)
				{
					bHasIncoming[Index] = bHasIncoming[Index] || (*ExternallyFed)[Index];
				}
			}

			TArray<int32> AbsorbedInto;
			TMap<int32, TArray<int32>> AbsorbedByRoot;
			AbsorbedInto.Init(INDEX_NONE, Nodes.Num());
			for (int32 N = 0; N < Nodes.Num(); ++N)
			{
				const bool bAbsorbable = !Nodes[N].bPinned && !Nodes[N].bLonely
					&& !Nodes[N].bBoxedCluster && !bHasIncoming[N]
					&& SoleConsumer[N] != INDEX_NONE && !bManyConsumers[N];
				if (!bAbsorbable)
				{
					continue;
				}
				// Collapse one feeder level only; the consumer's incoming edge prevents recursive absorption.
				const int32 Root = SoleConsumer[N];
				if (!Nodes[Root].bPinned && !Nodes[Root].bBoxedCluster && !Nodes[Root].bLonely)
				{
					AbsorbedInto[N] = Root;
					AbsorbedByRoot.FindOrAdd(Root).Add(N);
				}
			}

			// Collapse each root box with its subtree; descendant boxes recurse inside it.
			TArray<TArray<int32>> CellClusterMembers = MoveTemp(ClusterMembers);
			TArray<bool> bFoldedAway;
			bFoldedAway.Init(false, ClusterCount);
			if (ClusterParents)
			{
				for (int32 Cluster = 0; Cluster < ClusterCount; ++Cluster)
				{
					if (CellClusterMembers[Cluster].Num() == 0
						|| !Nodes[CellClusterMembers[Cluster][0]].bBoxedCluster)
					{
						continue;
					}
					int32 Root = Cluster;
					// Bound malformed parent cycles so layout cannot hang the editor.
					// BEGIN DIV-cluster-parent-validation - ClusterParents is caller data and its entries
					// were never range checked. An entry outside the cluster range indexes
					// CellClusterMembers out of bounds below, and a parent cycle folds away every cluster
					// in the cycle, leaving their nodes with no cell for BuildCellEdges to resolve at
					// index -1. As with DIV-cluster-id-validation, our own adapter builds this array and
					// produces neither shape; the guard is here for upstream, who still reflect this
					// engine to script, and because both are crashes rather than bad output.
					int32 Hops = 0;
					for (; Hops < ClusterCount
						&& ClusterParents->IsValidIndex(Root) && (*ClusterParents)[Root] != INDEX_NONE; ++Hops)
					{
						const int32 Next = (*ClusterParents)[Root];
						if (!CellClusterMembers.IsValidIndex(Next))
						{
							Root = Cluster; // out of range: the cluster stands as its own root
							break;
						}
						Root = Next;
					}
					// A well-formed forest resolves in at most ClusterCount - 1 hops, so exhausting the
					// bound means the parents form a cycle. Leave those clusters unfolded rather than
					// folding each into the next and orphaning all of them.
					if (Hops >= ClusterCount)
					{
						Root = Cluster;
					}
					// END DIV-cluster-parent-validation
					if (Root != Cluster)
					{
						bFoldedAway[Cluster] = true;
						CellClusterMembers[Root].Append(CellClusterMembers[Cluster]);
					}
				}
				for (TArray<int32>& Members : CellClusterMembers)
				{
					Members.Sort();
				}
			}

			for (int32 Cluster = 0; Cluster < CellClusterMembers.Num(); ++Cluster)
			{
				const TArray<int32>& Members = CellClusterMembers[Cluster];
				if (Members.Num() == 0 || bFoldedAway[Cluster])
				{
					continue;
				}
				if (Nodes[Members[0]].bBoxedCluster)
				{
					CollapseBoxCell(G, Cluster, Members, ExternallyFed, ClusterParents);
					continue;
				}
				for (const int32 Member : Members)
				{
					if (AbsorbedInto[Member] != INDEX_NONE)
					{
						continue; // joins its root consumer's cell instead
					}
					if (Nodes[Member].bPinned)
					{
						const int32 CellIndex = G.Cells.AddDefaulted();
						FCell& Cell = G.Cells[CellIndex];
						Cell.W = G.NodeW(Member);
						Cell.H = G.NodeH(Member);
						Cell.bPinned = true;
						Cell.Position = Nodes[Member].Position;
						Cell.DocIndex = Member;
						Cell.GapClass = FMath::Max(RowStride, Cell.H + VerticalGap); // mobility floor (see BuildGroupCell)
						G.CellOf[Member] = CellIndex;
						continue;
					}
					if (const TArray<int32>* Absorbed = AbsorbedByRoot.Find(Member))
					{
						TArray<int32> Group = *Absorbed;
						Group.Add(Member);
						BuildGroupCell(G, Member, MoveTemp(Group), MaxOutWeight);
						continue;
					}
					const int32 CellIndex = G.Cells.AddDefaulted();
					FCell& Cell = G.Cells[CellIndex];
					Cell.W = G.NodeW(Member);
					Cell.H = G.NodeH(Member);
					Cell.DocIndex = Member;
					Cell.GapClass = FMath::Max(RowStride, Cell.H + VerticalGap); // mobility floor (see BuildGroupCell)
					G.CellOf[Member] = CellIndex;
				}
			}

			for (const FCell& Cell : G.Cells)
			{
				if (Cell.bPinned)
				{
					G.Obstacles.Add(FObstacle{Cell.Position.X, Cell.Position.X + Cell.W,
						Cell.Position.Y, Cell.Position.Y + Cell.H, MarginFor(Cell.bBoxed)});
				}
			}
		}

		// Remap node edges to cells while retaining member-local pin rows for barycenters.
		void BuildCellEdges(FCellGraph& G)
		{
			G.IncomingByCell.SetNum(G.Cells.Num());
			G.ConsumersOf.SetNum(G.Cells.Num());
			TSet<TPair<int32, int32>> SeenPairs;
			for (const FLayeredLayoutEdge& Edge : G.Edges)
			{
				if (!G.Nodes.IsValidIndex(Edge.Src) || !G.Nodes.IsValidIndex(Edge.Dst)
					|| Edge.Src == Edge.Dst)
				{
					continue;
				}
				const int32 SrcCell = G.CellOf[Edge.Src];
				const int32 DstCell = G.CellOf[Edge.Dst];
				if (SrcCell == DstCell)
				{
					continue; // internal wire: consumed by the cell's own layout
				}
				FLayeredLayoutEdge CellEdge = Edge;
				CellEdge.Src = SrcCell;
				CellEdge.Dst = DstCell;
				CellEdge.SrcAnchorOffsetY += G.NodeLocal[Edge.Src].Y;
				CellEdge.DstAnchorOffsetY += G.NodeLocal[Edge.Dst].Y;
				const int32 EdgeIndex = G.CellEdges.Add(CellEdge);
				if (G.Cells[DstCell].bPinned)
				{
					continue; // never placed; the relaxation still steers toward it (outgoing side)
				}
				G.IncomingByCell[DstCell].Add(EdgeIndex);
				if (G.Cells[SrcCell].bPinned)
				{
					continue; // steers the barycenter, anchors no layering
				}
				const TPair<int32, int32> Pair(SrcCell, DstCell);
				if (!SeenPairs.Contains(Pair))
				{
					SeenPairs.Add(Pair);
					G.CrossEdges.Add(Pair);
					G.ConsumersOf[SrcCell].Add(DstCell);
				}
			}
		}

		// Condense cross-cell cycles before layering; raw relaxation would push a cycle forever.
		int32 CondenseSCC(const FCellGraph& G, TArray<int32>& OutComponentOf)
		{
			int32 ComponentCount = 0;
			OutComponentOf.Init(INDEX_NONE, G.Cells.Num());
			TArray<int32> VisitIndex;
			TArray<int32> LowLink;
			TArray<bool> bOnStack;
			VisitIndex.Init(INDEX_NONE, G.Cells.Num());
			LowLink.Init(0, G.Cells.Num());
			bOnStack.Init(false, G.Cells.Num());
			TArray<int32> Pending;
			struct FTarjanFrame
			{
				int32 Cell = 0;
				int32 NextSucc = 0;
			};
			TArray<FTarjanFrame> CallStack;
			int32 NextVisit = 0;
			for (int32 Root = 0; Root < G.Cells.Num(); ++Root)
			{
				if (VisitIndex[Root] != INDEX_NONE)
				{
					continue;
				}
				VisitIndex[Root] = LowLink[Root] = NextVisit++;
				Pending.Push(Root);
				bOnStack[Root] = true;
				CallStack.Push(FTarjanFrame{Root, 0});
				while (CallStack.Num() > 0)
				{
					const int32 Cell = CallStack.Last().Cell;
					const TArray<int32>& Succ = G.ConsumersOf[Cell];
					if (CallStack.Last().NextSucc < Succ.Num())
					{
						const int32 Next = Succ[CallStack.Last().NextSucc++];
						if (VisitIndex[Next] == INDEX_NONE)
						{
							VisitIndex[Next] = LowLink[Next] = NextVisit++;
							Pending.Push(Next);
							bOnStack[Next] = true;
							CallStack.Push(FTarjanFrame{Next, 0});
						}
						else if (bOnStack[Next])
						{
							LowLink[Cell] = FMath::Min(LowLink[Cell], VisitIndex[Next]);
						}
						continue;
					}
					if (LowLink[Cell] == VisitIndex[Cell])
					{
						int32 Popped = INDEX_NONE;
						do
						{
							Popped = Pending.Pop();
							bOnStack[Popped] = false;
							OutComponentOf[Popped] = ComponentCount;
						}
						while (Popped != Cell);
						++ComponentCount;
					}
					CallStack.Pop();
					if (CallStack.Num() > 0)
					{
						const int32 Parent = CallStack.Last().Cell;
						LowLink[Parent] = FMath::Min(LowLink[Parent], LowLink[Cell]);
					}
				}
			}
			return ComponentCount;
		}

		// Place each SCC side by side, then pull slack producers toward their earliest consumer.
		void AssignSlots(FCellGraph& G)
		{
			TArray<int32>& ComponentOf = G.ComponentOf;
			const int32 ComponentCount = CondenseSCC(G, ComponentOf);

			// Pinned singleton components do not consume a slot.
			TArray<TArray<int32>> ComponentMembers;
			ComponentMembers.SetNum(ComponentCount);
			for (int32 CellIndex = 0; CellIndex < G.Cells.Num(); ++CellIndex)
			{
				ComponentMembers[ComponentOf[CellIndex]].Add(CellIndex);
			}
			TArray<int32> ComponentWidth;
			TArray<int32> OffsetInComponent;
			ComponentWidth.Init(0, ComponentCount);
			OffsetInComponent.Init(0, G.Cells.Num());
			for (TArray<int32>& Members : ComponentMembers)
			{
				Members.Sort([&G](int32 A, int32 B) { return G.Cells[A].DocIndex < G.Cells[B].DocIndex; });
				int32 Offset = 0;
				for (const int32 CellIndex : Members)
				{
					OffsetInComponent[CellIndex] = Offset;
					++Offset;
				}
				ComponentWidth[ComponentOf[Members[0]]] = Offset;
			}

			// The component graph is acyclic; the pass cap is only a safety backstop.
			TArray<int32> ComponentSlot;
			ComponentSlot.Init(0, ComponentCount);
			bool bChanged = true;
			for (int32 Pass = 0; Pass <= ComponentCount && bChanged; ++Pass)
			{
				bChanged = false;
				for (const TPair<int32, int32>& Edge : G.CrossEdges)
				{
					const int32 Src = ComponentOf[Edge.Key];
					const int32 Dst = ComponentOf[Edge.Value];
					if (Src == Dst)
					{
						continue;
					}
					const int32 Wanted = ComponentSlot[Src] + ComponentWidth[Src];
					if (ComponentSlot[Dst] < Wanted)
					{
						ComponentSlot[Dst] = Wanted;
						bChanged = true;
					}
				}
			}

			// Process consumers first and move only right, preserving producer-before-consumer order.
			{
				TArray<TArray<int32>> ComponentConsumers;
				ComponentConsumers.SetNum(ComponentCount);
				for (const TPair<int32, int32>& Edge : G.CrossEdges)
				{
					const int32 Src = ComponentOf[Edge.Key];
					const int32 Dst = ComponentOf[Edge.Value];
					if (Src != Dst)
					{
						ComponentConsumers[Src].Add(Dst);
					}
				}
				TArray<int32> PullOrder;
				PullOrder.Reserve(ComponentCount);
				for (int32 Component = 0; Component < ComponentCount; ++Component)
				{
					PullOrder.Add(Component);
				}
				PullOrder.Sort([&ComponentSlot](int32 A, int32 B)
				{
					return ComponentSlot[A] != ComponentSlot[B] ? ComponentSlot[A] > ComponentSlot[B] : A < B;
				});
				for (const int32 Component : PullOrder)
				{
					int32 Earliest = MAX_int32;
					for (const int32 Consumer : ComponentConsumers[Component])
					{
						Earliest = FMath::Min(Earliest, ComponentSlot[Consumer]);
					}
					if (Earliest != MAX_int32)
					{
						ComponentSlot[Component] =
							FMath::Max(ComponentSlot[Component], Earliest - ComponentWidth[Component]);
					}
				}
			}

			for (int32 CellIndex = 0; CellIndex < G.Cells.Num(); ++CellIndex)
			{
				FCell& Cell = G.Cells[CellIndex];
				if (!Cell.bPinned)
				{
					Cell.Slot = ComponentSlot[ComponentOf[CellIndex]] + OffsetInComponent[CellIndex];
					G.FoldCellWidth(Cell);
				}
			}
		}

		// Place by weighted source barycenter; spills propagate right without reversing flow.
		void PlaceStacks(FCellGraph& G)
		{
			TMap<int32, TArray<int32>> PendingBySlot;
			for (int32 CellIndex = 0; CellIndex < G.Cells.Num(); ++CellIndex)
			{
				if (!G.Cells[CellIndex].bPinned)
				{
					PendingBySlot.FindOrAdd(G.Cells[CellIndex].Slot).Add(CellIndex);
				}
			}

			int32 SpillBudget = G.Cells.Num() * 4 + 16;
			while (PendingBySlot.Num() > 0)
			{
				int32 Slot = MAX_int32;
				for (const TPair<int32, TArray<int32>>& Pending : PendingBySlot)
				{
					Slot = FMath::Min(Slot, Pending.Key);
				}
				TArray<int32> Stack;
				PendingBySlot.RemoveAndCopyValue(Slot, Stack);

				TArray<int32> Desired;
				Desired.SetNum(G.Cells.Num());
				for (const int32 CellIndex : Stack)
				{
					int64 Sum = 0;
					int64 WeightSum = 0;
					for (const int32 EdgeIndex : G.IncomingByCell[CellIndex])
					{
						const FLayeredLayoutEdge& Edge = G.CellEdges[EdgeIndex];
						if (Edge.RowWeight <= 0)
						{
							continue; // layers, but does not steer rows
						}
						const FCell& Src = G.Cells[Edge.Src];
						if (!Src.bPinned && !Src.bPlaced)
						{
							continue; // an unplaced source (spilled ahead, or a cycle) steers nothing
						}
						Sum += int64(Edge.RowWeight)
							* (Src.Position.Y + Edge.SrcAnchorOffsetY - Edge.DstAnchorOffsetY);
						WeightSum += Edge.RowWeight;
					}
					Desired[CellIndex] = WeightSum > 0 ? int32(Sum / WeightSum) : 0;
				}
				Stack.Sort([&Desired, &G](int32 A, int32 B)
				{
					return Desired[A] != Desired[B] ? Desired[A] < Desired[B]
						: G.Cells[A].DocIndex < G.Cells[B].DocIndex;
				});

				int32 Cursor = 0;
				int32 PrevMargin = 0;
				bool bAnyPlaced = false;
				for (const int32 CellIndex : Stack)
				{
					FCell& Cell = G.Cells[CellIndex];
					if (Cell.bPlaced)
					{
						continue; // a capped cross-cell cycle can re-queue a cell; place once
					}
					const int32 Margin = G.MarginOf(Cell);
					// Touching the column counts as overlap so narrow cells respect every claimant.
					const int32 ColLeft = G.XOf(Slot);
					const int32 ColRight = ColLeft + G.WidthOfSlot(Slot);
					TArray<FObstacle> Blocking;
					for (const FObstacle& Obstacle : G.Obstacles)
					{
						if (Obstacle.OwnerCell != CellIndex
							&& Obstacle.MaxX >= ColLeft && Obstacle.MinX <= ColRight)
						{
							Blocking.Add(Obstacle);
						}
					}
					Blocking.Sort([](const FObstacle& A, const FObstacle& B)
					{
						if (A.Top != B.Top) { return A.Top < B.Top; }
						if (A.Bottom != B.Bottom) { return A.Bottom < B.Bottom; }
						return A.Margin != B.Margin ? A.Margin < B.Margin : A.MinX < B.MinX;
					});
					const auto EscalatePast = [&Blocking, Margin, &Cell](int32 Start)
					{
						for (int32 Pass = 0; Pass <= Blocking.Num(); ++Pass)
						{
							bool bMoved = false;
							for (const FObstacle& Obstacle : Blocking)
							{
								const int32 Clear = FMath::Max(Margin, Obstacle.Margin);
								if (Start + Cell.H + Clear > Obstacle.Top && Start - Clear < Obstacle.Bottom)
								{
									Start = Obstacle.Bottom + Clear;
									bMoved = true;
								}
							}
							if (!bMoved)
							{
								break;
							}
						}
						return Start;
					};
					// Spill on column fullness, not on a far-away barycenter target that spilling cannot fix.
					const int32 Floor = bAnyPlaced ? Cursor + FMath::Max(Margin, PrevMargin) : 0;
					const int32 FloorCandidate = EscalatePast(Floor);
					const int32 Candidate = EscalatePast(FMath::Max(Desired[CellIndex], Floor));

					if (bAnyPlaced && FloorCandidate > ColumnHeightBudget && SpillBudget > 0)
					{
						--SpillBudget;
						Cell.Slot = Slot + 1;
						G.FoldCellWidth(Cell);
						PendingBySlot.FindOrAdd(Cell.Slot).Add(CellIndex);
						TArray<int32> Push;
						Push.Add(CellIndex);
						int32 PushBudget = G.Cells.Num() * G.Cells.Num() + 16;
						while (Push.Num() > 0 && PushBudget-- > 0)
						{
							const int32 Producer = Push.Pop();
							const int32 Wanted = G.Cells[Producer].Slot + 1;
							for (const int32 Consumer : G.ConsumersOf[Producer])
							{
								// Spill propagation within an SCC would circulate forever.
								if (G.ComponentOf[Consumer] == G.ComponentOf[Producer])
								{
									continue;
								}
								if (!G.Cells[Consumer].bPlaced && G.Cells[Consumer].Slot < Wanted)
								{
									if (TArray<int32>* Bucket = PendingBySlot.Find(G.Cells[Consumer].Slot))
									{
										Bucket->RemoveSingle(Consumer);
									}
									G.Cells[Consumer].Slot = Wanted;
									G.FoldCellWidth(G.Cells[Consumer]);
									PendingBySlot.FindOrAdd(Wanted).Add(Consumer);
									Push.Add(Consumer);
								}
							}
						}
						continue;
					}

					Cell.bPlaced = true;
					Cell.Position = FIntPoint(ColLeft, Candidate);
					G.Obstacles.Add(FObstacle{Cell.Position.X, Cell.Position.X + Cell.W,
						Candidate, Candidate + Cell.H, Margin, CellIndex});
					Cursor = Candidate + Cell.H;
					PrevMargin = Margin;
					bAnyPlaced = true;
				}
			}
		}

		// Pull unanchored producer chains toward their earliest consumer within the movement cap.
		void PullSlackRight(FCellGraph& G)
		{
			TArray<TArray<int32>> OutgoingByCell;
			OutgoingByCell.SetNum(G.Cells.Num());
			for (int32 EdgeIndex = 0; EdgeIndex < G.CellEdges.Num(); ++EdgeIndex)
			{
				OutgoingByCell[G.CellEdges[EdgeIndex].Src].Add(EdgeIndex);
			}
			const auto HClear = [](bool bBoxedA, bool bBoxedB)
			{
				return HorizontalGap + (bBoxedA ? BoxSideInflation : 0) + (bBoxedB ? BoxSideInflation : 0);
			};

			// Classify slack chains with a memoized iterative DFS.
			enum class ESlack : uint8 { Unknown, OnStack, Slack, Anchored };
			TArray<ESlack> Slack;
			Slack.Init(ESlack::Unknown, G.Cells.Num());
			for (int32 Seed = 0; Seed < G.Cells.Num(); ++Seed)
			{
				if (Slack[Seed] != ESlack::Unknown || !G.Cells[Seed].bPlaced)
				{
					continue;
				}
				TArray<int32> Stack;
				Stack.Push(Seed);
				Slack[Seed] = ESlack::OnStack;
				while (Stack.Num() > 0)
				{
					const int32 CellIndex = Stack.Last();
					bool bDescended = false;
					bool bAnchored = false;
					for (const int32 EdgeIndex : G.IncomingByCell[CellIndex])
					{
						const int32 Src = G.CellEdges[EdgeIndex].Src;
						const FCell& SrcCell = G.Cells[Src];
						if (SrcCell.bPinned || Slack[Src] == ESlack::Anchored
							|| Slack[Src] == ESlack::OnStack) // OnStack = producer cycle
						{
							bAnchored = true;
							break;
						}
						if (!SrcCell.bPlaced || Slack[Src] == ESlack::Slack)
						{
							continue; // unplaced producers anchor nothing
						}
						Slack[Src] = ESlack::OnStack;
						Stack.Push(Src);
						bDescended = true;
						break;
					}
					if (bDescended)
					{
						continue;
					}
					Slack[CellIndex] = bAnchored ? ESlack::Anchored : ESlack::Slack;
					Stack.Pop();
				}
			}

			TArray<int32> Candidates;
			for (int32 CellIndex = 0; CellIndex < G.Cells.Num(); ++CellIndex)
			{
				if (G.Cells[CellIndex].bPlaced && Slack[CellIndex] == ESlack::Slack)
				{
					Candidates.Add(CellIndex);
				}
			}
			Candidates.Sort([&G](int32 A, int32 B)
			{
				if (G.Cells[A].Position.X != G.Cells[B].Position.X)
				{
					return G.Cells[A].Position.X > G.Cells[B].Position.X;
				}
				return G.Cells[A].DocIndex < G.Cells[B].DocIndex;
			});

			for (const int32 CellIndex : Candidates)
			{
				FCell& Cell = G.Cells[CellIndex];

				// Use live consumer positions; slack producers follow later.
				int32 TargetX = MAX_int32;
				bool bAnyConsumer = false;
				int64 RowSum = 0;
				int64 RowWeightSum = 0;
				for (const int32 EdgeIndex : OutgoingByCell[CellIndex])
				{
					const FLayeredLayoutEdge& Edge = G.CellEdges[EdgeIndex];
					const FCell& Dst = G.Cells[Edge.Dst];
					if (!Dst.bPinned && !Dst.bPlaced)
					{
						continue;
					}
					bAnyConsumer = true;
					TargetX = FMath::Min(TargetX,
						Dst.Position.X - HClear(Dst.bBoxed, Cell.bBoxed) - Cell.W);
					if (Edge.RowWeight > 0)
					{
						RowSum += int64(Edge.RowWeight)
							* (Dst.Position.Y + Edge.DstAnchorOffsetY - Edge.SrcAnchorOffsetY);
						RowWeightSum += Edge.RowWeight;
					}
				}
				if (!bAnyConsumer || TargetX <= Cell.Position.X)
				{
					continue;
				}

				const int32 DesiredY = RowWeightSum > 0
					? int32(RowSum / RowWeightSum) : Cell.Position.Y;
				const int32 NewY = EscapeNearest(G, Cell, CellIndex,
					TargetX, TargetX + Cell.W, DesiredY, DesiredY);
				if (FMath::Abs(int64(NewY) - DesiredY) > 2 * Cell.GapClass)
				{
					continue; // no clear row near the target: stay at the stack seat
				}

				const int32 DeltaX = TargetX - Cell.Position.X;
				const int32 DeltaY = NewY - Cell.Position.Y;
				Cell.Position = FIntPoint(TargetX, NewY);
				for (FObstacle& Obstacle : G.Obstacles)
				{
					if (!Obstacle.bLane && Obstacle.OwnerCell == CellIndex)
					{
						Obstacle.MinX += DeltaX;
						Obstacle.MaxX += DeltaX;
						Obstacle.Top += DeltaY;
						Obstacle.Bottom += DeltaY;
					}
				}
			}
		}

		// Finds the nearest clear Y, preferring the current row on ties.
		int32 EscapeNearest(const FCellGraph& G, const FCell& Cell, int32 CellIndex,
			int32 Left, int32 Right, int32 Desired, int32 Current)
		{
			const int32 Margin = G.MarginOf(Cell);
			TArray<FObstacle> Blocking;
			for (const FObstacle& Obstacle : G.Obstacles)
			{
				if (Obstacle.OwnerCell != CellIndex && Obstacle.OwnerCell2 != CellIndex
					&& Obstacle.MaxX >= Left && Obstacle.MinX <= Right)
				{
					Blocking.Add(Obstacle);
				}
			}
			Blocking.Sort([](const FObstacle& A, const FObstacle& B)
			{
				if (A.Top != B.Top) { return A.Top < B.Top; }
				if (A.Bottom != B.Bottom) { return A.Bottom < B.Bottom; }
				return A.Margin != B.Margin ? A.Margin < B.Margin : A.MinX < B.MinX;
			});
			const auto Collides = [&Cell, Margin](int32 Candidate, const FObstacle& Obstacle)
			{
				const int32 Clear = FMath::Max(Margin, Obstacle.Margin);
				return Candidate + Cell.H + Clear > Obstacle.Top && Candidate - Clear < Obstacle.Bottom;
			};
			int32 Down = Desired;
			int32 Up = Desired;
			for (int32 Pass = 0; Pass <= Blocking.Num(); ++Pass)
			{
				bool bMoved = false;
				for (const FObstacle& Obstacle : Blocking) // ascending: the down-walk is monotone
				{
					if (Collides(Down, Obstacle))
					{
						Down = Obstacle.Bottom + FMath::Max(Margin, Obstacle.Margin);
						bMoved = true;
					}
				}
				if (!bMoved)
				{
					break;
				}
			}
			for (int32 Pass = 0; Pass <= Blocking.Num(); ++Pass)
			{
				bool bMoved = false;
				for (int32 Index = Blocking.Num() - 1; Index >= 0; --Index) // descending: the up-walk is monotone
				{
					const FObstacle& Obstacle = Blocking[Index];
					if (Collides(Up, Obstacle))
					{
						Up = Obstacle.Top - FMath::Max(Margin, Obstacle.Margin) - Cell.H;
						bMoved = true;
					}
				}
				if (!bMoved)
				{
					break;
				}
			}
			const int64 DownDist = FMath::Abs(int64(Down) - Desired);
			const int64 UpDist = FMath::Abs(int64(Up) - Desired);
			if (DownDist != UpDist)
			{
				return DownDist < UpDist ? Down : Up;
			}
			return FMath::Abs(int64(Up) - Current) < FMath::Abs(int64(Down) - Current) ? Up : Down;
		}

		// Fixed relaxation sweeps move cells toward neighbors within their column and movement cap.
		void RelaxRows(FCellGraph& G)
		{
			// Pinned destinations remain in the raw edge set so they still steer rows.
			TArray<TArray<int32>> OutgoingByCell;
			OutgoingByCell.SetNum(G.Cells.Num());
			for (int32 EdgeIndex = 0; EdgeIndex < G.CellEdges.Num(); ++EdgeIndex)
			{
				const FLayeredLayoutEdge& Edge = G.CellEdges[EdgeIndex];
				if (!G.Cells[Edge.Src].bPinned)
				{
					OutgoingByCell[Edge.Src].Add(EdgeIndex);
				}
			}

			TArray<int32> Sequence;
			for (int32 CellIndex = 0; CellIndex < G.Cells.Num(); ++CellIndex)
			{
				if (G.Cells[CellIndex].bPlaced)
				{
					Sequence.Add(CellIndex);
				}
			}
			Sequence.Sort([&G](int32 A, int32 B)
			{
				if (G.Cells[A].Slot != G.Cells[B].Slot) { return G.Cells[A].Slot < G.Cells[B].Slot; }
				return G.Cells[A].DocIndex < G.Cells[B].DocIndex;
			});

			constexpr int32 SweepCount = 3;
			for (int32 Sweep = 0; Sweep < SweepCount; ++Sweep)
			{
				const bool bDescending = (Sweep % 2) == 0;
				for (int32 Step = 0; Step < Sequence.Num(); ++Step)
				{
					const int32 CellIndex = Sequence[bDescending ? Sequence.Num() - 1 - Step : Step];
					FCell& Cell = G.Cells[CellIndex];

					int64 Sum = 0;
					int64 WeightSum = 0;
					for (const int32 EdgeIndex : G.IncomingByCell[CellIndex])
					{
						const FLayeredLayoutEdge& Edge = G.CellEdges[EdgeIndex];
						if (Edge.RowWeight <= 0)
						{
							continue; // layers, but does not steer rows
						}
						const FCell& Src = G.Cells[Edge.Src];
						if (!Src.bPinned && !Src.bPlaced)
						{
							continue;
						}
						Sum += int64(Edge.RowWeight)
							* (Src.Position.Y + Edge.SrcAnchorOffsetY - Edge.DstAnchorOffsetY);
						WeightSum += Edge.RowWeight;
					}
					for (const int32 EdgeIndex : OutgoingByCell[CellIndex])
					{
						const FLayeredLayoutEdge& Edge = G.CellEdges[EdgeIndex];
						if (Edge.RowWeight <= 0)
						{
							continue;
						}
						const FCell& Dst = G.Cells[Edge.Dst];
						if (!Dst.bPinned && !Dst.bPlaced)
						{
							continue;
						}
						Sum += int64(Edge.RowWeight)
							* (Dst.Position.Y + Edge.DstAnchorOffsetY - Edge.SrcAnchorOffsetY);
						WeightSum += Edge.RowWeight;
					}
					if (WeightSum <= 0)
					{
						continue;
					}

					const int32 Desired = int32(Sum / WeightSum);
					const int32 Current = Cell.Position.Y;
					if (FMath::Abs(int64(Desired) - Current) <= Cell.GapClass)
					{
						continue;
					}

					const int32 NewTop = EscapeNearest(G, Cell, CellIndex,
						Cell.Position.X, Cell.Position.X + Cell.W, Desired, Current);
					const int64 NewDist = FMath::Abs(int64(NewTop) - Desired);
					if (NewDist > 2 * Cell.GapClass || NewDist >= FMath::Abs(int64(Current) - Desired))
					{
						continue;
					}

					const int32 Delta = NewTop - Current;
					Cell.Position.Y += Delta;
					for (FObstacle& Obstacle : G.Obstacles)
					{
						if (!Obstacle.bLane && Obstacle.OwnerCell == CellIndex)
						{
							Obstacle.Top += Delta;
							Obstacle.Bottom += Delta;
						}
					}
				}
			}
		}

		// Reserve one-pass obstacle lanes for long, nearly straight wires after rows settle.
		TArray<FLane> BuildLanes(FCellGraph& G)
		{
			TArray<FLane> Lanes;
			TSet<TPair<int32, int32>> Seen;
			const int32 MaxLanes = G.Cells.Num() * 2 + 32;
			const auto HasPosition = [&G](int32 Node)
			{
				const FCell& Cell = G.Cells[G.CellOf[Node]];
				return Cell.bPinned || Cell.bPlaced;
			};
			for (const FLayeredLayoutEdge& Edge : G.Edges)
			{
				if (Lanes.Num() >= MaxLanes)
				{
					break;
				}
				if (!G.Nodes.IsValidIndex(Edge.Src) || !G.Nodes.IsValidIndex(Edge.Dst)
					|| Edge.Src == Edge.Dst || !HasPosition(Edge.Src) || !HasPosition(Edge.Dst))
				{
					continue;
				}
				const int32 SrcCell = G.CellOf[Edge.Src];
				const int32 DstCell = G.CellOf[Edge.Dst];
				if (SrcCell == DstCell)
				{
					continue; // internal wires stay inside their cell
				}
				const FIntPoint SrcAt = G.NodeWorld(Edge.Src);
				const FIntPoint DstAt = G.NodeWorld(Edge.Dst);
				const int32 SrcRight = SrcAt.X + G.NodeW(Edge.Src);
				const int32 DstLeft = DstAt.X;
				if (DstLeft - SrcRight < NodeWidth + 2 * HorizontalGap)
				{
					continue; // no room for content between the endpoints
				}
				const int32 SrcH = G.NodeH(Edge.Src);
				const int32 DstH = G.NodeH(Edge.Dst);
				if (FMath::Abs(SrcAt.Y - DstAt.Y) > FMath::Max(SrcH, DstH))
				{
					continue; // steep wire: no straight corridor to reserve
				}
				const TPair<int32, int32> Key(SrcCell, DstCell);
				if (Seen.Contains(Key))
				{
					continue;
				}
				Seen.Add(Key);
				FLane& Lane = Lanes.AddDefaulted_GetRef();
				Lane.MinX = SrcRight;
				Lane.MaxX = DstLeft;
				Lane.Top = FMath::Min(SrcAt.Y, DstAt.Y);
				Lane.Bottom = FMath::Max(SrcAt.Y + SrcH, DstAt.Y + DstH);
				Lane.SrcCell = SrcCell;
				Lane.DstCell = DstCell;
				G.Obstacles.Add(FObstacle{Lane.MinX, Lane.MaxX, Lane.Top, Lane.Bottom,
					VerticalGap, SrcCell, DstCell, /*bLane*/ true});
			}
			return Lanes;
		}

		// Nudge non-owner cells off new lanes within their column and displacement cap.
		void SweepOffLanes(FCellGraph& G, const TArray<FLane>& Lanes)
		{
			if (Lanes.Num() == 0)
			{
				return;
			}
			TArray<int32> Sequence;
			for (int32 CellIndex = 0; CellIndex < G.Cells.Num(); ++CellIndex)
			{
				if (G.Cells[CellIndex].bPlaced)
				{
					Sequence.Add(CellIndex);
				}
			}
			Sequence.Sort([&G](int32 A, int32 B)
			{
				if (G.Cells[A].Slot != G.Cells[B].Slot) { return G.Cells[A].Slot < G.Cells[B].Slot; }
				return G.Cells[A].DocIndex < G.Cells[B].DocIndex;
			});

			for (const int32 CellIndex : Sequence)
			{
				FCell& Cell = G.Cells[CellIndex];
				const int32 Left = Cell.Position.X;
				const int32 Right = Left + Cell.W;
				const int32 Current = Cell.Position.Y;
				const int32 Margin = G.MarginOf(Cell);

				bool bOnLane = false;
				for (const FLane& Lane : Lanes)
				{
					if (Lane.SrcCell == CellIndex || Lane.DstCell == CellIndex
						|| Lane.MaxX < Left || Lane.MinX > Right)
					{
						continue;
					}
					const int32 Clear = FMath::Max(Margin, VerticalGap);
					if (Current + Cell.H + Clear > Lane.Top && Current - Clear < Lane.Bottom)
					{
						bOnLane = true;
						break;
					}
				}
				if (!bOnLane)
				{
					continue;
				}
				const int32 NewTop = EscapeNearest(G, Cell, CellIndex, Left, Right, Current, Current);
				if (NewTop == Current || FMath::Abs(int64(NewTop) - Current) > 2 * Cell.GapClass)
				{
					continue;
				}
				const int32 Delta = NewTop - Current;
				Cell.Position.Y += Delta;
				for (FObstacle& Obstacle : G.Obstacles)
				{
					if (!Obstacle.bLane && Obstacle.OwnerCell == CellIndex)
					{
						Obstacle.Top += Delta;
						Obstacle.Bottom += Delta;
					}
				}
			}
		}

		// Compact consumers left in ascending X without crossing producers or obstacles.
		void CompactColumns(FCellGraph& G, const TArray<FLane>& Lanes)
		{
			struct FPlacedRect
			{
				int32 Left = 0;
				int32 Right = 0;
				int32 Top = 0;
				int32 Bottom = 0;
				bool bBoxed = false;
			};
			const auto HClear = [](bool bBoxedA, bool bBoxedB)
			{
				return HorizontalGap + (bBoxedA ? BoxSideInflation : 0) + (bBoxedB ? BoxSideInflation : 0);
			};

			TArray<FPlacedRect> Fixed;
			for (const FCell& Cell : G.Cells)
			{
				if (Cell.bPinned)
				{
					Fixed.Add(FPlacedRect{Cell.Position.X, Cell.Position.X + Cell.W,
						Cell.Position.Y, Cell.Position.Y + Cell.H, Cell.bBoxed});
				}
			}

			TArray<FPlacedRect> CellRect;
			CellRect.SetNum(G.Cells.Num());
			TArray<int32> Order;
			for (int32 CellIndex = 0; CellIndex < G.Cells.Num(); ++CellIndex)
			{
				const FCell& Cell = G.Cells[CellIndex];
				if (!Cell.bPlaced)
				{
					continue;
				}
				CellRect[CellIndex] = FPlacedRect{Cell.Position.X, Cell.Position.X + Cell.W,
					Cell.Position.Y, Cell.Position.Y + Cell.H, Cell.bBoxed};
				Order.Add(CellIndex);
			}
			Order.Sort([&CellRect, &G](int32 A, int32 B)
			{
				if (CellRect[A].Left != CellRect[B].Left) { return CellRect[A].Left < CellRect[B].Left; }
				return G.Cells[A].DocIndex < G.Cells[B].DocIndex;
			});

			// Preserve body clearance during slides or box containment may change on the next read.
			const auto RowsClash = [](const FPlacedRect& A, const FPlacedRect& B)
			{
				const int32 Margin = FMath::Max(MarginFor(A.bBoxed), MarginFor(B.bBoxed));
				return A.Top < B.Bottom + Margin && B.Top < A.Bottom + Margin;
			};

			TArray<int32> Processed;
			for (const int32 CellIndex : Order)
			{
				FCell& Cell = G.Cells[CellIndex];
				FPlacedRect& Rect = CellRect[CellIndex];

				// Ignore cycle back-edges and leave unbounded cells in place.
				int32 Bound = 0;
				bool bBounded = false;
				for (const int32 EdgeIndex : G.IncomingByCell[CellIndex])
				{
					const FLayeredLayoutEdge& Edge = G.CellEdges[EdgeIndex];
					const FCell& Src = G.Cells[Edge.Src];
					if (!Src.bPinned && !Src.bPlaced)
					{
						continue;
					}
					const int32 SrcRight = Src.Position.X + Src.W;
					if (SrcRight <= Rect.Left)
					{
						Bound = FMath::Max(Bound, SrcRight + HClear(Src.bBoxed, Cell.bBoxed));
						bBounded = true;
					}
				}
				if (!bBounded || Bound >= Rect.Left)
				{
					Processed.Add(CellIndex);
					continue;
				}

				const int32 Width = Rect.Right - Rect.Left;
				int32 NewLeft = Bound;
				for (int32 Pass = 0; Pass <= Fixed.Num() + Processed.Num() + Lanes.Num(); ++Pass)
				{
					bool bMoved = false;
					const auto PushPast = [&NewLeft, &Rect, Width, &RowsClash, &HClear, &Cell, &bMoved](const FPlacedRect& Other)
					{
						const int32 Clear = HClear(Other.bBoxed, Cell.bBoxed);
						if (RowsClash(Other, Rect)
							&& NewLeft < Other.Right + Clear && Other.Left - Clear < NewLeft + Width)
						{
							NewLeft = Other.Right + Clear;
							bMoved = true;
						}
					};
					for (const FPlacedRect& Other : Fixed)
					{
						PushPast(Other);
					}
					for (const int32 Earlier : Processed)
					{
						PushPast(CellRect[Earlier]);
					}
					// Other wires are walls; a cell's own lane is exempt.
					for (const FLane& Lane : Lanes)
					{
						if (Lane.SrcCell != CellIndex && Lane.DstCell != CellIndex)
						{
							PushPast(FPlacedRect{Lane.MinX, Lane.MaxX, Lane.Top, Lane.Bottom, false});
						}
					}
					if (!bMoved)
					{
						break;
					}
				}

				if (NewLeft < Rect.Left)
				{
					const int32 Delta = NewLeft - Rect.Left;
					Cell.Position.X += Delta;
					Rect.Left += Delta;
					Rect.Right += Delta;
					for (FObstacle& Obstacle : G.Obstacles)
					{
						if (!Obstacle.bLane && Obstacle.OwnerCell == CellIndex)
						{
							Obstacle.MinX += Delta;
							Obstacle.MaxX += Delta;
						}
					}
				}
				Processed.Add(CellIndex);
			}
		}

		// Collapse composites, run flat placement, then restore member positions.
		void RunLayeredLayoutImpl(const TArray<FLayeredLayoutNode>& Nodes,
			const TArray<FLayeredLayoutEdge>& Edges, const TArray<bool>* ExternallyFed,
			const TArray<int32>* ClusterParents, TArray<FIntPoint>& OutPositions)
		{
			OutPositions.SetNum(Nodes.Num());
			for (int32 Index = 0; Index < Nodes.Num(); ++Index)
			{
				OutPositions[Index] = Nodes[Index].Position; // pinned entries echo; others overwritten
			}

			FCellGraph G(Nodes, Edges);
			BuildCells(G, ExternallyFed, ClusterParents);
			BuildCellEdges(G);
			AssignSlots(G);
			PlaceStacks(G);
			PullSlackRight(G);
			RelaxRows(G);
			const TArray<FLane> Lanes = BuildLanes(G);
			SweepOffLanes(G, Lanes);
			CompactColumns(G, Lanes);

			for (int32 Index = 0; Index < Nodes.Num(); ++Index)
			{
				if (!Nodes[Index].bPinned && G.CellOf[Index] != INDEX_NONE)
				{
					OutPositions[Index] = G.Cells[G.CellOf[Index]].Position + G.NodeLocal[Index];
				}
			}
		}
	}

	void RunLayeredLayout(
		const TArray<FLayeredLayoutNode>& Nodes,
		const TArray<FLayeredLayoutEdge>& Edges,
		TArray<FIntPoint>& OutPositions)
	{
		RunLayeredLayoutImpl(Nodes, Edges, /*ExternallyFed*/ nullptr, /*ClusterParents*/ nullptr, OutPositions);
	}

	void RunLayeredLayout(
		const TArray<FLayeredLayoutNode>& Nodes,
		const TArray<FLayeredLayoutEdge>& Edges,
		const TArray<int32>* ClusterParents,
		TArray<FIntPoint>& OutPositions)
	{
		const bool bAnyParent = ClusterParents
			&& ClusterParents->ContainsByPredicate([](int32 Parent) { return Parent != INDEX_NONE; });
		RunLayeredLayoutImpl(Nodes, Edges, /*ExternallyFed*/ nullptr,
			bAnyParent ? ClusterParents : nullptr, OutPositions);
	}

	void RunLayeredLayout(
		const TArray<FLayeredLayoutNode>& Nodes,
		const TArray<TPair<int32, int32>>& Edges,
		TArray<FIntPoint>& OutPositions)
	{
		TArray<FLayeredLayoutEdge> TypedEdges;
		TypedEdges.Reserve(Edges.Num());
		for (const TPair<int32, int32>& Edge : Edges)
		{
			FLayeredLayoutEdge& Typed = TypedEdges.AddDefaulted_GetRef();
			Typed.Src = Edge.Key;
			Typed.Dst = Edge.Value;
		}
		RunLayeredLayout(Nodes, TypedEdges, OutPositions);
	}

	namespace LayeredLayout
	{
		FIntPoint EstimateNodeSize(const FString& Title, int32 InputPinCount, int32 OutputPinCount,
			int32 MaxInputNameLen, int32 MaxOutputNameLen, const FDslSizeModel& Model)
		{
			// Normalize line endings before measuring title lines.
			const FString Normalized = Title
				.Replace(TEXT("\r\n"), TEXT("\n"), ESearchCase::CaseSensitive)
				.Replace(TEXT("\r"), TEXT("\n"), ESearchCase::CaseSensitive);
			int32 LongestLine = 0;
			int32 LineStart = 0;
			for (int32 Index = 0; Index <= Normalized.Len(); ++Index)
			{
				if (Index == Normalized.Len() || Normalized[Index] == TEXT('\n'))
				{
					LongestLine = FMath::Max(LongestLine, Index - LineStart);
					LineStart = Index + 1;
				}
			}
			int32 Width = FMath::Max(Model.NodeBaseW + Model.TitleCharW * LongestLine,
				Model.PinPairBaseW + Model.PinCharW * (MaxInputNameLen + MaxOutputNameLen));
			Width = FMath::Max(Model.NodeMinW, FMath::Min(Model.NodeMaxW, Width));
			const int32 Rows = FMath::Max(FMath::Max(InputPinCount, OutputPinCount), 1);
			const int32 Height = FMath::Max(Model.NodeMinH, Model.HeaderH + Model.PinRowH * Rows);
			return FIntPoint(Width, Height);
		}

		int32 EstimatedPinRowOffset(int32 RowIndex, const FDslSizeModel& Model)
		{
			return Model.HeaderH + Model.PinRowH * RowIndex + Model.PinRowH / 2;
		}

		FIntPoint PlaceCreatedNode(const TOptional<FIntPoint>& DeepestUpstream,
			int32 AnchorWidth, TConstArrayView<FIntPoint> Occupied)
		{
			int32 X = 0;
			int32 Y = 0;
			if (DeepestUpstream.IsSet())
			{
				// Clear the anchor body even when it is wider than the default stride.
				X = DeepestUpstream->X + FMath::Max(ColumnStride, AnchorWidth + HorizontalGap);
				Y = DeepestUpstream->Y;
			}
			else
			{
				// Without an anchor, start a fresh band below existing content.
				int32 MaxY = 0;
				for (const FIntPoint& Other : Occupied)
				{
					MaxY = FMath::Max(MaxY, Other.Y);
				}
				Y = MaxY + BandGap;
			}
			// Each occupied row can block at most two candidates, so this bound guarantees a free row.
			bool bCollides = true;
			for (int32 Step = 0; bCollides && Step <= 2 * Occupied.Num(); ++Step)
			{
				bCollides = false;
				for (const FIntPoint& Other : Occupied)
				{
					if (FMath::Abs(Other.X - X) < ColumnStride / 2
						&& FMath::Abs(Other.Y - Y) < RowStride)
					{
						bCollides = true;
						Y += RowStride;
						break;
					}
				}
			}
			return FIntPoint(X, Y);
		}

		int32 NearestClusterAncestor(int32 Start, int32 MaxHops,
			TFunctionRef<int32(int32)> GetParent, TFunctionRef<int32(int32)> GetCluster)
		{
			int32 Walk = GetParent(Start);
			for (int32 Hop = 0; Walk != INDEX_NONE && Hop < MaxHops; ++Hop)
			{
				const int32 Cluster = GetCluster(Walk);
				if (Cluster != INDEX_NONE)
				{
					return Cluster;
				}
				Walk = GetParent(Walk);
			}
			return INDEX_NONE;
		}
	}
}
