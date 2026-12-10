// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Vendored copy of BlueprintDslLayout.cpp from the GraphDsl plugin.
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
#include "LayeredBlueprintLayout.h"

#include "LayeredBlueprintLayoutShared.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNode.h"
#include "LayeredBlueprintLayoutOps.h"
#include "LayeredGraphLayout.h"
#include "LayeredGraphLayoutLibrary.h"

namespace UE::EditorToolset::BlueprintLayout
{
	namespace
	{
		// Exec edges dominate rows so the main execution chain stays straight.
		constexpr int32 ExecRowWeight = 100;

		struct FLayoutEdgeModel
		{
			int32 Src = 0;
			int32 Dst = 0;
			int32 Weight = 1;
			int32 SrcOffset = 0;
			int32 DstOffset = 0;
		};

		struct FGraphModel
		{
			TArray<UEdGraphNode*> Nodes;
			TArray<FEditorToolsetLayoutNodeInfo> Infos;
			TArray<FIntPoint> Sizes;
			TMap<FString, int32> IndexOf;
			TArray<FLayoutEdgeModel> Edges;
			TArray<int32> Degree;

			void Build(FEditorToolsetLayoutOps& Ops, UEdGraph* Graph)
			{
				TSet<UEdGraphNode*> BoxSet;
				for (UEdGraphNode* Box : Ops.ListCommentBoxes(Graph))
				{
					BoxSet.Add(Box);
				}
				for (UEdGraphNode* Node : Ops.GetNodes(Graph))
				{
					if (!BoxSet.Contains(Node))
					{
						Nodes.Add(Node);
					}
				}
				for (UEdGraphNode* Node : Nodes)
				{
					Infos.Add(Ops.GetNodeInfo(Node));
				}
				for (int32 Index = 0; Index < Nodes.Num(); ++Index)
				{
					const FEditorToolsetLayoutNodeInfo& Info = Infos[Index];
					int32 MaxIn = 0;
					for (const FEditorToolsetLayoutPinInfo& Pin : Info.InputPins)
					{
						MaxIn = FMath::Max(MaxIn, Pin.Name.Len());
					}
					int32 MaxOut = 0;
					for (const FEditorToolsetLayoutPinInfo& Pin : Info.OutputPins)
					{
						MaxOut = FMath::Max(MaxOut, Pin.Name.Len());
					}
					Sizes.Add(LayeredLayout::EstimateNodeSize(Info.Title, Info.InputPins.Num(), Info.OutputPins.Num(), MaxIn, MaxOut));
					IndexOf.Add(Nodes[Index]->GetPathName(), Index);
				}
				Degree.SetNumZeroed(Nodes.Num());
				// Walking source output pins sees every live link exactly once.
				for (int32 Src = 0; Src < Infos.Num(); ++Src)
				{
					const FEditorToolsetLayoutNodeInfo& Info = Infos[Src];
					for (int32 OutRow = 0; OutRow < Info.OutputPins.Num(); ++OutRow)
					{
						const FEditorToolsetLayoutPinInfo& OutPin = Info.OutputPins[OutRow];
						const int32 Weight = IsExecPin(OutPin) ? ExecRowWeight : 1;
						for (const FEditorToolsetLayoutPinRef& Connected : OutPin.ConnectedPins)
						{
							if (!Connected.Node)
							{
								continue;
							}
							const int32* Dst = IndexOf.Find(Connected.Node->GetPathName());
							if (!Dst)
							{
								continue;
							}
							int32 DstRow = 0;
							for (int32 InRow = 0; InRow < Infos[*Dst].InputPins.Num(); ++InRow)
							{
								if (Infos[*Dst].InputPins[InRow].PinId.IndexId == Connected.IndexId)
								{
									DstRow = InRow;
									break;
								}
							}
							FLayoutEdgeModel Edge;
							Edge.Src = Src;
							Edge.Dst = *Dst;
							Edge.Weight = Weight;
							Edge.SrcOffset = LayeredLayout::EstimatedPinRowOffset(OutRow);
							Edge.DstOffset = LayeredLayout::EstimatedPinRowOffset(DstRow);
							Edges.Add(Edge);
							++Degree[Src];
							++Degree[*Dst];
						}
					}
				}
			}

