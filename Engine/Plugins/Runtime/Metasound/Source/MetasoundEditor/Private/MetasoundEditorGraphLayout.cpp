// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetasoundEditorGraphLayout.h"

#include "Containers/UnrealString.h"
#include "Math/NumericLimits.h"
#include "Math/UnrealMathUtility.h"
#include "MetasoundEditorGraphLayoutPrivate.h"
#include "MetasoundFrontendDocument.h"
#include "MetasoundFrontendDocumentBuilder.h"
#include "MetasoundFrontendNodeTemplateRegistry.h"
#include "NodeTemplates/MetasoundFrontendNodeTemplateInput.h"
#include "Templates/Function.h"

namespace Metasound::Editor::GraphLayout
{
	namespace Private
	{
		constexpr double ColumnGapPx = 100.0;
		constexpr double NodeGapPx = 40.0;

		// Offsets a source toward the row of the pin it feeds, so fan-in sources keep their pin order.
		constexpr double PinRowPx = 26.0;

		// Seeds the stacking order of nodes that feed nothing placed yet.
		constexpr double RowHeight = 200.0;

		// Comment box padding around its members. The top leaves room for the title bar.
		constexpr int32 CommentSidePad = 50;
		constexpr int32 CommentTitlePad = 70;
		constexpr int32 CommentBottomPad = 40;

		int64 Area(const FIntRect& Rect)
		{
			return static_cast<int64>(Rect.Width()) * static_cast<int64>(Rect.Height());
		}

		bool Contains(const FIntRect& Outer, const FIntRect& Inner)
		{
			return Outer.Min.X <= Inner.Min.X && Outer.Min.Y <= Inner.Min.Y
				&& Outer.Max.X >= Inner.Max.X && Outer.Max.Y >= Inner.Max.Y;
		}

		/** Comment membership and nesting from rectangles, since MetaSound comments store no member list. */
		struct FCommentGroups
		{
			// Comment index per node index; INDEX_NONE when the node sits in no box.
			TArray<int32> BoxOf;

			// Enclosing comment per comment; INDEX_NONE at the top level.
			TArray<int32> ParentOf;
		};

		/**
		 * A located drawn node belongs to the smallest box holding its top-left corner: node sizes here are
		 * estimates that run large, so a node drawn inside its box may not fit it on paper. A box nests in the
		 * smallest other box that contains it; identical rectangles nest by index so the chain cannot loop, the
		 * later one inside, and a node in both belongs to the later one.
		 */
		FCommentGroups GroupByComments(const FLayoutInput& Input)
		{
			FCommentGroups Groups;
			Groups.BoxOf.Init(INDEX_NONE, Input.Nodes.Num());
			Groups.ParentOf.Init(INDEX_NONE, Input.Comments.Num());

			TArray<FIntRect> Boxes;
			for (const FLayoutComment& Comment : Input.Comments)
			{
				Boxes.Emplace(Comment.Position, Comment.Position + Comment.Size);
			}

			for (int32 NodeIndex = 0; NodeIndex < Input.Nodes.Num(); ++NodeIndex)
			{
				const FLayoutNode& Node = Input.Nodes[NodeIndex];
				if (!Node.bDrawn || !Node.Location.IsSet())
				{
					continue;
				}
				const FIntRect Corner(Node.Location.GetValue(), Node.Location.GetValue());
				for (int32 BoxIndex = 0; BoxIndex < Boxes.Num(); ++BoxIndex)
				{
					const int32 Current = Groups.BoxOf[NodeIndex];
					if (Contains(Boxes[BoxIndex], Corner)
						&& (Current == INDEX_NONE || Area(Boxes[BoxIndex]) <= Area(Boxes[Current])))
					{
						Groups.BoxOf[NodeIndex] = BoxIndex;
					}
				}
			}

			for (int32 Inner = 0; Inner < Boxes.Num(); ++Inner)
			{
				for (int32 Outer = 0; Outer < Boxes.Num(); ++Outer)
				{
					if (Outer == Inner || !Contains(Boxes[Outer], Boxes[Inner]))
					{
						continue;
					}
					const int64 OuterArea = Area(Boxes[Outer]);
					const int64 InnerArea = Area(Boxes[Inner]);
					if (OuterArea < InnerArea || (OuterArea == InnerArea && Outer > Inner))
					{
						continue;
					}
					// Of two identical candidates the later one is closer, so three or more chain by index.
					const int32 Current = Groups.ParentOf[Inner];
					const int64 CurrentArea = Current == INDEX_NONE ? 0 : Area(Boxes[Current]);
					if (Current == INDEX_NONE || OuterArea < CurrentArea || (OuterArea == CurrentArea && Outer > Current))
					{
						Groups.ParentOf[Inner] = Outer;
					}
				}
			}
			return Groups;
		}

		/** A comment box already laid out on its own, positions relative to its top-left corner. */
		struct FBlock
		{
			FIntPoint Size = FIntPoint::ZeroValue;
			TMap<int32, FIntPoint> NodeOffsets;
			TMap<int32, FIntRect> BoxRects;
		};

		/** One thing a group arranges: a node, or a nested comment box standing in for its members. */
		struct FItem
		{
			int32 Node = INDEX_NONE;
			int32 Box = INDEX_NONE;
			double Width = 0.0;
			double Height = 0.0;
			bool bDrawn = true;
			bool bInput = false;
			bool bOutput = false;

			// Output-class nodes the item stands for: the node itself, or those inside a box, which then seeds
			// the walk in their pin order too.
			TArray<int32> Outputs;
		};

		/** A document edge between two items of one group. Offsets locate the node inside a block item. */
		struct FItemEdge
		{
			int32 FromItem = INDEX_NONE;
			int32 ToItem = INDEX_NONE;
			int32 ToPin = INDEX_NONE;
			double SourceOffsetY = 0.0;
			double SinkOffsetY = 0.0;
		};

