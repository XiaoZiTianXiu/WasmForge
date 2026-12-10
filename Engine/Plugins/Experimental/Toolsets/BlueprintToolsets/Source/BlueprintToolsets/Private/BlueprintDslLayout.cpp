// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BlueprintDslLayout.h"

#include "BlueprintDslShared.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNode.h"
#include "BlueprintDslOps.h"
#include "GraphDsl/GraphDslLayeredLayout.h"
#include "GraphDsl/GraphDslLayoutLibrary.h"

namespace UE::GraphDsl::BlueprintDsl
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
			TArray<FBlueprintDslNodeInfo> Infos;
			TArray<FIntPoint> Sizes;
			TMap<FString, int32> IndexOf;
			TArray<FLayoutEdgeModel> Edges;
			TArray<int32> Degree;

			void Build(FBlueprintDslOps& Ops, UEdGraph* Graph)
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
					const FBlueprintDslNodeInfo& Info = Infos[Index];
					int32 MaxIn = 0;
					for (const FBlueprintDslPinInfo& Pin : Info.InputPins)
					{
						MaxIn = FMath::Max(MaxIn, Pin.Name.Len());
					}
					int32 MaxOut = 0;
					for (const FBlueprintDslPinInfo& Pin : Info.OutputPins)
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
					const FBlueprintDslNodeInfo& Info = Infos[Src];
					for (int32 OutRow = 0; OutRow < Info.OutputPins.Num(); ++OutRow)
					{
						const FBlueprintDslPinInfo& OutPin = Info.OutputPins[OutRow];
						const int32 Weight = IsExecPin(OutPin) ? ExecRowWeight : 1;
						for (const FBlueprintDslPinRef& Connected : OutPin.ConnectedPins)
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
			/** The box's full registered set. Nesting derives from strict-superset registration:
			 *  the lower registers a parent box with its children's nodes too, while siblings stay
			 *  disjoint. Creation rects cannot define nesting - every DSL node spawns at the
			 *  origin, so sibling boxes wrap identical rects there. */
			TSet<int32> RegisteredMembers;
			TArray<UEdGraphNode*> RegisteredNodes;
			// Captured before movement; a nesting fallback for boxes with no registration.
			FIntPoint Position = FIntPoint::ZeroValue;
			FIntPoint Size = FIntPoint::ZeroValue;
			int32 ParentIndex = INDEX_NONE;
		};

		// Capture membership before movement; smaller boxes claim overlapping nodes first.
		TArray<FBoxWithMembers> BoxesWithMembers(FBlueprintDslOps& Ops, UEdGraph* Graph, const TMap<FString, int32>& IndexOf)
		{
			TArray<UEdGraphNode*> Boxes = Ops.ListCommentBoxes(Graph);
			TSet<UEdGraphNode*> BoxSet(Boxes);
			TMap<UEdGraphNode*, FIntPoint> Positions;
			TMap<UEdGraphNode*, FIntPoint> Sizes;
			TMap<UEdGraphNode*, TArray<UEdGraphNode*>> Registered;
			for (UEdGraphNode* Box : Boxes)
			{
				const FBlueprintDslCommentInfo Info = Ops.GetCommentInfo(Box);
				Positions.Add(Box, Info.Position);
				Sizes.Add(Box, Info.Size);
				TArray<UEdGraphNode*>& Nodes = Registered.Add(Box);
				for (UEdGraphNode* Node : Info.RegisteredMembers)
				{
					if (!BoxSet.Contains(Node)) // defensive; the interface never registers comment nodes
					{
						Nodes.Add(Node);
					}
				}
			}
			// Smaller registrations claim overlapping nodes first; path breaks ties. Nesting is computed below.
			Boxes.Sort([&Registered](const UEdGraphNode& A, const UEdGraphNode& B)
			{
				UEdGraphNode* PtrA = &const_cast<UEdGraphNode&>(A);
				UEdGraphNode* PtrB = &const_cast<UEdGraphNode&>(B);
				const int32 CountA = Registered.FindChecked(PtrA).Num();
				const int32 CountB = Registered.FindChecked(PtrB).Num();
				if (CountA != CountB)
				{
					return CountA < CountB;
				}
				return FPlatformString::Strcmp(*PtrA->GetPathName(), *PtrB->GetPathName()) < 0;
			});
			TSet<int32> Claimed;
			TArray<FBoxWithMembers> Result;
			for (UEdGraphNode* Box : Boxes)
			{
				FBoxWithMembers Entry;
				Entry.Box = Box;
				Entry.Position = Positions.FindChecked(Box);
				Entry.Size = Sizes.FindChecked(Box);
				Entry.RegisteredNodes = Registered.FindChecked(Box);
				for (UEdGraphNode* Node : Entry.RegisteredNodes)
				{
					if (const int32* Index = IndexOf.Find(Node->GetPathName()))
					{
						Entry.RegisteredMembers.Add(*Index);
						if (!Claimed.Contains(*Index))
						{
							Entry.Members.Add(*Index);
							Entry.MemberNodes.Add(Node);
						}
					}
				}
				Claimed.Append(Entry.Members);
				Result.Add(MoveTemp(Entry));
			}
			// Boxes with no registration (hand-authored in the editor) nest by their creation rects.
			TArray<TSet<const UEdGraphNode*>> RegisteredSets;
			TArray<FIntRect> Rects;
			for (const FBoxWithMembers& Entry : Result)
			{
				TSet<const UEdGraphNode*>& Set = RegisteredSets.AddDefaulted_GetRef();
				for (UEdGraphNode* Node : Entry.RegisteredNodes)
				{
					if (IndexOf.Contains(Node->GetPathName()))
					{
						Set.Add(Node);
					}
				}
				Rects.Add(FIntRect(Entry.Position, Entry.Position + Entry.Size));
			}
			const TArray<int32> Parents = CommentBoxParents(Boxes, RegisteredSets, Rects);
			for (int32 I = 0; I < Result.Num(); ++I)
			{
				Result[I].ParentIndex = Parents[I];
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

			// Each box is its own cluster, memberless boxes included, so nested boxes move as one block.
			TMap<int32, TPair<int32, bool>> ClusterOf;
			TArray<int32> ClusterParents;
			for (int32 BoxIndex = 0; BoxIndex < Boxes.Num(); ++BoxIndex)
			{
				for (const int32 Index : Boxes[BoxIndex].Members)
				{
					if (MemberSet.Contains(Index))
					{
						ClusterOf.Add(Index, TPair<int32, bool>(BoxIndex, true));
					}
				}
				ClusterParents.Add(Boxes[BoxIndex].ParentIndex);
			}
			int32 NextCluster = Boxes.Num();
			for (const int32 Index : Members)
			{
				if (!ClusterOf.Contains(Index))
				{
					ClusterOf.Add(Index, TPair<int32, bool>(NextCluster, false));
					ClusterParents.Add(INDEX_NONE);
					++NextCluster;
				}
			}

			TArray<FGraphDslLayoutNode> LayoutNodes;
			for (const int32 Index : Members)
			{
				FGraphDslLayoutNode Node;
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

			TArray<FGraphDslLayoutEdge> LayoutEdges;
			for (const FLayoutEdgeModel& Edge : Model.Edges)
			{
				if (MemberSet.Contains(Edge.Src) && MemberSet.Contains(Edge.Dst))
				{
					FGraphDslLayoutEdge LayoutEdge;
					LayoutEdge.Source = LocalOf.FindChecked(Edge.Src);
					LayoutEdge.Dest = LocalOf.FindChecked(Edge.Dst);
					LayoutEdge.RowWeight = Edge.Weight;
					LayoutEdge.SrcAnchorOffsetY = Edge.SrcOffset;
					LayoutEdge.DstAnchorOffsetY = Edge.DstOffset;
					LayoutEdges.Add(LayoutEdge);
				}
			}

			const TArray<FIntPoint> Positions = UGraphDslLayoutLibrary::RunLayeredLayoutNested(LayoutNodes, LayoutEdges, ClusterParents);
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
		void EnforceLeaderOrder(FBlueprintDslOps& Ops, const FGraphModel& Model, const TArray<int32>& Leaders, const TSet<int32>& PinnedIndices)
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

		// Rebuild fully moved boxes child-first so parent rectangles retain nesting.
		// Remove and re-add one box around ReAddNodes, keeping its text, color, and font size.
		bool RebuildOneBox(FBlueprintDslOps& Ops, UEdGraph* Graph, UEdGraphNode* Box,
			const TArray<UEdGraphNode*>& ReAddNodes, FString& OutError)
		{
			const FBlueprintDslCommentInfo Info = Ops.GetCommentInfo(Box);
			if (!Info.bSuccess)
			{
				OutError = Info.Error;
				return false;
			}
			const FBlueprintDslOpResult Removed = Ops.RemoveCommentBox(Box);
			if (!Removed.bSuccess)
			{
				OutError = Removed.Error;
				return false;
			}
			const FBlueprintDslNodeResult Added = Ops.AddCommentBox(Graph, Info.Text, ReAddNodes);
			if (!Added.bSuccess)
			{
				OutError = Added.Error;
				return false;
			}
			const FBlueprintDslOpResult Colored = Ops.SetCommentColor(Added.Node, Info.Color);
			if (!Colored.bSuccess)
			{
				OutError = Colored.Error;
				return false;
			}
			const FBlueprintDslCommentInfo NewInfo = Ops.GetCommentInfo(Added.Node);
			if (NewInfo.bSuccess && Info.FontSize != NewInfo.FontSize)
			{
				const FBlueprintDslOpResult Sized = Ops.SetCommentFontSize(Added.Node, Info.FontSize);
				if (!Sized.bSuccess)
				{
					OutError = Sized.Error;
					return false;
				}
			}
			return true;
		}

		bool RebuildBoxes(FBlueprintDslOps& Ops, UEdGraph* Graph, const TArray<FBoxWithMembers>& Boxes, const TSet<int32>& MovedIndices, FString& OutError)
		{
			/**
			 * Phase 1: registered boxes rebuild around exactly what they registered - a parent's
			 * set already spans its subtree, so the rebuild is registration-preserving. The gate
			 * is the full registered set (not the disjoint claims), so equal-registration twins
			 * both rebuild; boxes whose registration spans unmoved regions stay untouched so an
			 * island-scoped or all-pinned layout never churns boxes it did not move.
			 */
			TSet<int32> Rebuilt;
			for (int32 BoxIndex = 0; BoxIndex < Boxes.Num(); ++BoxIndex)
			{
				const FBoxWithMembers& Box = Boxes[BoxIndex];
				if (Box.RegisteredNodes.IsEmpty()
					|| !Box.RegisteredMembers.Difference(MovedIndices).IsEmpty())
				{
					continue;
				}
				if (!RebuildOneBox(Ops, Graph, Box.Box, Box.RegisteredNodes, OutError))
				{
					return false;
				}
				Rebuilt.Add(BoxIndex);
			}
			/**
			 * Phase 2: registration-less boxes (hand-authored in the editor) follow the registered
			 * boxes their drawn rect enclosed, rebuilding only when one of those just moved. A
			 * wrapper whose rect encloses no registered box keeps its rect verbatim.
			 */
			for (int32 BoxIndex = 0; BoxIndex < Boxes.Num(); ++BoxIndex)
			{
				const FBoxWithMembers& Box = Boxes[BoxIndex];
				if (!Box.RegisteredNodes.IsEmpty())
				{
					continue;
				}
				const FIntPoint Min = Box.Position;
				const FIntPoint Max = Min + Box.Size;
				TArray<UEdGraphNode*> ReAddNodes;
				bool bChildRebuilt = false;
				for (int32 Other = 0; Other < Boxes.Num(); ++Other)
				{
					const FBoxWithMembers& Inner = Boxes[Other];
					if (Other == BoxIndex || Inner.RegisteredNodes.IsEmpty())
					{
						continue;
					}
					const FIntPoint InnerMin = Inner.Position;
					const FIntPoint InnerMax = InnerMin + Inner.Size;
					if (Min.X <= InnerMin.X && Min.Y <= InnerMin.Y
						&& Max.X >= InnerMax.X && Max.Y >= InnerMax.Y)
					{
						ReAddNodes.Append(Inner.RegisteredNodes);
						bChildRebuilt |= Rebuilt.Contains(Other);
					}
				}
				if (!bChildRebuilt || ReAddNodes.IsEmpty())
				{
					continue;
				}
				if (!RebuildOneBox(Ops, Graph, Box.Box, ReAddNodes, OutError))
				{
					return false;
				}
			}
			return true;
		}
	}

	bool LayoutGraph(FBlueprintDslOps& Ops, UEdGraph* Graph,
		const TArray<UEdGraphNode*>& EntryNodesInBandOrder, const TSet<FString>& PinnedPaths,
		UEdGraphNode* RestrictIslandOf, const TOptional<FIntPoint>& AnchorPos, FString& OutError)
	{
		FGraphModel Model;
		Model.Build(Ops, Graph);
		TArray<TArray<int32>> Islands;
		TArray<int32> IslandOf;
		Model.Islands(Islands, IslandOf);
		const TArray<FBoxWithMembers> Boxes = BoxesWithMembers(Ops, Graph, Model.IndexOf);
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