			void Islands(TArray<TArray<int32>>& OutIslands, TArray<int32>& OutIslandOf) const
			{
				TArray<TArray<int32>> Neighbors;
				Neighbors.SetNum(Nodes.Num());
				for (const FLayoutEdgeModel& Edge : Edges)
				{
					Neighbors[Edge.Src].Add(Edge.Dst);
					Neighbors[Edge.Dst].Add(Edge.Src);
				}
				OutIslandOf.Init(INDEX_NONE, Nodes.Num());
				for (int32 Start = 0; Start < Nodes.Num(); ++Start)
				{
					if (OutIslandOf[Start] != INDEX_NONE)
					{
						continue;
					}
					const int32 IslandIndex = OutIslands.Num();
					TArray<int32> Queue;
					Queue.Add(Start);
					OutIslandOf[Start] = IslandIndex;
					TArray<int32> Members;
					while (!Queue.IsEmpty())
					{
						const int32 Index = Queue.Pop();
						Members.Add(Index);
						for (const int32 Neighbor : Neighbors[Index])
						{
							if (OutIslandOf[Neighbor] == INDEX_NONE)
							{
								OutIslandOf[Neighbor] = IslandIndex;
								Queue.Add(Neighbor);
							}
						}
					}
					Members.Sort();
					OutIslands.Add(MoveTemp(Members));
				}
			}
		};

		struct FBoxWithMembers
		{
			UEdGraphNode* Box = nullptr;
			TSet<int32> Members;
			TArray<UEdGraphNode*> MemberNodes;
			// Captured before movement; rectangle containment defines box nesting.
			FIntPoint Position = FIntPoint::ZeroValue;
			FIntPoint Size = FIntPoint::ZeroValue;
			int32 ParentIndex = INDEX_NONE;
			// Claimed members of this box and all descendants.
			TArray<UEdGraphNode*> TransitiveMemberNodes;
		};