		/**
		 * Assigns each item a column by connection depth, walking back from the outputs, then stacks every
		 * column by item height, each item lined up with the pin it feeds. Returns a top-left position per
		 * drawn item; hidden items take part in the walk only.
		 * Adapted from MaterialEditingLibrary::LayoutMaterialExpressions.
		 */
		TArray<TOptional<FIntPoint>> ArrangeItems(const FLayoutInput& Input, const TArray<FItem>& Items, const TArray<FItemEdge>& Edges)
		{
			const int32 NumItems = Items.Num();

			struct FSourceWithPin
			{
				int32 SourceItem = INDEX_NONE;
				double SinkKey = 0.0;
			};

			struct FSinkWithPin
			{
				int32 SinkItem = INDEX_NONE;
				double PinOffsetY = 0.0;
			};

			// Reverse adjacency, keyed by where the sink pin sits, so siblings are visited in pin order.
			// Without it a mixer's In 0 / In 1 / In 2 fan-in comes out shuffled.
			TArray<TArray<FSourceWithPin>> InputsOf;
			TArray<TArray<FSinkWithPin>> ConsumersOf;
			InputsOf.SetNum(NumItems);
			ConsumersOf.SetNum(NumItems);
			for (const FItemEdge& Edge : Edges)
			{
				const double PinOffsetY = Edge.SinkOffsetY + FMath::Max(0, Edge.ToPin) * PinRowPx - Edge.SourceOffsetY;
				ConsumersOf[Edge.FromItem].Add({ Edge.ToItem, PinOffsetY });

				// An unknown pin sorts last.
				const double SinkKey = Edge.ToPin == INDEX_NONE ? TNumericLimits<double>::Max() : Edge.SinkOffsetY + Edge.ToPin * PinRowPx;
				TArray<FSourceWithPin>& Sources = InputsOf[Edge.ToItem];
				if (FSourceWithPin* Existing = Sources.FindByPredicate(
					[&Edge](const FSourceWithPin& Source) { return Source.SourceItem == Edge.FromItem; }))
				{
					// Same source feeding this sink via several pins: keep the topmost.
					Existing->SinkKey = FMath::Min(Existing->SinkKey, SinkKey);
				}
				else
				{
					Sources.Add({ Edge.FromItem, SinkKey });
				}
			}
			for (TArray<FSourceWithPin>& Sources : InputsOf)
			{
				Sources.StableSort([](const FSourceWithPin& A, const FSourceWithPin& B) { return A.SinkKey < B.SinkKey; });
			}

			TArray<int32> Column;
			TArray<int32> Row;
			// First-visit order of the walk: output seed order, then pin order. Breaks ties when stacking a
			// column, since re-centering gives every output fed by one node the same row.
			TArray<int32> VisitOrder;
			TArray<bool> InProgress; // cycle guard
			Column.Init(-1, NumItems);
			Row.Init(0, NumItems);
			VisitOrder.Init(MAX_int32, NumItems);
			InProgress.Init(false, NumItems);
			int32 NextVisit = 0;

			TFunction<void(int32, int32, int32)> AssignDepth =
				[&AssignDepth, &InputsOf, &Column, &Row, &VisitOrder, &InProgress, &NextVisit](int32 Item, int32 InRow, int32 Depth)
			{
				if (InProgress[Item])
				{
					return;
				}
				if (VisitOrder[Item] == MAX_int32)
				{
					VisitOrder[Item] = NextVisit++;
				}

				Row[Item] = FMath::Max(Row[Item], InRow);
				if (Column[Item] >= Depth && Column[Item] >= 0)
				{
					return;
				}
				Column[Item] = FMath::Max(Column[Item], Depth);

				InProgress[Item] = true;
				const TArray<FSourceWithPin>& Sources = InputsOf[Item];
				if (!Sources.IsEmpty())
				{
					// Offset by position in the pin-sorted list so siblings stack in pin order.
					for (int32 SourceIndex = 0; SourceIndex < Sources.Num(); ++SourceIndex)
					{
						AssignDepth(Sources[SourceIndex].SourceItem, InRow + SourceIndex, Depth + 1);
					}

					// Re-center on the span of the sources so an N-to-1 fan-in sits between its inputs.
					// Downward only: moving above InRow risks unrelated outputs seeded there.
					int32 MinSourceRow = MAX_int32;
					int32 MaxSourceRow = MIN_int32;
					for (const FSourceWithPin& Source : Sources)
					{
						MinSourceRow = FMath::Min(MinSourceRow, Row[Source.SourceItem]);
						MaxSourceRow = FMath::Max(MaxSourceRow, Row[Source.SourceItem]);
					}
					Row[Item] = FMath::Max(Row[Item], (MinSourceRow + MaxSourceRow) / 2);
				}
				InProgress[Item] = false;
			};

			// Seed the walk from Output-class nodes (column 0 = rightmost after the flip), ordered by the pin
			// that feeds each one, so outputs stack in the order their wires leave the source and do not cross.
			// Document order and SortOrderIndex both put a stereo interface's Out Right first.
			struct FOutputSeed
			{
				int32 Item = INDEX_NONE;
				int32 SourceNode = INDEX_NONE;
				int32 SourcePin = INDEX_NONE;
				FName Name;
			};

			// Unconnected outputs sort after connected ones.
			auto SeedLess = [](const FOutputSeed& A, const FOutputSeed& B)
			{
				const uint32 SourceA = static_cast<uint32>(A.SourceNode);
				const uint32 SourceB = static_cast<uint32>(B.SourceNode);
				if (SourceA != SourceB)
				{
					return SourceA < SourceB;
				}
				if (A.SourcePin != B.SourcePin)
				{
					return A.SourcePin < B.SourcePin;
				}
				return A.Name.LexicalLess(B.Name);
			};

			// A box holding outputs seeds by the first of them, so outputs keep their order across boxes.
			TArray<FOutputSeed> Seeds;
			for (int32 Item = 0; Item < NumItems; ++Item)
			{
				TOptional<FOutputSeed> ItemSeed;
				for (const int32 OutputNode : Items[Item].Outputs)
				{
					FOutputSeed Seed{ Item, INDEX_NONE, INDEX_NONE, Input.Nodes[OutputNode].Name };
					if (const FLayoutEdge* Feed = Input.Edges.FindByPredicate([OutputNode](const FLayoutEdge& Edge) { return Edge.ToNode == OutputNode; }))
					{
						Seed.SourceNode = Feed->FromNode;
						Seed.SourcePin = Feed->FromPin;
					}
					if (!ItemSeed.IsSet() || SeedLess(Seed, ItemSeed.GetValue()))
					{
						ItemSeed = Seed;
					}
				}
				if (ItemSeed.IsSet())
				{
					Seeds.Add(ItemSeed.GetValue());
				}
			}

			// Outputs fed by one source keep its pin order. Separate sources are ordered by the first output each
			// feeds, by name (Out Left, the :0 vertex, before Out Right), rather than by where they sit in the document.
			TMap<int32, FName> FirstOutputOfSource;
			for (const FOutputSeed& Seed : Seeds)
			{
				if (Seed.SourceNode == INDEX_NONE)
				{
					continue;
				}
				FName* First = FirstOutputOfSource.Find(Seed.SourceNode);
				if (!First)
				{
					FirstOutputOfSource.Add(Seed.SourceNode, Seed.Name);
				}
				else if (Seed.Name.LexicalLess(*First))
				{
					*First = Seed.Name;
				}
			}
			Seeds.StableSort([&FirstOutputOfSource, &SeedLess](const FOutputSeed& A, const FOutputSeed& B)
			{
				const bool bConnectedA = A.SourceNode != INDEX_NONE;
				const bool bConnectedB = B.SourceNode != INDEX_NONE;
				if (bConnectedA != bConnectedB)
				{
					return bConnectedA;
				}
				if (bConnectedA && A.SourceNode != B.SourceNode)
				{
					const FName FirstA = FirstOutputOfSource.FindChecked(A.SourceNode);
					const FName FirstB = FirstOutputOfSource.FindChecked(B.SourceNode);
					if (FirstA != FirstB)
					{
						return FirstA.LexicalLess(FirstB);
					}
				}
				return SeedLess(A, B);
			});

			// A comment box rarely holds the graph's outputs, so a group without any is walked back from the
			// drawn items that feed nothing else in the group.
			if (Seeds.IsEmpty())
			{
				for (int32 Item = 0; Item < NumItems; ++Item)
				{
					if (Items[Item].bDrawn && ConsumersOf[Item].IsEmpty())
					{
						Seeds.Add({ Item });
					}
				}
			}

			int32 OutputRow = 0;
			for (const FOutputSeed& Seed : Seeds)
			{
				AssignDepth(Seed.Item, OutputRow++, 0);
			}
			// Re-centering on a fan-in can push a seed below the next one; the column stacks by row, so keep
			// rows in seed order (equal rows fall back to visit order, which is seed order).
			int32 SeedRow = 0;
			for (const FOutputSeed& Seed : Seeds)
			{
				Row[Seed.Item] = FMath::Max(Row[Seed.Item], SeedRow);
				SeedRow = Row[Seed.Item];
			}

			int32 MaxColumn = 0;
			for (int32 Item = 0; Item < NumItems; ++Item)
			{
				MaxColumn = FMath::Max(MaxColumn, Column[Item]);
			}

			// Align typed nodes: Input -> leftmost, Output -> rightmost (column 0). MaxColumn stays frozen so
			// every alignment decision uses the same value.
			for (int32 Item = 0; Item < NumItems; ++Item)
			{
				if (Items[Item].bInput)
				{
					Column[Item] = MaxColumn;
				}
				else if (Items[Item].bOutput)
				{
					Column[Item] = 0;
				}
			}

			// Place the items the walk did not reach: dangling nodes, whose outputs lead to no output. Each goes
			// one column toward the output side of its producer nearest the outputs, or far left with no producer,
			// and only once all its producers are placed, so it sits right of every producer.
			TArray<int32> Unplaced;
			for (int32 Item = 0; Item < NumItems; ++Item)
			{
				if (Column[Item] < 0)
				{
					Unplaced.Add(Item);
				}
			}
			TArray<bool> bPlaced;
			bPlaced.Init(true, NumItems);
			for (const int32 Item : Unplaced)
			{
				bPlaced[Item] = false;
			}
			int32 MinColumn = 0;
			auto PlaceNearProducers = [&InputsOf, &Column, &bPlaced, &MinColumn, MaxColumn](int32 Item, bool bWaitForProducers)
			{
				TOptional<int32> NearestProducerColumn;
				for (const FSourceWithPin& Source : InputsOf[Item])
				{
					if (!bPlaced[Source.SourceItem])
					{
						if (bWaitForProducers)
						{
							return false;
						}
						continue;
					}
					NearestProducerColumn = FMath::Min(NearestProducerColumn.Get(MAX_int32), Column[Source.SourceItem]);
				}
				Column[Item] = NearestProducerColumn.IsSet() ? NearestProducerColumn.GetValue() - 1 : MaxColumn + 1;
				MinColumn = FMath::Min(MinColumn, Column[Item]);
				bPlaced[Item] = true;
				return true;
			};
			while (!Unplaced.IsEmpty())
			{
				const int32 NumUnplaced = Unplaced.Num();
				Unplaced.RemoveAll([&PlaceNearProducers](int32 Item) { return PlaceNearProducers(Item, true); });
				if (Unplaced.Num() == NumUnplaced)
				{
					// Every item left waits on another, which only a cycle does: place the first with what it has.
					PlaceNearProducers(Unplaced[0], false);
					Unplaced.RemoveAt(0);
				}
			}

			// A dangling node fed from the output column goes right of it.
			for (int32 Item = 0; Item < NumItems; ++Item)
			{
				Column[Item] -= MinColumn;
				MaxColumn = FMath::Max(MaxColumn, Column[Item]);
			}

			TArray<TArray<int32>> ItemsByColumn;
			ItemsByColumn.SetNum(MaxColumn + 1);
			for (int32 Item = 0; Item < NumItems; ++Item)
			{
				if (Items[Item].bDrawn)
				{
					ItemsByColumn[MaxColumn - Column[Item]].Add(Item);
				}
			}

			// Columns are as wide as their widest item, so a wide node never runs into the next column.
			TArray<double> ColumnX;
			ColumnX.SetNumZeroed(ItemsByColumn.Num());
			double NextColumnX = 0.0;
			for (int32 ColumnIndex = 0; ColumnIndex < ItemsByColumn.Num(); ++ColumnIndex)
			{
				ColumnX[ColumnIndex] = NextColumnX;
				double ColumnWidth = 0.0;
				for (const int32 Item : ItemsByColumn[ColumnIndex])
				{
					ColumnWidth = FMath::Max(ColumnWidth, Items[Item].Width);
				}
				if (ColumnWidth > 0.0)
				{
					NextColumnX += ColumnWidth + ColumnGapPx;
				}
			}

			// Right to left, so every item's consumers are already placed: an item lines up with the pin it
			// feeds, and each column stacks top to bottom by height so nothing overlaps.
			TArray<TOptional<double>> PlacedY;
			PlacedY.SetNum(NumItems);
			for (int32 ColumnIndex = ItemsByColumn.Num() - 1; ColumnIndex >= 0; --ColumnIndex)
			{
				struct FStackEntry
				{
					int32 Item = INDEX_NONE;
					double DesiredY = 0.0;
				};

				TArray<FStackEntry> Entries;
				for (const int32 Item : ItemsByColumn[ColumnIndex])
				{
					double DesiredY = Row[Item] * RowHeight;
					bool bHasPlacedConsumer = false;
					for (const FSinkWithPin& Consumer : ConsumersOf[Item])
					{
						if (PlacedY[Consumer.SinkItem].IsSet())
						{
							const double PinY = PlacedY[Consumer.SinkItem].GetValue() + Consumer.PinOffsetY;
							DesiredY = bHasPlacedConsumer ? FMath::Min(DesiredY, PinY) : PinY;
							bHasPlacedConsumer = true;
						}
					}
					Entries.Add({ Item, DesiredY });
				}

				Entries.StableSort([&Row, &VisitOrder](const FStackEntry& A, const FStackEntry& B)
				{
					if (A.DesiredY != B.DesiredY)
					{
						return A.DesiredY < B.DesiredY;
					}
					if (Row[A.Item] != Row[B.Item])
					{
						return Row[A.Item] < Row[B.Item];
					}
					return VisitOrder[A.Item] < VisitOrder[B.Item];
				});

				double ColumnBottom = TNumericLimits<double>::Lowest();
				for (const FStackEntry& Entry : Entries)
				{
					const double Y = FMath::Max(Entry.DesiredY, ColumnBottom + NodeGapPx);
					PlacedY[Entry.Item] = Y;
					ColumnBottom = Y + Items[Entry.Item].Height;
				}
			}

			TArray<TOptional<FIntPoint>> Positions;
			Positions.SetNum(NumItems);
			for (int32 Item = 0; Item < NumItems; ++Item)
			{
				if (PlacedY[Item].IsSet())
				{
					Positions[Item] = FIntPoint(
						FMath::RoundToInt(ColumnX[MaxColumn - Column[Item]]),
						FMath::RoundToInt(PlacedY[Item].GetValue()));
				}
			}
			return Positions;
		}

