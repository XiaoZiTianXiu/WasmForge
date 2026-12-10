// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimNode/UAFAnimTreeGraphLayout.h"

#include "AnimNode/UAFAnimTreeEdGraphNode.h"
#include "AnimNode/UAFAnimTreeEdGraphOutputNode.h"
#include "AnimNode/UAFAnimTreeGraphTypes.h"
#include "Containers/BitArray.h"
#include "Containers/Map.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraphNode_Comment.h"
#include "Layout/SlateRect.h"
#include "UObject/UnrealType.h"

namespace UE::UAF::UncookedOnly::AnimTreeGraph::Layout
{
	namespace Private
	{
		/** Child nodes feeding Node, in pin order. */
		static void GatherChildNodes(const UEdGraphNode& Node, TArray<UUAFAnimTreeEdGraphNode*>& OutChildren)
		{
			OutChildren.Reset();

			for (const UEdGraphPin* Pin : Node.Pins)
			{
				if (Pin == nullptr || Pin->Direction != EGPD_Input || Pin->LinkedTo.IsEmpty())
				{
					continue;
				}

				if (const UEdGraphPin* LinkedPin = Pin->LinkedTo[0])
				{
					if (UUAFAnimTreeEdGraphNode* ChildNode = Cast<UUAFAnimTreeEdGraphNode>(LinkedPin->GetOwningNodeUnchecked()))
					{
						OutChildren.Add(ChildNode);
					}
				}
			}
		}

		// Rough metrics of an anim tree node widget, for EstimateNodeSize. SUAFAnimTreeGraphNode is the reference.
		static constexpr float EstimatedTitleHeight = 36.0f;
		static constexpr float EstimatedRowHeight = 26.0f;
		static constexpr float EstimatedBodyPadding = 16.0f;
		static constexpr float EstimatedCharWidth = 7.5f;
		static constexpr float EstimatedTitlePadding = 80.0f;
		static constexpr float EstimatedMinNodeWidth = 160.0f;

		/** Property meta tag that keeps a descriptor property on the node face even while the node is collapsed. */
		static const FName ShowOnNodeMetaName("ShowOnNode");

		/** Rows the node shows for its descriptor's properties, by the rules SUAFAnimTreeGraphNode uses for its inline rows. */
		static int32 CountInlinePropertyRows(const UUAFAnimTreeEdGraphNode& Node)
		{
			const UScriptStruct* DescStruct = Node.NodeData.GetScriptStruct();
			if (DescStruct == nullptr)
			{
				return 0;
			}

			const FName AssetPropertyName = Node.GetAssetPropertyName();
			int32 NumRows = 0;
			for (TFieldIterator<FProperty> PropertyIt(DescStruct); PropertyIt; ++PropertyIt)
			{
				const FProperty& Property = **PropertyIt;
				const bool bIsContainer = (Property.GetClass()->GetCastFlags() & (CASTCLASS_FArrayProperty | CASTCLASS_FSetProperty | CASTCLASS_FMapProperty)) != 0;
				const bool bIsInline = !bIsContainer
					&& Property.HasAnyPropertyFlags(CPF_Edit)
					&& !IsChildNodeEntryProperty(&Property)
					&& Property.GetFName() != AssetPropertyName;

				if (bIsInline && (Node.bPropertiesExpanded || Property.HasMetaData(ShowOnNodeMetaName)))
				{
					++NumRows;
				}
			}

			return NumRows;
		}

		/** The size provider to use for Request, which estimates when the request does not say. */
		static FGetNodeSize ResolveSizeProvider(const FLayoutRequest& Request)
		{
			return Request.GetNodeSize ? Request.GetNodeSize : MakeEstimatingSizeProvider();
		}

		/** What the layout worked out about one node before it committed any positions. */
		struct FPlacedNode
		{
			/** Distance from the root, which is the column the node lands in. */
			int32 Depth = 0;

			FVector2f Size = FVector2f::ZeroVector;

			/** False when Size is an estimate, which means the layout is worth running again once the node is drawn. */
			bool bMeasured = false;
		};

		struct FLayoutContext
		{
			TMap<UEdGraphNode*, FPlacedNode> PlacedNodes;

			/** Where node sizes come from. */
			FGetNodeSize GetNodeSize;
		};