		// Capture membership before movement; smaller boxes claim overlapping nodes first.
		// BEGIN DIV-cold-box-membership - the geometric fallback needs the node array to test containment
		TArray<FBoxWithMembers> BoxesWithMembers(FEditorToolsetLayoutOps& Ops, UEdGraph* Graph,
			const TMap<FString, int32>& IndexOf, TArrayView<UEdGraphNode* const> GraphNodes)
		// END DIV-cold-box-membership
		{
			TArray<UEdGraphNode*> Boxes = Ops.ListCommentBoxes(Graph);
			// Area order places children before parents; path breaks ties deterministically.
			TMap<UEdGraphNode*, FIntPoint> Positions;
			TMap<UEdGraphNode*, FIntPoint> Sizes;
			for (UEdGraphNode* Box : Boxes)
			{
				const FEditorToolsetLayoutCommentInfo Info = Ops.GetCommentInfo(Box);
				Positions.Add(Box, Info.Position);
				Sizes.Add(Box, Info.Size);
			}
			auto BoxArea = [&Sizes](UEdGraphNode* Box) -> int64
			{
				const FIntPoint Size = Sizes.FindChecked(Box);
				return int64(Size.X) * int64(Size.Y);
			};
			Boxes.Sort([&BoxArea](const UEdGraphNode& A, const UEdGraphNode& B)
			{
				UEdGraphNode* PtrA = &const_cast<UEdGraphNode&>(A);
				UEdGraphNode* PtrB = &const_cast<UEdGraphNode&>(B);
				const int64 AreaA = BoxArea(PtrA);
				const int64 AreaB = BoxArea(PtrB);
				if (AreaA != AreaB)
				{
					return AreaA < AreaB;
				}
				return FPlatformString::Strcmp(*PtrA->GetPathName(), *PtrB->GetPathName()) < 0;
			});
			TSet<UEdGraphNode*> BoxSet(Boxes);
			TSet<int32> Claimed;
			TArray<FBoxWithMembers> Result;
			for (UEdGraphNode* Box : Boxes)
			{
				FBoxWithMembers Entry;
				Entry.Box = Box;
				Entry.Position = Positions.FindChecked(Box);
				Entry.Size = Sizes.FindChecked(Box);
				// BEGIN DIV-cold-box-membership - registered membership is runtime-only editor state and is empty
				// on a freshly loaded asset, so fall back to the serialized rectangle. The fallback tests only
				// a node's origin (top-left) corner against the rect, not its full bounds, so a node whose
				// origin lies just inside a box but which visually overhangs it is still claimed.
				TArray<UEdGraphNode*> Registered = Ops.GetCommentInfo(Box).RegisteredMembers;
				if (Registered.IsEmpty())
				{
					Registered = NodesInBoxRect(Box, GraphNodes,
						[&BoxSet](const UEdGraphNode* Candidate) { return BoxSet.Contains(Candidate); });
				}
				for (UEdGraphNode* Node : Registered)
				// END DIV-cold-box-membership
				{
					if (BoxSet.Contains(Node))
					{
						continue; // defensive; the interface never registers comment nodes
					}
					const int32* Index = IndexOf.Find(Node->GetPathName());
					if (Index && !Claimed.Contains(*Index))
					{
						Entry.Members.Add(*Index);
						Entry.MemberNodes.Add(Node);
					}
				}
				Claimed.Append(Entry.Members);
				Result.Add(MoveTemp(Entry));
			}
			/** Rect-containment parents: the array is area-ascending, so the first later entry
			 *  whose rect contains this one is the smallest enclosure, i.e. the direct parent. */
			for (int32 I = 0; I < Result.Num(); ++I)
			{
				const FIntPoint Min = Result[I].Position;
				const FIntPoint Max = Min + Result[I].Size;
				for (int32 J = I + 1; J < Result.Num(); ++J)
				{
					const FIntPoint OuterMin = Result[J].Position;
					const FIntPoint OuterMax = OuterMin + Result[J].Size;
					if (OuterMin.X <= Min.X && OuterMin.Y <= Min.Y
						&& OuterMax.X >= Max.X && OuterMax.Y >= Max.Y)
					{
						Result[I].ParentIndex = J;
						break;
					}
				}
			}
			/** Transitive members fold child-first (ascending order guarantees children precede
			 *  their parent), so a parent's rebuild rect spans its whole subtree. */
			for (int32 I = 0; I < Result.Num(); ++I)
			{
				Result[I].TransitiveMemberNodes.Append(Result[I].MemberNodes);
				if (Result[I].ParentIndex != INDEX_NONE)
				{
					Result[Result[I].ParentIndex].TransitiveMemberNodes.Append(Result[I].TransitiveMemberNodes);
				}
			}
			return Result;
		}