		/** Lays out one group (the whole graph for INDEX_NONE, else one comment box), nested boxes first. */
		struct FGroupLayout
		{
			const FLayoutInput& Input;
			const FCommentGroups& Groups;

			/** Node and box positions in the group's own coordinates. */
			struct FPlacement
			{
				TMap<int32, FIntPoint> NodeLocations;
				TMap<int32, FIntRect> BoxRects;
			};

			// The item that stands for a node inside Group: the node itself when Group holds it directly,
			// else the child box of Group that contains it. False when the node is outside Group.
			bool ResolveItem(int32 Group, int32 NodeIndex, int32& OutNode, int32& OutBox) const
			{
				OutNode = INDEX_NONE;
				OutBox = INDEX_NONE;
				int32 Box = Groups.BoxOf[NodeIndex];
				if (Box == Group)
				{
					OutNode = NodeIndex;
					return true;
				}
				while (Box != INDEX_NONE)
				{
					if (Groups.ParentOf[Box] == Group)
					{
						OutBox = Box;
						return true;
					}
					Box = Groups.ParentOf[Box];
				}
				return false;
			}

			FPlacement Place(int32 Group) const
			{
				TArray<FItem> Items;
				TArray<FBlock> Blocks;
				TArray<int32> NodeItem;
				TMap<int32, int32> BoxItem;
				NodeItem.Init(INDEX_NONE, Input.Nodes.Num());

				// Items in document order, a box at its first member, so a graph without comments is laid
				// out node for node as it always was.
				for (int32 NodeIndex = 0; NodeIndex < Input.Nodes.Num(); ++NodeIndex)
				{
					int32 Node = INDEX_NONE;
					int32 Box = INDEX_NONE;
					if (!ResolveItem(Group, NodeIndex, Node, Box))
					{
						continue;
					}
					if (Node != INDEX_NONE)
					{
						const FLayoutNode& LayoutNode = Input.Nodes[Node];
						NodeItem[Node] = Items.Num();
						FItem& Item = Items.AddDefaulted_GetRef();
						Item.Node = Node;
						Item.Width = LayoutNode.Size.X;
						Item.Height = LayoutNode.Size.Y;
						Item.bDrawn = LayoutNode.bDrawn;
						Item.bInput = LayoutNode.bInput;
						Item.bOutput = LayoutNode.bOutput;
						if (LayoutNode.bOutput)
						{
							Item.Outputs.Add(Node);
						}
						Blocks.AddDefaulted();
						continue;
					}
					if (!BoxItem.Contains(Box))
					{
						BoxItem.Add(Box, Items.Num());
						FBlock& Block = Blocks.Add_GetRef(MakeBlock(Box));
						FItem& Item = Items.AddDefaulted_GetRef();
						Item.Box = Box;
						Item.Width = Block.Size.X;
						Item.Height = Block.Size.Y;
					}
					if (Input.Nodes[NodeIndex].bOutput)
					{
						Items[BoxItem[Box]].Outputs.Add(NodeIndex);
					}
				}

				// An empty box nested in a box that has members moves with it at its own size, so it stays inside
				// the box it was drawn in. Placed apart from the members, it gains none on the next run.
				if (Group != INDEX_NONE && !Items.IsEmpty())
				{
					for (int32 Box = 0; Box < Groups.ParentOf.Num(); ++Box)
					{
						if (Groups.ParentOf[Box] == Group && !BoxItem.Contains(Box))
						{
							BoxItem.Add(Box, Items.Num());
							FBlock& Block = Blocks.AddDefaulted_GetRef();
							Block.Size = Input.Comments[Box].Size;
							// Boxes nested in it are empty too, and keep their place inside it.
							for (int32 Inner = 0; Inner < Groups.ParentOf.Num(); ++Inner)
							{
								for (int32 Outer = Groups.ParentOf[Inner]; Outer != INDEX_NONE; Outer = Groups.ParentOf[Outer])
								{
									if (Outer == Box)
									{
										const FIntPoint Offset = Input.Comments[Inner].Position - Input.Comments[Box].Position;
										Block.BoxRects.Add(Inner, FIntRect(Offset, Offset + Input.Comments[Inner].Size));
										break;
									}
								}
							}
							FItem& Item = Items.AddDefaulted_GetRef();
							Item.Box = Box;
							Item.Width = Block.Size.X;
							Item.Height = Block.Size.Y;
						}
					}
				}

				auto ItemFor = [this, Group, &NodeItem, &BoxItem](int32 NodeIndex) -> int32
				{
					int32 Node = INDEX_NONE;
					int32 Box = INDEX_NONE;
					if (!ResolveItem(Group, NodeIndex, Node, Box))
					{
						return INDEX_NONE;
					}
					return Node != INDEX_NONE ? NodeItem[Node] : BoxItem.FindChecked(Box);
				};

				TArray<FItemEdge> Edges;
				for (const FLayoutEdge& Edge : Input.Edges)
				{
					const int32 FromItem = ItemFor(Edge.FromNode);
					const int32 ToItem = ItemFor(Edge.ToNode);
					if (FromItem == INDEX_NONE || ToItem == INDEX_NONE || FromItem == ToItem)
					{
						continue;
					}
					FItemEdge& ItemEdge = Edges.AddDefaulted_GetRef();
					ItemEdge.FromItem = FromItem;
					ItemEdge.ToItem = ToItem;
					ItemEdge.ToPin = Edge.ToPin;
					if (const FIntPoint* Offset = Blocks[FromItem].NodeOffsets.Find(Edge.FromNode))
					{
						ItemEdge.SourceOffsetY = Offset->Y;
					}
					if (const FIntPoint* Offset = Blocks[ToItem].NodeOffsets.Find(Edge.ToNode))
					{
						ItemEdge.SinkOffsetY = Offset->Y;
					}
				}

				const TArray<TOptional<FIntPoint>> Positions = ArrangeItems(Input, Items, Edges);

				FPlacement Placement;
				for (int32 ItemIndex = 0; ItemIndex < Items.Num(); ++ItemIndex)
				{
					if (!Positions[ItemIndex].IsSet())
					{
						continue;
					}
					const FIntPoint At = Positions[ItemIndex].GetValue();
					const FItem& Item = Items[ItemIndex];
					if (Item.Node != INDEX_NONE)
					{
						Placement.NodeLocations.Add(Item.Node, At);
						continue;
					}
					const FBlock& Block = Blocks[ItemIndex];
					Placement.BoxRects.Add(Item.Box, FIntRect(At, At + Block.Size));
					for (const TPair<int32, FIntPoint>& Pair : Block.NodeOffsets)
					{
						Placement.NodeLocations.Add(Pair.Key, At + Pair.Value);
					}
					for (const TPair<int32, FIntRect>& Pair : Block.BoxRects)
					{
						Placement.BoxRects.Add(Pair.Key, FIntRect(At + Pair.Value.Min, At + Pair.Value.Max));
					}
				}
				return Placement;
			}