		/**
		 * Places Node's subtree with the top of its band at Top, giving every node in it its Y. Returns the band's height.
		 *
		 * Each child subtree takes a contiguous band of rows sized to the whole subtree, and the next child starts below
		 * all of the previous child's band, so sibling subtrees never interleave. The node itself sits level with the top
		 * of its first child's band, so its first input pin runs straight across to what feeds it.
		 * 
		 */
		static float PlaceSubtree(UEdGraphNode& Node, int32 Depth, float Top, FLayoutContext& Context)
		{
			// A node reachable twice - fan-out is a compile error, but a migrated or pasted graph can contain it - keeps
			// its first placement and adds no height to the second parent's band.
			if (Context.PlacedNodes.Contains(&Node))
			{
				return 0.0f;
			}

			bool bMeasured = false;
			const FVector2f Size = Context.GetNodeSize(Node, bMeasured);
			Context.PlacedNodes.Add(&Node, FPlacedNode{ Depth, Size, bMeasured });

			TArray<UUAFAnimTreeEdGraphNode*> Children;
			GatherChildNodes(Node, Children);

			float ChildrenHeight = 0.0f;
			for (UUAFAnimTreeEdGraphNode* Child : Children)
			{
				const float ChildHeight = PlaceSubtree(*Child, Depth + 1, Top + ChildrenHeight, Context);
				if (ChildHeight > 0.0f)
				{
					ChildrenHeight += ChildHeight + RowGap;
				}
			}
			if (ChildrenHeight > 0.0f)
			{
				// The loop leaves a gap after the last band, which is clearance this band does not need to claim.
				ChildrenHeight -= RowGap;
			}

			Node.Modify();
			Node.NodePosY = FMath::RoundToInt(Top);

			// A node taller than everything feeding it is what sets its band's height, or the next sibling would overlap it.
			return FMath::Max(Size.Y, ChildrenHeight);
		}

		/**
		 * Gives every node its X, with each column's right edges aligned.
		 *
		 * Right edges because that is where the output pin sits, so poses always leave a column from the same line. A
		 * column is as wide as its widest node, which keeps one expanded node from spacing out the whole tree.
		 */
		static void PlaceColumns(const FLayoutContext& Context)
		{
			TMap<int32, float> ColumnWidths;
			int32 MaxDepth = 0;
			for (const TPair<UEdGraphNode*, FPlacedNode>& Placed : Context.PlacedNodes)
			{
				float& ColumnWidth = ColumnWidths.FindOrAdd(Placed.Value.Depth, 0.0f);
				ColumnWidth = FMath::Max(ColumnWidth, Placed.Value.Size.X);
				MaxDepth = FMath::Max(MaxDepth, Placed.Value.Depth);
			}

			// Depth grows leftwards: depth 0 is the root, on the right hand side of the tree.
			TArray<float> ColumnRightEdges;
			ColumnRightEdges.Reserve(MaxDepth + 1);

			float RightEdge = 0.0f;
			for (int32 Depth = 0; Depth <= MaxDepth; ++Depth)
			{
				ColumnRightEdges.Add(RightEdge);
				RightEdge -= ColumnWidths.FindRef(Depth) + ColumnGap;
			}

			for (const TPair<UEdGraphNode*, FPlacedNode>& Placed : Context.PlacedNodes)
			{
				Placed.Key->NodePosX = FMath::RoundToInt(ColumnRightEdges[Placed.Value.Depth] - Placed.Value.Size.X);
			}
		}

		/** Shifts every node the layout pass touched so Root ends up at the given position. */
		static void TranslateLayout(const FLayoutContext& Context, const UEdGraphNode& Root, int32 RootPosX, int32 RootPosY)
		{
			const int32 OffsetX = RootPosX - Root.NodePosX;
			const int32 OffsetY = RootPosY - Root.NodePosY;

			for (const TPair<UEdGraphNode*, FPlacedNode>& Placed : Context.PlacedNodes)
			{
				Placed.Key->NodePosX += OffsetX;
				Placed.Key->NodePosY += OffsetY;
			}
		}