		TMap<int32, FIntPoint> ComputeIsland(const FGraphModel& Model, const TArray<int32>& Members,
			const TArray<FBoxWithMembers>& Boxes, const TSet<int32>& PinnedIndices, FIntPoint PinnedFrameOffset)
		{
			TSet<int32> MemberSet(Members);
			TMap<int32, int32> LocalOf;
			for (int32 Local = 0; Local < Members.Num(); ++Local)
			{
				LocalOf.Add(Members[Local], Local);
			}

			TMap<int32, TPair<int32, bool>> ClusterOf;
			TArray<int32> BoxCluster; // per sorted-box index: its cluster in this island, or INDEX_NONE
			TArray<int32> ClusterParents;
			int32 NextCluster = 0;
			BoxCluster.Init(INDEX_NONE, Boxes.Num());
			for (int32 BoxIndex = 0; BoxIndex < Boxes.Num(); ++BoxIndex)
			{
				const FBoxWithMembers& Box = Boxes[BoxIndex];
				TArray<int32> Inside;
				for (const int32 Index : Box.Members)
				{
					if (MemberSet.Contains(Index))
					{
						Inside.Add(Index);
					}
				}
				if (!Inside.IsEmpty())
				{
					for (const int32 Index : Inside)
					{
						ClusterOf.Add(Index, TPair<int32, bool>(NextCluster, true));
					}
					BoxCluster[BoxIndex] = NextCluster;
					ClusterParents.Add(INDEX_NONE);
					++NextCluster;
				}
			}
			/** Attach each box to the nearest ancestor with a cluster; memberless ancestors
			 *  are skipped. */
			for (int32 BoxIndex = 0; BoxIndex < Boxes.Num(); ++BoxIndex)
			{
				if (BoxCluster[BoxIndex] == INDEX_NONE)
				{
					continue;
				}
				ClusterParents[BoxCluster[BoxIndex]] = LayeredLayout::NearestClusterAncestor(
					BoxIndex, Boxes.Num(),
					[&Boxes](int32 Index) { return Boxes[Index].ParentIndex; },
					[&BoxCluster](int32 Index) { return BoxCluster[Index]; });
			}
			for (const int32 Index : Members)
			{
				if (!ClusterOf.Contains(Index))
				{
					ClusterOf.Add(Index, TPair<int32, bool>(NextCluster, false));
					ClusterParents.Add(INDEX_NONE);
					++NextCluster;
				}
			}

			TArray<FEditorToolsetLayoutNode> LayoutNodes;
			for (const int32 Index : Members)
			{
				FEditorToolsetLayoutNode Node;
				const TPair<int32, bool>& Cluster = ClusterOf.FindChecked(Index);
				Node.Cluster = Cluster.Key;
				Node.bBoxedCluster = Cluster.Value;
				Node.bLonely = Model.Degree[Index] == 0;
				Node.Size = Model.Sizes[Index];
				if (PinnedIndices.Contains(Index))
				{
					Node.bPinned = true;
					const FIntPoint Pos = Model.Infos[Index].Position;
					Node.Position = FIntPoint(Pos.X - PinnedFrameOffset.X, Pos.Y - PinnedFrameOffset.Y);
				}
				LayoutNodes.Add(Node);
			}

			TArray<FEditorToolsetLayoutEdge> LayoutEdges;
			for (const FLayoutEdgeModel& Edge : Model.Edges)
			{
				if (MemberSet.Contains(Edge.Src) && MemberSet.Contains(Edge.Dst))
				{
					FEditorToolsetLayoutEdge LayoutEdge;
					LayoutEdge.Source = LocalOf.FindChecked(Edge.Src);
					LayoutEdge.Dest = LocalOf.FindChecked(Edge.Dst);
					LayoutEdge.RowWeight = Edge.Weight;
					LayoutEdge.SrcAnchorOffsetY = Edge.SrcOffset;
					LayoutEdge.DstAnchorOffsetY = Edge.DstOffset;
					LayoutEdges.Add(LayoutEdge);
				}
			}

			// BEGIN DIV-no-script-exposure - the layout library is a plain class here, not a reflected
			// UObject one, so the type name carries an F prefix.
			const TArray<FIntPoint> Positions = FEditorToolsetLayoutLibrary::RunLayeredLayoutNested(LayoutNodes, LayoutEdges, ClusterParents);
			// END DIV-no-script-exposure
			TMap<int32, FIntPoint> Result;
			for (int32 Local = 0; Local < Members.Num(); ++Local)
			{
				if (!PinnedIndices.Contains(Members[Local]))
				{
					Result.Add(Members[Local], Positions[Local]);
				}
			}
			return Result;
		}