			// Union of every placed node's footprint and box rectangle; unset when nothing was placed.
			TOptional<FIntRect> BoundsOf(const FPlacement& Placement) const
			{
				TOptional<FIntRect> Bounds;
				auto Grow = [&Bounds](const FIntRect& Rect)
				{
					if (Bounds.IsSet())
					{
						Bounds->Union(Rect);
					}
					else
					{
						Bounds = Rect;
					}
				};
				for (const TPair<int32, FIntPoint>& Pair : Placement.NodeLocations)
				{
					Grow(FIntRect(Pair.Value, Pair.Value + Input.Nodes[Pair.Key].Size));
				}
				for (const TPair<int32, FIntRect>& Pair : Placement.BoxRects)
				{
					Grow(Pair.Value);
				}
				return Bounds;
			}

			// A box's members laid out on their own, padded so the box frames them below its title bar.
			FBlock MakeBlock(int32 Box) const
			{
				const FPlacement Placement = Place(Box);
				const TOptional<FIntRect> Bounds = BoundsOf(Placement);

				FBlock Block;
				if (!Bounds.IsSet())
				{
					return Block;
				}
				const FIntPoint Shift = FIntPoint(CommentSidePad, CommentTitlePad) - Bounds->Min;
				Block.Size = Bounds->Size() + FIntPoint(2 * CommentSidePad, CommentTitlePad + CommentBottomPad);
				for (const TPair<int32, FIntPoint>& Pair : Placement.NodeLocations)
				{
					Block.NodeOffsets.Add(Pair.Key, Pair.Value + Shift);
				}
				for (const TPair<int32, FIntRect>& Pair : Placement.BoxRects)
				{
					Block.BoxRects.Add(Pair.Key, FIntRect(Pair.Value.Min + Shift, Pair.Value.Max + Shift));
				}
				return Block;
			}
		};