		/** Where Node sits in graph space. A comment is sized by the user rather than by what it shows, so it has no estimate. */
		static FSlateRect GetNodeRect(const UEdGraphNode& Node, const FGetNodeSize& GetNodeSize)
		{
			FVector2f Size = Node.GetSize();
			if (!Node.IsA<UEdGraphNode_Comment>())
			{
				bool bMeasured = false;
				Size = GetNodeSize(Node, bMeasured);
			}

			const FVector2f TopLeft(static_cast<float>(Node.NodePosX), static_cast<float>(Node.NodePosY));
			return FSlateRect(TopLeft, TopLeft + Size);
		}

		/** Bounds around every node in Nodes that still exists, or false when none of them does. */
		static bool GetContentBounds(TConstArrayView<TWeakObjectPtr<UEdGraphNode>> Nodes, const FGetNodeSize& GetNodeSize, FSlateRect& OutBounds)
		{
			bool bHasContents = false;
			for (const TWeakObjectPtr<UEdGraphNode>& WeakNode : Nodes)
			{
				if (const UEdGraphNode* Node = WeakNode.Get())
				{
					const FSlateRect NodeRect = GetNodeRect(*Node, GetNodeSize);
					OutBounds = bHasContents ? OutBounds.Expand(NodeRect) : NodeRect;
					bHasContents = true;
				}
			}

			return bHasContents;
		}

		/**
		 * Records what each comment in Graph contains, by the rule SGraphNodeComment uses to pick the nodes that move with
		 * it: a node is inside when its whole rectangle is. Comments that contain nothing are left out.
		 *
		 * Ordered smallest first, so that a comment nested in another is refitted before the outer one measures it. A
		 * comment only holds comments earlier in that order, or two with the same rectangle would each hold the other.
		 */
		static TArray<FCommentFit> GatherCommentFitsImpl(const UEdGraph& Graph, const FGetNodeSize& GetNodeSize)
		{
			TArray<UEdGraphNode_Comment*> Comments;
			for (UEdGraphNode* Node : Graph.Nodes)
			{
				if (UEdGraphNode_Comment* Comment = Cast<UEdGraphNode_Comment>(Node))
				{
					Comments.Add(Comment);
				}
			}

			Comments.StableSort([](const UEdGraphNode_Comment& A, const UEdGraphNode_Comment& B)
				{
					return static_cast<int64>(A.NodeWidth) * A.NodeHeight < static_cast<int64>(B.NodeWidth) * B.NodeHeight;
				});

			TArray<FCommentFit> Fits;
			for (int32 CommentIndex = 0; CommentIndex < Comments.Num(); ++CommentIndex)
			{
				UEdGraphNode_Comment* Comment = Comments[CommentIndex];
				const FSlateRect CommentRect = GetNodeRect(*Comment, GetNodeSize);

				FCommentFit Fit;
				Fit.Comment = Comment;

				for (UEdGraphNode* Node : Graph.Nodes)
				{
					if (Node != nullptr && !Node->IsA<UEdGraphNode_Comment>() && FSlateRect::IsRectangleContained(CommentRect, GetNodeRect(*Node, GetNodeSize)))
					{
						Fit.Contents.Add(Node);
					}
				}

				for (int32 InnerIndex = 0; InnerIndex < CommentIndex; ++InnerIndex)
				{
					if (FSlateRect::IsRectangleContained(CommentRect, GetNodeRect(*Comments[InnerIndex], GetNodeSize)))
					{
						Fit.Contents.Add(Comments[InnerIndex]);
					}
				}

				FSlateRect ContentBounds;
				if (GetContentBounds(Fit.Contents, GetNodeSize, ContentBounds))
				{
					Fit.Margins = FMargin(
						ContentBounds.Left - CommentRect.Left,
						ContentBounds.Top - CommentRect.Top,
						CommentRect.Right - ContentBounds.Right,
						CommentRect.Bottom - ContentBounds.Bottom);

					Fits.Add(MoveTemp(Fit));
				}
			}

			return Fits;
		}