		TOptional<int32> ApplyPositions(const FGraphModel& Model, const TMap<int32, FIntPoint>& LocalPositions, FIntPoint Offset)
		{
			TArray<int32> Indices;
			LocalPositions.GetKeys(Indices);
			Indices.Sort();
			TOptional<int32> Bottom;
			for (const int32 Index : Indices)
			{
				const FIntPoint Pos = LocalPositions.FindChecked(Index);
				UEdGraphNode* Node = Model.Nodes[Index];
				Node->Modify();
				Node->NodePosX = Pos.X + Offset.X;
				Node->NodePosY = Pos.Y + Offset.Y;
				const int32 NodeBottom = Pos.Y + Offset.Y + Model.Sizes[Index].Y;
				Bottom = Bottom.IsSet() ? FMath::Max(Bottom.GetValue(), NodeBottom) : NodeBottom;
			}
			return Bottom;
		}

		// Enforce strictly increasing Y across an island's entry nodes.
		void EnforceLeaderOrder(FEditorToolsetLayoutOps& Ops, const FGraphModel& Model, const TArray<int32>& Leaders, const TSet<int32>& PinnedIndices)
		{
			TOptional<int32> Previous;
			for (const int32 Index : Leaders)
			{
				if (PinnedIndices.Contains(Index))
				{
					continue;
				}
				UEdGraphNode* Node = Model.Nodes[Index];
				const FIntPoint Pos = Ops.GetNodeInfo(Node).Position;
				if (Previous.IsSet() && Pos.Y <= Previous.GetValue())
				{
					Node->Modify();
					Node->NodePosY = Previous.GetValue() + 1;
					Previous = Previous.GetValue() + 1;
				}
				else
				{
					Previous = Pos.Y;
				}
			}
		}