		// Literal widget an unconnected input of this data type shows, in graph units.
		int32 LiteralWidgetWidth(FName TypeName)
		{
			const FString Type = TypeName.ToString();
			if (Type.EndsWith(TEXT(":Array")) || Type == TEXT("Audio") || Type == TEXT("Trigger"))
			{
				return 0;
			}
			if (Type == TEXT("Bool"))
			{
				return 20;
			}
			if (Type == TEXT("Float") || Type == TEXT("Int32") || Type == TEXT("Time"))
			{
				return 60;
			}
			if (Type.StartsWith(TEXT("Enum:")))
			{
				return 180;
			}
			if (Type == TEXT("String"))
			{
				return 120;
			}
			// Object pickers (wave assets and the like).
			return 150;
		}

		template <typename ClassVertexType>
		const FMetasoundFrontendClassVertex* FindClassVertex(const TArray<ClassVertexType>& Vertices, FName Name)
		{
			return Vertices.FindByPredicate([Name](const ClassVertexType& Vertex) { return Vertex.Name == Name; });
		}

		int32 LabelLength(const FMetasoundFrontendClassVertex* ClassVertex, FName VertexName)
		{
			if (ClassVertex && !ClassVertex->Metadata.GetDisplayName().IsEmpty())
			{
				return ClassVertex->Metadata.GetDisplayName().ToString().Len();
			}
			return VertexName.GetStringLength();
		}

		FString TitleOf(const FMetasoundFrontendNode& Node, const FMetasoundFrontendClass* Class)
		{
			const EMetasoundFrontendClassType Type = Class ? Class->Metadata.GetType() : EMetasoundFrontendClassType::Invalid;
			if (Class && (Type == EMetasoundFrontendClassType::External || Type == EMetasoundFrontendClassType::Graph))
			{
				return Class->Metadata.GetDisplayName().IsEmpty()
					? Class->Metadata.GetClassName().Name.ToString()
					: Class->Metadata.GetDisplayName().ToString();
			}
			return Node.Name.ToString();
		}

		// The pin label an input template draws for its graph input (FInputNodeTemplate::GetOutputVertexDisplayName):
		// the input's display name, or its name after the namespace, followed by the namespace in parentheses.
		FString InputMemberLabel(const FMetaSoundFrontendDocumentBuilder& DocBuilder, const FMetasoundFrontendNode& InputNode)
		{
			FText DisplayName;
			if (const FMetasoundFrontendClassInput* GraphInput = DocBuilder.FindGraphInput(InputNode.Name))
			{
				DisplayName = GraphInput->Metadata.GetDisplayName();
			}
			constexpr bool bIncludeNamespace = true;
			return Metasound::Frontend::INodeTemplate::ResolveMemberDisplayName(InputNode.Name, DisplayName, bIncludeNamespace).ToString();
		}

		// The pin label a variable get or set node draws (UMetasoundEditorGraphVariable::GetDisplayName). The editor
		// adds the namespace only when the variable has no display name, so this is never shorter than the label.
		FString VariableMemberLabel(const FMetaSoundFrontendDocumentBuilder& DocBuilder, const FMetasoundFrontendNode& Node, const FGuid& PageID)
		{
			const FMetasoundFrontendVariable* Variable = DocBuilder.FindGraphVariableByNodeID(Node.GetID(), &PageID);
			if (!Variable)
			{
				return FString();
			}
			constexpr bool bIncludeNamespace = true;
			return Metasound::Frontend::INodeTemplate::ResolveMemberDisplayName(Variable->Name, Variable->DisplayName, bIncludeNamespace).ToString();
		}

	} // namespace Private

	FLayoutResult ComputeLayout(const FLayoutInput& Input)
	{
		using namespace Private;

		const FCommentGroups Groups = GroupByComments(Input);
		const FGroupLayout Layout{ Input, Groups };
		FGroupLayout::FPlacement Placement = Layout.Place(INDEX_NONE);

		// Boxes that frame nothing keep their geometry, so a node placed inside one would join it on the next
		// run. A layout that reaches one moves down below all of them.
		const TOptional<FIntRect> Bounds = Layout.BoundsOf(Placement);
		if (Bounds.IsSet())
		{
			bool bReachesEmptyBox = false;
			int32 EmptyBottom = Bounds->Min.Y;
			for (int32 CommentIndex = 0; CommentIndex < Input.Comments.Num(); ++CommentIndex)
			{
				if (Placement.BoxRects.Contains(CommentIndex))
				{
					continue;
				}
				const FLayoutComment& Comment = Input.Comments[CommentIndex];
				const FIntRect Box(Comment.Position, Comment.Position + Comment.Size);
				EmptyBottom = FMath::Max(EmptyBottom, Box.Max.Y);
				bReachesEmptyBox |= Box.Min.X <= Bounds->Max.X && Bounds->Min.X <= Box.Max.X
					&& Box.Min.Y <= Bounds->Max.Y && Bounds->Min.Y <= Box.Max.Y;
			}
			if (bReachesEmptyBox)
			{
				const FIntPoint Shift(0, EmptyBottom + static_cast<int32>(NodeGapPx) - Bounds->Min.Y);
				for (TPair<int32, FIntPoint>& Pair : Placement.NodeLocations)
				{
					Pair.Value += Shift;
				}
				for (TPair<int32, FIntRect>& Pair : Placement.BoxRects)
				{
					Pair.Value += Shift;
				}
			}
		}

		FLayoutResult Result;
		Result.NodeLocations = MoveTemp(Placement.NodeLocations);
		Result.CommentRects = MoveTemp(Placement.BoxRects);
		return Result;
	}