		/**
		 * Fits each comment back around the nodes it held when GatherCommentFits ran, with the margins it had then.
		 * A comment whose contents did not move comes out where it already was, and is left untouched.
		 */
		static void ApplyCommentFits(TConstArrayView<FCommentFit> Fits, const FGetNodeSize& GetNodeSize)
		{
			for (const FCommentFit& Fit : Fits)
			{
				UEdGraphNode_Comment* Comment = Fit.Comment.Get();
				FSlateRect ContentBounds;
				if (Comment == nullptr || !GetContentBounds(Fit.Contents, GetNodeSize, ContentBounds))
				{
					continue;
				}

				const int32 PosX = FMath::RoundToInt(ContentBounds.Left - Fit.Margins.Left);
				const int32 PosY = FMath::RoundToInt(ContentBounds.Top - Fit.Margins.Top);
				const int32 Width = FMath::RoundToInt(ContentBounds.Right + Fit.Margins.Right) - PosX;
				const int32 Height = FMath::RoundToInt(ContentBounds.Bottom + Fit.Margins.Bottom) - PosY;

				if (PosX == Comment->NodePosX && PosY == Comment->NodePosY && Width == Comment->NodeWidth && Height == Comment->NodeHeight)
				{
					continue;
				}

				Comment->Modify();
				Comment->NodePosX = PosX;
				Comment->NodePosY = PosY;
				Comment->NodeWidth = Width;
				// No notify: SUAFAnimTreeGraphNodeComment picks the new size up itself, where a graph notification would
				// purge every node widget, including the ones whose measurements the layout may still be waiting on.
				Comment->NodeHeight = Height;
			}
		}

		/** Nodes the layout did not place that have to stay together, so they move as one or not at all. */
		struct FNodeBlock
		{
			TArray<UEdGraphNode*> Nodes;

			/** Comments holding nodes of this block and no others, which move with it. */
			TArray<const UEdGraphNode_Comment*> Comments;

			/**
			 * Linked to a node the layout placed, or in a comment with one. Moving it would pull it away from the tree the
			 * layout just arranged, so it stays where it is even if that leaves it covered.
			 */
			bool bAnchored = false;
		};