		// BEGIN DIV-rebuild-boxes-transaction - each box is removed before its replacement is known to
	// succeed, so a failure part-way leaves earlier boxes rebuilt and the failing one gone. That is
	// only survivable because every caller runs inside a transaction it cancels on failure -- see
	// UEditorToolsetBlueprintLayoutLibrary::ArrangeGraphLayered. A caller that does not is a bug.
	// Rebuild fully moved boxes child-first so parent rectangles retain nesting.
	// END DIV-rebuild-boxes-transaction
		bool RebuildBoxes(FEditorToolsetLayoutOps& Ops, UEdGraph* Graph, const TArray<FBoxWithMembers>& Boxes, const TSet<int32>& MovedIndices, FString& OutError)
		{
			TSet<int32> Rebuilt;
			// BEGIN DIV-nested-box-nesting - need each child's final comment-node pointer to expand an ancestor's rect around it later in this loop
			TArray<UEdGraphNode*> RebuiltNodes;
			RebuiltNodes.Init(nullptr, Boxes.Num());
			// END DIV-nested-box-nesting
			for (int32 BoxIndex = 0; BoxIndex < Boxes.Num(); ++BoxIndex)
			{
				const FBoxWithMembers& Box = Boxes[BoxIndex];
				if (!Box.Members.Difference(MovedIndices).IsEmpty())
				{
					continue;
				}
				if (Box.Members.IsEmpty())
				{
					/** A memberless box rebuilds only when a descendant just did; otherwise an
					 *  island-scoped or all-pinned layout would churn boxes in regions it
					 *  never touched. */
					bool bChildRebuilt = false;
					for (int32 Child = 0; Child < BoxIndex; ++Child)
					{
						if (Rebuilt.Contains(Child))
						{
							for (int32 Walk = Boxes[Child].ParentIndex; Walk != INDEX_NONE; Walk = Boxes[Walk].ParentIndex)
							{
								if (Walk == BoxIndex)
								{
									bChildRebuilt = true;
									break;
								}
							}
						}
						if (bChildRebuilt)
						{
							break;
						}
					}
					if (!bChildRebuilt)
					{
						continue;
					}
				}
				const FEditorToolsetLayoutCommentInfo Info = Ops.GetCommentInfo(Box.Box);
				if (!Info.bSuccess)
				{
					OutError = Info.Error;
					return false;
				}
				const FEditorToolsetLayoutOpResult Removed = Ops.RemoveCommentBox(Box.Box);
				if (!Removed.bSuccess)
				{
					OutError = Removed.Error;
					return false;
				}
				const FEditorToolsetLayoutNodeResult Added = Ops.AddCommentBox(Graph, Info.Text, Box.TransitiveMemberNodes);
				if (!Added.bSuccess)
				{
					OutError = Added.Error;
					return false;
				}
				// BEGIN DIV-nested-box-nesting - track the new node so an ancestor can expand around it once its own rect settles
				RebuiltNodes[BoxIndex] = Added.Node;
				// END DIV-nested-box-nesting
				const FEditorToolsetLayoutOpResult Colored = Ops.SetCommentColor(Added.Node, Info.Color);
				if (!Colored.bSuccess)
				{
					OutError = Colored.Error;
					return false;
				}
				const FEditorToolsetLayoutCommentInfo NewInfo = Ops.GetCommentInfo(Added.Node);
				if (NewInfo.bSuccess && Info.FontSize != NewInfo.FontSize)
				{
					const FEditorToolsetLayoutOpResult Sized = Ops.SetCommentFontSize(Added.Node, Info.FontSize);
					if (!Sized.bSuccess)
					{
						OutError = Sized.Error;
						return false;
					}
				}
				// BEGIN DIV-nested-box-nesting - AddCommentBox only measures UK2Node members, so a nested child comment box is
				// invisible to its parent's bounds; expand the parent here now that each already-rebuilt direct child's final
				// rect is known, keeping the fixed 50px padding on every side so the parent's title bar clears the child.
				constexpr int32 NestedBoxPadding = 50;
				int32 ParentMinX = Added.Node->NodePosX;
				int32 ParentMinY = Added.Node->NodePosY;
				int32 ParentMaxX = Added.Node->NodePosX + Added.Node->NodeWidth;
				int32 ParentMaxY = Added.Node->NodePosY + Added.Node->NodeHeight;
				bool bExpandedForChild = false;
				for (int32 Child = 0; Child < BoxIndex; ++Child)
				{
					if (Boxes[Child].ParentIndex != BoxIndex || !Rebuilt.Contains(Child))
					{
						continue;
					}
					UEdGraphNode* ChildNode = RebuiltNodes[Child];
					const int32 ChildMinX = ChildNode->NodePosX - NestedBoxPadding;
					const int32 ChildMinY = ChildNode->NodePosY - NestedBoxPadding;
					const int32 ChildMaxX = ChildNode->NodePosX + ChildNode->NodeWidth + NestedBoxPadding;
					const int32 ChildMaxY = ChildNode->NodePosY + ChildNode->NodeHeight + NestedBoxPadding;
					ParentMinX = FMath::Min(ParentMinX, ChildMinX);
					ParentMinY = FMath::Min(ParentMinY, ChildMinY);
					ParentMaxX = FMath::Max(ParentMaxX, ChildMaxX);
					ParentMaxY = FMath::Max(ParentMaxY, ChildMaxY);
					bExpandedForChild = true;
				}
				if (bExpandedForChild)
				{
					Added.Node->Modify();
					Added.Node->NodePosX = ParentMinX;
					Added.Node->NodePosY = ParentMinY;
					Added.Node->NodeWidth = ParentMaxX - ParentMinX;
					Added.Node->NodeHeight = ParentMaxY - ParentMinY;
				}
				// END DIV-nested-box-nesting
				Rebuilt.Add(BoxIndex);
			}
			return true;
		}
	}