	FLayoutResult ComputePlacement(const FLayoutInput& Input)
	{
		using namespace Private;

		TArray<int32> Unplaced;
		TOptional<FIntRect> PlacedBounds;
		for (int32 NodeIndex = 0; NodeIndex < Input.Nodes.Num(); ++NodeIndex)
		{
			const FLayoutNode& Node = Input.Nodes[NodeIndex];
			if (!Node.bDrawn)
			{
				continue;
			}
			if (!Node.Location.IsSet())
			{
				Unplaced.Add(NodeIndex);
				continue;
			}
			const FIntPoint Min = *Node.Location;
			const FIntPoint Max = Min + Node.Size;
			PlacedBounds = PlacedBounds.IsSet()
				? FIntRect(PlacedBounds->Min.ComponentMin(Min), PlacedBounds->Max.ComponentMax(Max))
				: FIntRect(Min, Max);
		}

		if (Unplaced.IsEmpty())
		{
			return FLayoutResult();
		}
		if (!PlacedBounds.IsSet())
		{
			return ComputeLayout(Input);
		}

		FLayoutInput UnplacedInput;
		TArray<int32> UnplacedIndexOf;
		UnplacedIndexOf.Init(INDEX_NONE, Input.Nodes.Num());
		for (const int32 NodeIndex : Unplaced)
		{
			UnplacedIndexOf[NodeIndex] = UnplacedInput.Nodes.Add(Input.Nodes[NodeIndex]);
		}
		for (const FLayoutEdge& Edge : Input.Edges)
		{
			const int32 From = Input.Nodes.IsValidIndex(Edge.FromNode) ? UnplacedIndexOf[Edge.FromNode] : INDEX_NONE;
			const int32 To = Input.Nodes.IsValidIndex(Edge.ToNode) ? UnplacedIndexOf[Edge.ToNode] : INDEX_NONE;
			if (From != INDEX_NONE && To != INDEX_NONE)
			{
				UnplacedInput.Edges.Add({ From, Edge.FromPin, To, Edge.ToPin });
			}
		}

		const FLayoutResult UnplacedLayout = ComputeLayout(UnplacedInput);
		if (UnplacedLayout.NodeLocations.IsEmpty())
		{
			return FLayoutResult();
		}

		FIntPoint UnplacedMin(MAX_int32, MAX_int32);
		for (const TPair<int32, FIntPoint>& Pair : UnplacedLayout.NodeLocations)
		{
			UnplacedMin = UnplacedMin.ComponentMin(Pair.Value);
		}

		// Comment boxes count even when they frame nothing: a node placed inside one would join it.
		int32 Bottom = PlacedBounds->Max.Y;
		for (const FLayoutComment& Comment : Input.Comments)
		{
			Bottom = FMath::Max(Bottom, Comment.Position.Y + Comment.Size.Y);
		}
		const FIntPoint Shift(PlacedBounds->Min.X - UnplacedMin.X, Bottom + static_cast<int32>(ColumnGapPx) - UnplacedMin.Y);

		FLayoutResult Result;
		for (const TPair<int32, FIntPoint>& Pair : UnplacedLayout.NodeLocations)
		{
			Result.NodeLocations.Add(Unplaced[Pair.Key], Pair.Value + Shift);
		}
		return Result;
	}