		/**
		 * Splits the nodes the layout did not place into blocks: nodes linked to one another belong together, and so do
		 * nodes in the same comment, by what the comments held before the layout.
		 */
		static TArray<FNodeBlock> GatherNodeBlocks(const UEdGraph& Graph, const FLayoutContext& Context, TConstArrayView<FCommentFit> CommentFits)
		{
			auto IsPlaced = [&Context](const UEdGraphNode* Node)
				{
					return Context.PlacedNodes.Contains(const_cast<UEdGraphNode*>(Node));
				};

			TArray<UEdGraphNode*> Nodes;
			TMap<const UEdGraphNode*, int32> NodeIndices;
			for (UEdGraphNode* Node : Graph.Nodes)
			{
				if (Node != nullptr && !Node->IsA<UEdGraphNode_Comment>() && !IsPlaced(Node))
				{
					NodeIndices.Add(Node, Nodes.Add(Node));
				}
			}

			// Union-find over Nodes
			TArray<int32> Parents;
			Parents.SetNumUninitialized(Nodes.Num());
			for (int32 Index = 0; Index < Parents.Num(); ++Index)
			{
				Parents[Index] = Index;
			}
			auto FindRoot = [&Parents](int32 Index)
				{
					while (Parents[Index] != Index)
					{
						Parents[Index] = Parents[Parents[Index]];
						Index = Parents[Index];
					}
					return Index;
				};
			auto Join = [&Parents, &FindRoot](int32 A, int32 B)
				{
					Parents[FindRoot(A)] = FindRoot(B);
				};

			TBitArray<> Anchored(false, Nodes.Num());

			for (int32 Index = 0; Index < Nodes.Num(); ++Index)
			{
				for (const UEdGraphPin* Pin : Nodes[Index]->Pins)
				{
					if (Pin == nullptr)
					{
						continue;
					}

					for (const UEdGraphPin* LinkedPin : Pin->LinkedTo)
					{
						const UEdGraphNode* LinkedNode = LinkedPin != nullptr ? LinkedPin->GetOwningNodeUnchecked() : nullptr;
						if (const int32* LinkedIndex = NodeIndices.Find(LinkedNode))
						{
							Join(Index, *LinkedIndex);
						}
						else if (LinkedNode != nullptr && IsPlaced(LinkedNode))
						{
							Anchored[Index] = true;
						}
					}
				}
			}

			// The comments' own contents, without the comments nested in them: a nested comment's nodes are in the outer
			// comment too, since containment is by rectangle
			auto ForEachNodeInComment = [](const FCommentFit& Fit, TFunctionRef<void(const UEdGraphNode&)> Visit)
				{
					for (const TWeakObjectPtr<UEdGraphNode>& WeakNode : Fit.Contents)
					{
						if (const UEdGraphNode* Node = WeakNode.Get(); Node != nullptr && !Node->IsA<UEdGraphNode_Comment>())
						{
							Visit(*Node);
						}
					}
				};

			for (const FCommentFit& Fit : CommentFits)
			{
				int32 FirstIndex = INDEX_NONE;
				bool bHoldsPlacedNode = false;
				ForEachNodeInComment(Fit, [&](const UEdGraphNode& Node)
					{
						if (const int32* NodeIndex = NodeIndices.Find(&Node))
						{
							if (FirstIndex == INDEX_NONE)
							{
								FirstIndex = *NodeIndex;
							}
							else
							{
								Join(*NodeIndex, FirstIndex);
							}
						}
						else if (IsPlaced(&Node))
						{
							bHoldsPlacedNode = true;
						}
					});

				if (bHoldsPlacedNode && FirstIndex != INDEX_NONE)
				{
					Anchored[FirstIndex] = true;
				}
			}

			TArray<FNodeBlock> Blocks;
			TMap<int32, int32> BlockIndexByRoot;
			for (int32 Index = 0; Index < Nodes.Num(); ++Index)
			{
				const int32 Root = FindRoot(Index);
				int32 BlockIndex = INDEX_NONE;
				if (const int32* FoundBlockIndex = BlockIndexByRoot.Find(Root))
				{
					BlockIndex = *FoundBlockIndex;
				}
				else
				{
					BlockIndex = Blocks.AddDefaulted();
					BlockIndexByRoot.Add(Root, BlockIndex);
				}

				Blocks[BlockIndex].Nodes.Add(Nodes[Index]);
				Blocks[BlockIndex].bAnchored |= Anchored[Index];
			}

			// A comment whose nodes all fell in one block moves with it. One holding a placed node anchored its block above.
			for (const FCommentFit& Fit : CommentFits)
			{
				const UEdGraphNode_Comment* Comment = Fit.Comment.Get();
				int32 Root = INDEX_NONE;
				bool bAllInOneBlock = true;
				ForEachNodeInComment(Fit, [&](const UEdGraphNode& Node)
					{
						const int32* NodeIndex = NodeIndices.Find(&Node);
						const int32 NodeRoot = NodeIndex != nullptr ? FindRoot(*NodeIndex) : INDEX_NONE;
						bAllInOneBlock &= NodeRoot != INDEX_NONE && (Root == INDEX_NONE || Root == NodeRoot);
						Root = NodeRoot;
					});

				if (Comment != nullptr && Root != INDEX_NONE && bAllInOneBlock)
				{
					Blocks[BlockIndexByRoot.FindChecked(Root)].Comments.Add(Comment);
				}
			}

			return Blocks;
		}