	bool LayoutGraph(FEditorToolsetLayoutOps& Ops, UEdGraph* Graph,
		const TArray<UEdGraphNode*>& EntryNodesInBandOrder, const TSet<FString>& PinnedPaths,
		UEdGraphNode* RestrictIslandOf, const TOptional<FIntPoint>& AnchorPos, FString& OutError)
	{
		FGraphModel Model;
		Model.Build(Ops, Graph);
		TArray<TArray<int32>> Islands;
		TArray<int32> IslandOf;
		Model.Islands(Islands, IslandOf);
		// BEGIN DIV-cold-box-membership - pass the node array through for the geometric fallback
		const TArray<FBoxWithMembers> Boxes = BoxesWithMembers(Ops, Graph, Model.IndexOf, Model.Nodes);
		// END DIV-cold-box-membership
		TSet<int32> PinnedIndices;
		for (const FString& Path : PinnedPaths)
		{
			if (const int32* Index = Model.IndexOf.Find(Path))
			{
				PinnedIndices.Add(*Index);
			}
		}

		TArray<int32> EntryIndices;
		for (UEdGraphNode* Node : EntryNodesInBandOrder)
		{
			if (const int32* Index = Model.IndexOf.Find(Node->GetPathName()))
			{
				EntryIndices.Add(*Index);
			}
		}

		// One band per island: entry islands first in band order, leftover islands after.
		TArray<int32> BandIslands;
		TSet<int32> Seen;
		for (const int32 Index : EntryIndices)
		{
			const int32 Island = IslandOf[Index];
			if (!Seen.Contains(Island))
			{
				Seen.Add(Island);
				BandIslands.Add(Island);
			}
		}
		if (RestrictIslandOf)
		{
			const int32* Target = Model.IndexOf.Find(RestrictIslandOf->GetPathName());
			if (!Target)
			{
				return true; // the target node is not in the model: nothing to lay out
			}
			BandIslands = { IslandOf[*Target] };
		}
		else
		{
			for (int32 Island = 0; Island < Islands.Num(); ++Island)
			{
				if (!Seen.Contains(Island))
				{
					BandIslands.Add(Island);
				}
			}
		}

		TSet<int32> Moved;
		int32 BandY = 0;
		for (const int32 Island : BandIslands)
		{
			TArray<int32> Leaders;
			for (const int32 Index : EntryIndices)
			{
				if (IslandOf[Index] == Island)
				{
					Leaders.Add(Index);
				}
			}
			TArray<int32> Members = Leaders;
			for (const int32 Index : Islands[Island])
			{
				if (!Leaders.Contains(Index))
				{
					Members.Add(Index);
				}
			}
			bool bAllPinned = true;
			for (const int32 Index : Members)
			{
				bAllPinned &= PinnedIndices.Contains(Index);
			}
			if (bAllPinned)
			{
				continue; // nothing moves; leave its boxes alone too
			}
			Moved.Append(Members);
			if (RestrictIslandOf)
			{
				const TMap<int32, FIntPoint> Local = ComputeIsland(Model, Members, Boxes, PinnedIndices, FIntPoint(0, 0));
				const int32 Lead = Members[0];
				FIntPoint Offset(0, 0);
				if (AnchorPos.IsSet() && Local.Contains(Lead))
				{
					const FIntPoint LeadPos = Local.FindChecked(Lead);
					Offset = FIntPoint(AnchorPos->X - LeadPos.X, AnchorPos->Y - LeadPos.Y);
				}
				ApplyPositions(Model, Local, Offset);
			}
			else
			{
				const TMap<int32, FIntPoint> Local = ComputeIsland(Model, Members, Boxes, PinnedIndices, FIntPoint(0, BandY));
				const TOptional<int32> Bottom = ApplyPositions(Model, Local, FIntPoint(0, BandY));
				if (Leaders.Num() > 1)
				{
					EnforceLeaderOrder(Ops, Model, Leaders, PinnedIndices);
				}
				if (Bottom.IsSet())
				{
					BandY = Bottom.GetValue() + LayeredLayout::BandGap;
				}
			}
		}

		return RebuildBoxes(Ops, Graph, Boxes, Moved, OutError);
	}
}