	FIntPoint EstimateNodeSize(const FMetaSoundFrontendDocumentBuilder& DocBuilder, const FMetasoundFrontendNode& Node,
		const FMetasoundFrontendClass* Class, const FGuid& PageID, const TSet<FGuid>& ConnectedVertices)
	{
		using namespace Private;

		// Fitted to the off-screen widget sizes of the editor's own node widgets on real graphs, rounded up so
		// a node is never drawn larger than the room it was given.
		constexpr int32 HeaderH = 44;
		constexpr int32 PlainRowH = 28;
		constexpr int32 WidgetRowH = 34;
		constexpr int32 BottomH = 24;
		constexpr int32 CharW = 7;
		constexpr int32 TitleCharW = 6;
		constexpr int32 TitlePadW = 85;
		constexpr int32 PinW = 30;
		constexpr int32 ColumnSpacingW = 40;
		constexpr int32 MinW = 120;

		// Nodes that draw only a title and one pin.
		constexpr int32 MemberH = 70;
		constexpr int32 MemberW = 280;
		// Input templates and output nodes widen to fit the member name they show. Drawn as the label plus
		// 48 px, at up to 7.4 px a character (all capitals).
		constexpr int32 MemberPadW = 50;
		constexpr int32 MemberCharW = 8;
		// A Float or Time graph input shows its value slider inside the node.
		constexpr int32 MemberSliderW = 370;
		constexpr int32 MemberSliderH = 160;
		// Variable get and set nodes widen the same way to fit the variable name on their pin; a set node draws
		// 56 px wider than a get node with the same name.
		const FIntPoint AccessorSize(250, 40);
		constexpr int32 MutatorExtraW = 56;
		const FIntPoint RerouteSize(48, 30);
		// The Audio Analyzer template draws its spectrum plot in a box at least 250 x 250
		// (SMetaSoundSpectrumAnalyzerGraphNode), with the same margin as the filter plot below.
		const FIntPoint AnalyzerSize(MemberW, MemberH + 285);

		// The filters the MetaSound editor registers an in-graph frequency response plot for
		// (MetasoundEditorModule.cpp, RegisterGraphNodeVisualization), each in a box at least 125 high.
		constexpr int32 PlotH = 160;
		constexpr int32 PlotMinW = 330;
		static const TSet<FString> PlotClassNames = {
			TEXT("UE.Biquad Filter.Audio"),
			TEXT("UE.Ladder Filter.Audio"),
			TEXT("UE.One-Pole High Pass Filter.Audio"),
			TEXT("UE.One-Pole Low Pass Filter.Audio"),
			TEXT("UE.State Variable Filter.Audio"),
		};

		auto InputMemberSize = [](const FString& Label, bool bSlider)
		{
			const FIntPoint Base = bSlider ? FIntPoint(MemberSliderW, MemberSliderH) : FIntPoint(MemberW, MemberH);
			return FIntPoint(FMath::Max(Base.X, MemberPadW + Label.Len() * MemberCharW), Base.Y);
		};

		const EMetasoundFrontendClassType Type = Class ? Class->Metadata.GetType() : EMetasoundFrontendClassType::Invalid;
		const FMetasoundFrontendClassName ClassName = Class ? Class->Metadata.GetClassName() : FMetasoundFrontendClassName();
		switch (Type)
		{
			case EMetasoundFrontendClassType::Input:
			{
				// Laid out as the input template that will stand in for it, which shows the same slider and label.
				const bool bSlider = !Node.Interface.Outputs.IsEmpty()
					&& (Node.Interface.Outputs.Last().TypeName == TEXT("Float") || Node.Interface.Outputs.Last().TypeName == TEXT("Time"));
				return InputMemberSize(InputMemberLabel(DocBuilder, Node), bSlider);
			}
			case EMetasoundFrontendClassType::VariableAccessor:
			case EMetasoundFrontendClassType::VariableDeferredAccessor:
			case EMetasoundFrontendClassType::VariableMutator:
			{
				const int32 PadW = MemberPadW + (Type == EMetasoundFrontendClassType::VariableMutator ? MutatorExtraW : 0);
				const int32 LabelW = PadW + VariableMemberLabel(DocBuilder, Node, PageID).Len() * MemberCharW;
				return FIntPoint(FMath::Max(AccessorSize.X, LabelW), AccessorSize.Y);
			}
			case EMetasoundFrontendClassType::Template:
			{
				if (ClassName.Name == TEXT("Reroute"))
				{
					return RerouteSize;
				}
				if (ClassName.Name == TEXT("Audio Analyzer"))
				{
					return AnalyzerSize;
				}
				const bool bSlider = Node.Interface.Inputs.ContainsByPredicate([](const FMetasoundFrontendVertex& Vertex)
				{
					return Vertex.TypeName == TEXT("Float") || Vertex.TypeName == TEXT("Time");
				});
				const FMetasoundFrontendNode* InputNode = nullptr;
				if (ClassName == Metasound::Frontend::FInputNodeTemplate::ClassName && !Node.Interface.Inputs.IsEmpty())
				{
					DocBuilder.FindNodeOutputConnectedToNodeInput(Node.GetID(), Node.Interface.Inputs.Last().VertexID, &InputNode, &PageID);
				}
				return InputMemberSize(InputNode ? InputMemberLabel(DocBuilder, *InputNode) : FString(), bSlider);
			}
			case EMetasoundFrontendClassType::Output:
			{
				// Titled as the editor titles it (FGraphBuilder::GetNodeDisplayName): by the graph output's display
				// name, Out Left for UE.OutputFormat.Stereo.Audio:0. Without one, by the name after its namespace.
				FString Title;
				if (!Node.Interface.Inputs.IsEmpty())
				{
					if (const FMetasoundFrontendClassOutput* GraphOutput = DocBuilder.FindGraphOutput(Node.Interface.Inputs.Last().Name))
					{
						if (!GraphOutput->Metadata.GetDisplayName().IsEmptyOrWhitespace())
						{
							Title = GraphOutput->Metadata.GetDisplayName().ToString();
						}
					}
				}
				if (Title.IsEmpty())
				{
					Title = Node.Name.ToString();
					int32 LastDot = INDEX_NONE;
					if (Title.FindLastChar(TEXT('.'), LastDot))
					{
						Title.RightChopInline(LastDot + 1);
					}
				}
				return FIntPoint(FMath::Max(MinW, MemberPadW + Title.Len() * MemberCharW), MemberH);
			}
			default:
			{
				break;
			}
		}

		const FMetasoundFrontendClassInterface* ClassInterface = Class ? &Class->GetInterfaceForNode(Node) : nullptr;
		auto IsCollapsed = [&ConnectedVertices](const FMetasoundFrontendClassVertex* ClassVertex, const FMetasoundFrontendVertex& Vertex)
		{
			return ClassVertex && ClassVertex->GetIsAdvancedDisplay() && !ConnectedVertices.Contains(Vertex.VertexID);
		};

		int32 InputRowsH = 0;
		int32 InputColumnW = 0;
		bool bAnyAdvancedHidden = false;
		for (const FMetasoundFrontendVertex& Vertex : Node.Interface.Inputs)
		{
			const bool bConnected = ConnectedVertices.Contains(Vertex.VertexID);
			const FMetasoundFrontendClassVertex* ClassVertex = ClassInterface ? FindClassVertex(ClassInterface->Inputs, Vertex.Name) : nullptr;
			if (IsCollapsed(ClassVertex, Vertex))
			{
				bAnyAdvancedHidden = true;
				continue;
			}
			const int32 WidgetW = bConnected ? 0 : LiteralWidgetWidth(Vertex.TypeName);
			InputRowsH += WidgetW > 0 ? WidgetRowH : PlainRowH;
			InputColumnW = FMath::Max(InputColumnW, PinW + LabelLength(ClassVertex, Vertex.Name) * CharW + WidgetW);
		}

		int32 OutputRows = 0;
		int32 OutputColumnW = 0;
		for (const FMetasoundFrontendVertex& Vertex : Node.Interface.Outputs)
		{
			const FMetasoundFrontendClassVertex* ClassVertex = ClassInterface ? FindClassVertex(ClassInterface->Outputs, Vertex.Name) : nullptr;
			if (IsCollapsed(ClassVertex, Vertex))
			{
				bAnyAdvancedHidden = true;
				continue;
			}
			++OutputRows;
			OutputColumnW = FMath::Max(OutputColumnW, PinW + LabelLength(ClassVertex, Vertex.Name) * CharW);
		}

		// The advanced-pins expander takes a row of its own.
		const int32 BodyH = FMath::Max(InputRowsH, OutputRows * PlainRowH) + (bAnyAdvancedHidden ? PlainRowH : 0);
		const int32 TitleW = TitlePadW + TitleOf(Node, Class).Len() * TitleCharW;
		FIntPoint Size(FMath::Max3(MinW, TitleW, InputColumnW + OutputColumnW + ColumnSpacingW), HeaderH + BodyH + BottomH);
		if (PlotClassNames.Contains(ClassName.ToString()))
		{
			Size.X = FMath::Max(Size.X, PlotMinW);
			Size.Y += PlotH;
		}
		return Size;
	}

} // namespace Metasound::Editor::GraphLayout

namespace Metasound::Editor
{
	void GetNodeVerticesInDisplayOrder(const FMetaSoundFrontendDocumentBuilder& DocBuilder,
		const FMetasoundFrontendNode& Node, const FMetasoundFrontendClass* Class, const FGuid& PageID,
		TArray<const FMetasoundFrontendVertex*>& OutInputs, TArray<const FMetasoundFrontendVertex*>& OutOutputs)
	{
		OutInputs.Reset();
		OutOutputs.Reset();
		const FGuid& NodeID = Node.GetID();

		// The editor makes pins for the user-modifiable vertices only, and sorts that list, so its sort order
		// indexes the filtered list rather than the interface.
		TArray<const FMetasoundFrontendVertex*> OtherInputs;
		for (const FMetasoundFrontendVertex& Vertex : Node.Interface.Inputs)
		{
			(DocBuilder.IsNodeInputConnectionUserModifiable(NodeID, Vertex.VertexID, &PageID) ? OutInputs : OtherInputs).Add(&Vertex);
		}
		TArray<const FMetasoundFrontendVertex*> OtherOutputs;
		for (const FMetasoundFrontendVertex& Vertex : Node.Interface.Outputs)
		{
			(DocBuilder.IsNodeOutputConnectionUserModifiable(NodeID, Vertex.VertexID, &PageID) ? OutOutputs : OtherOutputs).Add(&Vertex);
		}

#if WITH_EDITORONLY_DATA
		if (Class)
		{
			const FMetasoundFrontendClassInterface& ClassInterface = Class->GetInterfaceForNode(Node);
			ClassInterface.GetInputStyle().SortVertices(OutInputs, [&DocBuilder, &NodeID, &PageID](const FMetasoundFrontendVertex& Vertex)
			{
				return DocBuilder.GetNodeInputDisplayName(NodeID, Vertex.Name, &PageID);
			});
			ClassInterface.GetOutputStyle().SortVertices(OutOutputs, [&DocBuilder, &NodeID, &PageID](const FMetasoundFrontendVertex& Vertex)
			{
				return DocBuilder.GetNodeOutputDisplayName(NodeID, Vertex.Name, &PageID);
			});
		}
#endif // WITH_EDITORONLY_DATA

		OutInputs.Append(OtherInputs);
		OutOutputs.Append(OtherOutputs);
	}