		/**
		 * Moves nodes the layout did not place - a disconnected node, or a tree of its own - up out from under the ones it
		 * did, so a layout never leaves a node hidden.
		 *
		 * Nodes move in the blocks GatherNodeBlocks makes, each by one distance, so a subtree or a comment group keeps its
		 * shape. A block linked to the laid-out nodes, or sharing a comment with them, stays where it is: it is part of the
		 * tree being arranged, and lifting it on its own would split that tree.
		 *
		 * Only a block that the placed nodes now overlap moves, its comments counted as part of it so that a comment does
		 * not end up holding laid-out nodes; blocks that already overlapped each other are left alone. Each goes straight
		 * up until clear, keeping RowGap from whatever it settles above. The lowest go first, so blocks that were stacked
		 * keep their order.
		 */
		static void MoveCoveredNodes(const UEdGraph& Graph, const FLayoutContext& Context, TConstArrayView<FCommentFit> CommentFits)
		{
			TArray<FSlateRect> PlacedRects;
			PlacedRects.Reserve(Context.PlacedNodes.Num());
			for (const TPair<UEdGraphNode*, FPlacedNode>& Placed : Context.PlacedNodes)
			{
				PlacedRects.Add(GetNodeRect(*Placed.Key, Context.GetNodeSize));
			}

			auto FindOverlap = [](const FSlateRect& Rect, TConstArrayView<FSlateRect> Others) -> const FSlateRect*
				{
					for (const FSlateRect& Other : Others)
					{
						if (FSlateRect::DoRectanglesIntersect(Rect, Other))
						{
							return &Other;
						}
					}
					return nullptr;
				};

			TArray<FNodeBlock> Blocks = GatherNodeBlocks(Graph, Context, CommentFits);

			// What a moving block has to clear. Its nodes clear every node. Its comments clear the laid-out nodes and the
			// blocks that moved before it, but not nodes that stayed put, since a comment overlapping those is how the
			// graph already looked. Moved blocks join both once they have settled, and not before, or one would make room
			// for where another sat before it moved.
			TArray<FSlateRect> NodeObstacles = PlacedRects;
			TArray<FSlateRect> CommentObstacles = PlacedRects;

			struct FCoveredBlock
			{
				const FNodeBlock* Block = nullptr;
				TArray<FSlateRect> NodeRects;
				TArray<FSlateRect> CommentRects;
				float Bottom = TNumericLimits<float>::Lowest();
			};
			TArray<FCoveredBlock> Covered;

			for (const FNodeBlock& Block : Blocks)
			{
				FCoveredBlock Candidate;
				Candidate.Block = &Block;
				for (const UEdGraphNode* Node : Block.Nodes)
				{
					const FSlateRect& NodeRect = Candidate.NodeRects.Add_GetRef(GetNodeRect(*Node, Context.GetNodeSize));
					Candidate.Bottom = FMath::Max(Candidate.Bottom, NodeRect.Bottom);
				}
				for (const UEdGraphNode_Comment* Comment : Block.Comments)
				{
					Candidate.CommentRects.Add(GetNodeRect(*Comment, Context.GetNodeSize));
				}

				const bool bIsCovered = !Block.bAnchored
					&& (Candidate.NodeRects.ContainsByPredicate([&](const FSlateRect& Rect) { return FindOverlap(Rect, PlacedRects) != nullptr; })
						|| Candidate.CommentRects.ContainsByPredicate([&](const FSlateRect& Rect) { return FindOverlap(Rect, PlacedRects) != nullptr; }));

				if (bIsCovered)
				{
					Covered.Add(MoveTemp(Candidate));
				}
				else
				{
					NodeObstacles.Append(Candidate.NodeRects);
				}
			}

			Covered.Sort([](const FCoveredBlock& A, const FCoveredBlock& B) { return A.Bottom > B.Bottom; });

			for (const FCoveredBlock& Entry : Covered)
			{
				// Each step lifts the block so that one of its rectangles clears one obstacle, and it never comes back down,
				// so this ends within one step per pair of them.
				float Lift = 0.0f;
				for (;;)
				{
					const FSlateRect* Blocker = nullptr;
					float BlockedBottom = 0.0f;
					auto FindBlocker = [&](TConstArrayView<FSlateRect> Rects, TConstArrayView<FSlateRect> Obstacles)
						{
							for (const FSlateRect& Rect : Rects)
							{
								const FSlateRect Lifted = Rect.OffsetBy(FVector2f(0.0f, Lift));
								if (const FSlateRect* Overlap = FindOverlap(Lifted, Obstacles))
								{
									Blocker = Overlap;
									BlockedBottom = Lifted.Bottom;
									return true;
								}
							}
							return false;
						};

					if (!FindBlocker(Entry.NodeRects, NodeObstacles) && !FindBlocker(Entry.CommentRects, CommentObstacles))
					{
						break;
					}

					Lift += Blocker->Top - RowGap - BlockedBottom;
				}

				// The same whole number of units for every node keeps the block's shape. Rounded down, which is up, so the
				// gap above the blocker is never eaten into. The comments follow when ApplyCommentFits refits them.
				const int32 Delta = FMath::FloorToInt(Lift);
				for (UEdGraphNode* Node : Entry.Block->Nodes)
				{
					Node->Modify();
					Node->NodePosY += Delta;

					const FSlateRect MovedRect = GetNodeRect(*Node, Context.GetNodeSize);
					NodeObstacles.Add(MovedRect);
					CommentObstacles.Add(MovedRect);
				}
			}
		}
	}