	TOptional<TArray<FGuid>> LayoutPage(FMetaSoundFrontendDocumentBuilder& DocBuilder, const FGuid& PageID, EGraphLayoutMode Mode)
	{
		using namespace GraphLayout;

		const FMetasoundFrontendGraph* Graph = DocBuilder.GetConstDocumentChecked().RootGraph.FindConstGraph(PageID);
		if (!Graph)
		{
			return {};
		}

		TMap<FGuid, TSet<FGuid>> ConnectedVerticesByNode;
		for (const FMetasoundFrontendEdge& Edge : Graph->Edges)
		{
			ConnectedVerticesByNode.FindOrAdd(Edge.FromNodeID).Add(Edge.FromVertexID);
			ConnectedVerticesByNode.FindOrAdd(Edge.ToNodeID).Add(Edge.ToVertexID);
		}
		const TSet<FGuid> NoConnections;

		// Input-class nodes have no editor node: input templates stand in for them. Building an asset adds a
		// template, where the input node stands, for every input that feeds anything else or nothing at all
		// (FInputNodeTemplate::Inject), so only an input feeding templates alone is left where it is.
		TSet<FGuid> FeedsTemplate;
		TSet<FGuid> FeedsOther;
		for (const FMetasoundFrontendEdge& Edge : Graph->Edges)
		{
			const FMetasoundFrontendNode* ToNode = DocBuilder.FindNode(Edge.ToNodeID, &PageID);
			const FMetasoundFrontendClass* ToClass = ToNode ? DocBuilder.FindDependency(ToNode->ClassID) : nullptr;
			const bool bToTemplate = ToClass && ToClass->Metadata.GetClassName() == Metasound::Frontend::FInputNodeTemplate::ClassName;
			(bToTemplate ? FeedsTemplate : FeedsOther).Add(Edge.FromNodeID);
		}

		FLayoutInput Input;
		TArray<FGuid> NodeIDs;
		TArray<FGuid> LocationGuids;
		TMap<FGuid, int32> IndexOf;
		TArray<TArray<const FMetasoundFrontendVertex*>> InputsInDisplayOrder;
		TArray<TArray<const FMetasoundFrontendVertex*>> OutputsInDisplayOrder;
		for (const FMetasoundFrontendNode& Node : Graph->Nodes)
		{
			IndexOf.Add(Node.GetID(), Input.Nodes.Num());
			NodeIDs.Add(Node.GetID());

			FLayoutNode& LayoutNode = Input.Nodes.AddDefaulted_GetRef();
			const FMetasoundFrontendClass* Class = DocBuilder.FindDependency(Node.ClassID);
			const EMetasoundFrontendClassType Type = Class ? Class->Metadata.GetType() : EMetasoundFrontendClassType::Invalid;
			// The Members panel stands in for Variable-class nodes.
			LayoutNode.bDrawn = Type == EMetasoundFrontendClassType::Input
				? FeedsOther.Contains(Node.GetID()) || !FeedsTemplate.Contains(Node.GetID())
				: Type != EMetasoundFrontendClassType::Variable;
			LayoutNode.bInput = Type == EMetasoundFrontendClassType::Input;
			LayoutNode.bOutput = Type == EMetasoundFrontendClassType::Output;
			LayoutNode.Name = Node.Name;
			const TSet<FGuid>* ConnectedVertices = ConnectedVerticesByNode.Find(Node.GetID());
			LayoutNode.Size = EstimateNodeSize(DocBuilder, Node, Class, PageID, ConnectedVertices ? *ConnectedVertices : NoConnections);

			// Edges rank pins as the editor stacks them, which can differ from the interface's order.
			GetNodeVerticesInDisplayOrder(DocBuilder, Node, Class, PageID,
				InputsInDisplayOrder.AddDefaulted_GetRef(), OutputsInDisplayOrder.AddDefaulted_GetRef());

			// Reuse the first stored location so the builder updates that entry in place, preserving editor
			// sync if the asset is already open.
			FGuid LocationGuid;
			if (!Node.Style.Display.Locations.IsEmpty())
			{
				const TPair<FGuid, FVector2D>& Location = *Node.Style.Display.Locations.CreateConstIterator();
				LocationGuid = Location.Key;
				LayoutNode.Location = FIntPoint(FMath::RoundToInt(Location.Value.X), FMath::RoundToInt(Location.Value.Y));
			}
			LocationGuids.Add(LocationGuid);
		}

		for (const FMetasoundFrontendEdge& Edge : Graph->Edges)
		{
			const int32* From = IndexOf.Find(Edge.FromNodeID);
			const int32* To = IndexOf.Find(Edge.ToNodeID);
			if (!From || !To)
			{
				continue;
			}
			FLayoutEdge& LayoutEdge = Input.Edges.AddDefaulted_GetRef();
			LayoutEdge.FromNode = *From;
			LayoutEdge.ToNode = *To;
			LayoutEdge.FromPin = OutputsInDisplayOrder[*From].IndexOfByPredicate(
				[&Edge](const FMetasoundFrontendVertex* Vertex) { return Vertex->VertexID == Edge.FromVertexID; });
			LayoutEdge.ToPin = InputsInDisplayOrder[*To].IndexOfByPredicate(
				[&Edge](const FMetasoundFrontendVertex* Vertex) { return Vertex->VertexID == Edge.ToVertexID; });
		}

		TArray<FGuid> CommentIDs;
#if WITH_EDITORONLY_DATA
		for (const TPair<FGuid, FMetaSoundFrontendGraphComment>& Pair : Graph->Style.Comments)
		{
			CommentIDs.Add(Pair.Key);
			FLayoutComment& Comment = Input.Comments.AddDefaulted_GetRef();
			Comment.Position = FIntPoint(Pair.Value.Position.X, Pair.Value.Position.Y);
			Comment.Size = FIntPoint(Pair.Value.Size.X, Pair.Value.Size.Y);
		}
#endif // WITH_EDITORONLY_DATA

		const FLayoutResult Result = Mode == EGraphLayoutMode::ArrangeAll ? ComputeLayout(Input) : ComputePlacement(Input);
		TArray<FGuid> PositionedNodeIDs;

		// Graph points into the document, which the writes below change; nothing reads it from here on.
		for (int32 Index = 0; Index < NodeIDs.Num(); ++Index)
		{
			const FIntPoint* Location = Result.NodeLocations.Find(Index);
			if (!Location)
			{
				continue;
			}
			const FGuid& LocationGuid = LocationGuids[Index];
			DocBuilder.SetNodeLocation(NodeIDs[Index], FVector2D(Location->X, Location->Y), LocationGuid.IsValid() ? &LocationGuid : nullptr, &PageID);
			PositionedNodeIDs.Add(NodeIDs[Index]);
		}

#if WITH_EDITORONLY_DATA
		for (const TPair<int32, FIntRect>& Pair : Result.CommentRects)
		{
			if (FMetaSoundFrontendGraphComment* Comment = DocBuilder.FindGraphComment(CommentIDs[Pair.Key], &PageID))
			{
				Comment->Position = FIntVector2(Pair.Value.Min.X, Pair.Value.Min.Y);
				Comment->Size = FIntVector2(Pair.Value.Width(), Pair.Value.Height());
			}
		}
#endif // WITH_EDITORONLY_DATA

		return MoveTemp(PositionedNodeIDs);
	}
} // namespace Metasound::Editor