	FVector2f EstimateNodeSize(const UEdGraphNode& Node)
	{
		using namespace Private;

		if (Node.IsA<UEdGraphNode_Comment>())
		{
			return Node.GetSize();
		}

		int32 NumInputPins = 0;
		bool bHasOutputPin = false;
		for (const UEdGraphPin* Pin : Node.Pins)
		{
			if (Pin != nullptr && !Pin->bHidden)
			{
				NumInputPins += Pin->Direction == EGPD_Input ? 1 : 0;
				bHasOutputPin |= Pin->Direction == EGPD_Output;
			}
		}

		// Pins sit in rows beside each other, inputs on the left and the output on the right, so the taller column counts
		int32 NumRows = FMath::Max(NumInputPins, bHasOutputPin ? 1 : 0);
		float Width = EstimatedMinNodeWidth;

		if (const UUAFAnimTreeEdGraphNode* AnimNode = Cast<UUAFAnimTreeEdGraphNode>(&Node))
		{
			const int32 NumPropertyRows = CountInlinePropertyRows(*AnimNode);
			NumRows += NumPropertyRows + (AnimNode->ShowAssetWidget() ? 1 : 0);

			// Property rows hold a name and a value widget side by side, which takes the width of a typical node
			if (NumPropertyRows > 0)
			{
				Width = FMath::Max(Width, EstimatedNodeWidth);
			}
		}

		const float TitleWidth = Node.GetNodeTitle(ENodeTitleType::FullTitle).ToString().Len() * EstimatedCharWidth + EstimatedTitlePadding;
		Width = FMath::Max(Width, TitleWidth);

		const float Height = EstimatedTitleHeight + NumRows * EstimatedRowHeight + EstimatedBodyPadding;
		return FVector2f(FMath::CeilToFloat(Width), FMath::CeilToFloat(Height));
	}

	FGetNodeSize MakeEstimatingSizeProvider()
	{
		return [](const UEdGraphNode& Node, bool& bOutMeasured)
		{
			bOutMeasured = false;
			return EstimateNodeSize(Node);
		};
	}

	FSlateRect GetNodeBounds(const UEdGraphNode& Node, const FGetNodeSize& GetNodeSize)
	{
		return Private::GetNodeRect(Node, GetNodeSize ? GetNodeSize : MakeEstimatingSizeProvider());
	}

	bool GetNodesBounds(TConstArrayView<TWeakObjectPtr<UEdGraphNode>> Nodes, const FGetNodeSize& GetNodeSize, FSlateRect& OutBounds)
	{
		return Private::GetContentBounds(Nodes, GetNodeSize ? GetNodeSize : MakeEstimatingSizeProvider(), OutBounds);
	}

	TArray<FCommentFit> GatherCommentFits(const UEdGraph& Graph, const FGetNodeSize& GetNodeSize)
	{
		return Private::GatherCommentFitsImpl(Graph, GetNodeSize ? GetNodeSize : MakeEstimatingSizeProvider());
	}

	bool LayoutFrom(UEdGraphNode& Root, const FLayoutRequest& Request)
	{
		using namespace Private;

		const int32 RootPosX = Root.NodePosX;
		const int32 RootPosY = Root.NodePosY;

		FLayoutContext Context;
		Context.GetNodeSize = ResolveSizeProvider(Request);

		PlaceSubtree(Root, 0, /*Top*/ 0.0f, Context);
		PlaceColumns(Context);
		TranslateLayout(Context, Root, RootPosX, RootPosY);

		// Covered nodes move first, so a comment holding one follows it
		const UEdGraph* Graph = Root.GetGraph();
		if (Request.bMoveCoveredNodes && Graph != nullptr)
		{
			MoveCoveredNodes(*Graph, Context, Request.CommentFits);
		}

		ApplyCommentFits(Request.CommentFits, Context.GetNodeSize);

		for (const TPair<UEdGraphNode*, FPlacedNode>& Placed : Context.PlacedNodes)
		{
			if (!Placed.Value.bMeasured)
			{
				return false;
			}
		}

		return true;
	}
}
