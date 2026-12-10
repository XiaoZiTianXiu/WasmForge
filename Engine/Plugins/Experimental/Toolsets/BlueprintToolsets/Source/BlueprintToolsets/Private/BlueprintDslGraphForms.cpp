// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BlueprintDslGraphForms.h"

#include "BlueprintDslShared.h"
#include "BlueprintReferences/BlueprintReferenceGrammar.h"
#include "Algo/StableSort.h"
#include "EdGraph/EdGraph.h"
#include "EdGraphNode_Comment.h"
#include "EdGraphSchema_K2.h"
#include "Engine/Blueprint.h"
#include "GraphDsl/DslFormArgs.h"
#include "GraphDsl/DslNumberText.h"
#include "K2Node_Composite.h"
#include "K2Node_Tunnel.h"
#include "Kismet2/BlueprintEditorUtils.h"

namespace UE::GraphDsl::BlueprintDsl
{
	namespace
	{
		// A float as the shortest decimal that reads back as the same float, so a read written back changes no key.
		FDslForm NumberForm(float Value)
		{
			return FDslForm::MakeFloat(CanonicalFloat(Value));
		}

		// A number the float holds: inf, nan and a literal past the float range are refused.
		bool TakeNumber(const FDslForm& Form, float& OutValue)
		{
			if (!IsNumberForm(Form))
			{
				return false;
			}
			OutValue = static_cast<float>(NumberValue(Form));
			return FMath::IsFinite(OutValue);
		}

		// The shortest length the timeline editor accepts; a shorter one leaves a looping timeline barely advancing.
		constexpr float MinTimelineLength = KINDA_SMALL_NUMBER;

		const TCHAR* const TracksShape = TEXT("(tracks [:length seconds|last-keyframe] (float `Name` (time value) ...) ... (event `Name` time ...) ...)");
	}

	bool IsTunnelEntryHead(const FString& Head)
	{
		return Head.Equals(MacroHead, ESearchCase::CaseSensitive) || Head.Equals(CollapsedHead, ESearchCase::CaseSensitive);
	}

	const TCHAR* TunnelEntryHead(const UEdGraph& Graph)
	{
		const UBlueprint* Blueprint = FBlueprintEditorUtils::FindBlueprintForGraph(&Graph);
		return Blueprint && Blueprint->MacroGraphs.Contains(&Graph) ? MacroHead : CollapsedHead;
	}

	bool IsTunnelEntryInfo(const FBlueprintDslNodeInfo& Info)
	{
		if (!Info.NodeClass.Equals(UK2Node_Tunnel::StaticClass()->GetName(), ESearchCase::CaseSensitive))
		{
			return false;
		}
		// The entry tunnel is its graph's entry even with no exec output, as a data-only or pinless macro's is.
		const UK2Node_Tunnel* Tunnel = Cast<UK2Node_Tunnel>(Info.Node);
		return Tunnel ? Tunnel->bCanHaveOutputs && !Tunnel->bCanHaveInputs : IsEntryNode(Info);
	}

	UEdGraphNode* FindExitTunnel(const UEdGraph& Graph)
	{
		for (UEdGraphNode* Node : Graph.Nodes)
		{
			const UK2Node_Tunnel* Tunnel = Node && Node->GetClass() == UK2Node_Tunnel::StaticClass() ? CastChecked<UK2Node_Tunnel>(Node) : nullptr;
			if (Tunnel && Tunnel->bCanHaveInputs)
			{
				return Node;
			}
		}
		return nullptr;
	}

	UEdGraph* CollapsedGraphOf(const UEdGraphNode* Node)
	{
		const UK2Node_Composite* Composite = Node && Node->GetClass() == UK2Node_Composite::StaticClass() ? CastChecked<UK2Node_Composite>(Node) : nullptr;
		return Composite ? Composite->BoundGraph.Get() : nullptr;
	}

	bool IsCollapsedAnchor(const UEdGraphNode* Node)
	{
		if (!Node || Node->GetClass() != UK2Node_Composite::StaticClass())
		{
			return false;
		}
		for (const UEdGraphPin* Pin : Node->Pins)
		{
			if (Pin && Pin->PinType.PinCategory == UEdGraphSchema_K2::PC_Exec)
			{
				return true;
			}
		}
		return false;
	}

	bool PrintsCommentBox(const FBlueprintDslNodeInfo& Info)
	{
		return Info.InputPins.ContainsByPredicate([](const FBlueprintDslPinInfo& Pin) { return IsExecPin(Pin); });
	}

	bool HoldsCollapsedAnchor(const UEdGraphNode* Node)
	{
		const UEdGraph* Bound = !IsCollapsedAnchor(Node) ? CollapsedGraphOf(Node) : nullptr;
		if (!Bound)
		{
			return false;
		}
		for (const UEdGraphNode* Inner : Bound->Nodes)
		{
			if (IsCollapsedAnchor(Inner) || HoldsCollapsedAnchor(Inner))
			{
				return true;
			}
		}
		return false;
	}

	bool IsAnchorDeleteForm(const FDslForm& Form)
	{
		return Form.Kind == EDslFormKind::List && Form.Items.Num() == 2
			&& Form.Items[1].Kind == EDslFormKind::Symbol && Form.Items[1].IsMetaKeyword()
			&& Form.Items[1].MetaName().Equals(TEXT("delete"), ESearchCase::IgnoreCase);
	}

	bool IsFreeCommentBox(const UEdGraphNode* Box, TArrayView<UEdGraphNode* const> GraphNodes)
	{
		const UEdGraphNode_Comment* Comment = Cast<UEdGraphNode_Comment>(Box);
		if (!Comment)
		{
			return false;
		}
		for (const UObject* Member : Comment->GetNodesUnderComment())
		{
			if (Member && !Member->IsA<UEdGraphNode_Comment>())
			{
				return false;
			}
		}
		return NodesInBoxRect(Box, GraphNodes, [](const UEdGraphNode* Node) { return Node->IsA<UEdGraphNode_Comment>(); }).IsEmpty();
	}

	bool HasStatementBody(const FBlueprintDslNodeInfo& EntryInfo)
	{
		return EntryInfo.OutputPins.ContainsByPredicate([](const FBlueprintDslPinInfo& Pin)
		{
			return IsExecPin(Pin) && Pin.Name.Equals(PinThen, ESearchCase::CaseSensitive);
		});
	}

	namespace
	{
		// Squared distance from Entry's position to Box's rectangle; zero inside it.
		int64 FreeBoxDistance(const UEdGraphNode& Box, const UEdGraphNode& Entry)
		{
			const int64 Dx = FMath::Max3<int64>(int64(Box.NodePosX) - Entry.NodePosX, 0, int64(Entry.NodePosX) - (int64(Box.NodePosX) + Box.NodeWidth));
			const int64 Dy = FMath::Max3<int64>(int64(Box.NodePosY) - Entry.NodePosY, 0, int64(Entry.NodePosY) - (int64(Box.NodePosY) + Box.NodeHeight));
			return Dx * Dx + Dy * Dy;
		}
	}

	UEdGraphNode* FreeCommentBoxEntry(const UEdGraphNode* Box, TArrayView<UEdGraphNode* const> Entries)
	{
		UEdGraphNode* Nearest = nullptr;
		int64 NearestDistance = 0;
		for (UEdGraphNode* Entry : Entries)
		{
			const int64 Distance = FreeBoxDistance(*Box, *Entry);
			if (!Nearest || Distance < NearestDistance
				|| (Distance == NearestDistance && Entry->GetPathName() < Nearest->GetPathName()))
			{
				Nearest = Entry;
				NearestDistance = Distance;
			}
		}
		return Nearest;
	}

	bool LinksOnlyGhostNodes(const UEdGraphNode& Entry)
	{
		TSet<const UEdGraphNode*> Visited;
		TArray<const UEdGraphNode*> Pending = { &Entry };
		while (!Pending.IsEmpty())
		{
			const UEdGraphNode* Node = Pending.Pop();
			if (!Visited.Contains(Node))
			{
				Visited.Add(Node);
				if (!Node->IsAutomaticallyPlacedGhostNode())
				{
					return false;
				}
				for (const UEdGraphPin* Pin : Node->Pins)
				{
					for (const UEdGraphPin* Linked : Pin->LinkedTo)
					{
						if (const UEdGraphNode* Owner = Linked ? Linked->GetOwningNodeUnchecked() : nullptr)
						{
							Pending.Add(Owner);
						}
					}
				}
			}
		}
		return true;
	}

	namespace
	{
		// Depth ends the walk on a corrupt asset whose collapsed graphs contain each other.
		void CollectFreeCommentBoxEntries(FBlueprintDslOps& Ops, UEdGraph* Graph, int32 Depth, TArray<UEdGraphNode*>& OutEntries)
		{
			if (!Graph || Depth > 32)
			{
				return;
			}
			for (UEdGraphNode* Node : Ops.GetNodes(Graph))
			{
				// A collapsed graph with exec pins reads on its own; one without dissolves into its parent, entries and all.
				if (UEdGraph* Bound = CollapsedGraphOf(Node); Bound && !IsCollapsedAnchor(Node))
				{
					CollectFreeCommentBoxEntries(Ops, Bound, Depth + 1, OutEntries);
					continue;
				}
				const FBlueprintDslNodeInfo Info = Ops.GetNodeInfo(Node);
				if (IsEntryNode(Info) && HasStatementBody(Info) && !LinksOnlyGhostNodes(*Node))
				{
					OutEntries.Add(Node);
				}
			}
		}
	}

	TArray<UEdGraphNode*> FreeCommentBoxEntries(FBlueprintDslOps& Ops, UEdGraph* Graph)
	{
		TArray<UEdGraphNode*> Entries;
		CollectFreeCommentBoxEntries(Ops, Graph, 0, Entries);
		return Entries;
	}

	void SortFreeCommentBoxes(const UEdGraphNode& Entry, TArray<UEdGraphNode*>& Boxes)
	{
		Algo::StableSort(Boxes, [&Entry](const UEdGraphNode* A, const UEdGraphNode* B)
		{
			const int64 DistanceA = FreeBoxDistance(*A, Entry);
			const int64 DistanceB = FreeBoxDistance(*B, Entry);
			return DistanceA != DistanceB ? DistanceA < DistanceB : A->GetPathName() < B->GetPathName();
		});
	}

	int32 CommentTitleExtension(int32 FromFontSize, int32 ToFontSize)
	{
		return FMath::Clamp((ToFontSize - FromFontSize) * 2, 0, 250);
	}

	bool PlaceFreeCommentBoxes(FBlueprintDslOps& Ops, UEdGraph* Graph, const UEdGraphNode& Entry, TArrayView<UEdGraphNode* const> Boxes)
	{
		constexpr int32 StepX = FreeCommentBoxWidth + FreeCommentBoxGap;
		constexpr int32 StepY = FreeCommentBoxHeight + FreeCommentBoxGap;
		// Slots at least this many steps past every node, so the search reaches the open space around the graph.
		constexpr int32 SlotMargin = 2;
		const TArray<UEdGraphNode*> GraphNodes = Ops.GetNodes(Graph);
		const TArray<UEdGraphNode*> Entries = FreeCommentBoxEntries(Ops, Graph);
		// The other free-standing boxes, which a placed box must not overlap.
		TArray<FIntRect> Taken;
		for (UEdGraphNode* Box : Ops.ListCommentBoxes(Graph))
		{
			if (!Boxes.Contains(Box) && IsFreeCommentBox(Box, GraphNodes))
			{
				Taken.Emplace(Box->NodePosX, Box->NodePosY, Box->NodePosX + Box->NodeWidth, Box->NodePosY + Box->NodeHeight);
			}
		}
		// Slot (Column, Row) sits Column + 1 steps left of the entry and Row steps above it; negative values go right and below.
		int64 MinX = Entry.NodePosX;
		int64 MaxX = Entry.NodePosX;
		int64 MinY = Entry.NodePosY;
		int64 MaxY = Entry.NodePosY;
		for (const UEdGraphNode* Node : GraphNodes)
		{
			// The boxes being placed wait far left of the graph and must not stretch the search out to there.
			if (Boxes.Contains(Node))
			{
				continue;
			}
			MinX = FMath::Min<int64>(MinX, Node->NodePosX);
			MaxX = FMath::Max<int64>(MaxX, int64(Node->NodePosX) + FMath::Max(Node->NodeWidth, 0));
			MinY = FMath::Min<int64>(MinY, Node->NodePosY);
			MaxY = FMath::Max<int64>(MaxY, int64(Node->NodePosY) + FMath::Max(Node->NodeHeight, 0));
		}
		const int32 MaxColumn = int32((Entry.NodePosX - MinX) / StepX) + SlotMargin;
		const int32 MinColumn = -int32((MaxX - Entry.NodePosX) / StepX) - SlotMargin;
		const int32 MaxRow = int32((Entry.NodePosY - MinY) / StepY) + SlotMargin;
		const int32 MinRow = -int32((MaxY - Entry.NodePosY) / StepY) - SlotMargin;
		const auto SlotDistance = [&Entry](const FIntPoint& Slot)
		{
			const int64 Dx = FMath::Max3<int64>(int64(Slot.X) - Entry.NodePosX, 0, int64(Entry.NodePosX) - (int64(Slot.X) + FreeCommentBoxWidth));
			const int64 Dy = FMath::Max3<int64>(int64(Slot.Y) - Entry.NodePosY, 0, int64(Entry.NodePosY) - (int64(Slot.Y) + FreeCommentBoxHeight));
			return Dx * Dx + Dy * Dy;
		};
		/** Slots left of the entry along its row and the rows above come first, nearest first, as Read orders an entry's
		 *  boxes; the rest of the graph and a margin around it follow, nearest first, for an entry crowded on that side. */
		struct FSlot
		{
			FIntPoint Position;
			int64 Distance = 0;
			bool bPreferred = false;
		};
		TArray<FSlot> Slots;
		Slots.Reserve((int64(MaxColumn) - MinColumn + 1) * (int64(MaxRow) - MinRow + 1));
		for (int32 Row = MinRow; Row <= MaxRow; ++Row)
		{
			for (int32 Column = MinColumn; Column <= MaxColumn; ++Column)
			{
				const FIntPoint Position(Entry.NodePosX - (Column + 1) * StepX, Entry.NodePosY - Row * StepY);
				Slots.Add({ Position, SlotDistance(Position), Column >= 0 && Row >= 0 });
			}
		}
		Algo::StableSort(Slots, [](const FSlot& A, const FSlot& B)
		{
			return A.bPreferred != B.bPreferred ? A.bPreferred : A.Distance < B.Distance;
		});
		int32 NextSlot = 0;
		int64 LastDistance = -1;
		for (UEdGraphNode* Box : Boxes)
		{
			Box->Modify();
			const UEdGraphNode_Comment* Comment = Cast<UEdGraphNode_Comment>(Box);
			const int32 TitleExtension = Comment
				? CommentTitleExtension(GetDefault<UEdGraphNode_Comment>()->GetFontSize(), Comment->GetFontSize())
				: 0;
			Box->NodeWidth = FreeCommentBoxWidth;
			Box->NodeHeight = FreeCommentBoxHeight + TitleExtension;
			bool bPlaced = false;
			for (; NextSlot < Slots.Num() && !bPlaced; ++NextSlot)
			{
				// Each box sits farther from the entry than the one before it, so Read keeps their text order.
				const FSlot& Slot = Slots[NextSlot];
				if (Slot.Distance <= LastDistance)
				{
					continue;
				}
				Box->NodePosX = Slot.Position.X;
				Box->NodePosY = Slot.Position.Y - TitleExtension;
				const FIntRect Rect(Box->NodePosX, Box->NodePosY, Box->NodePosX + Box->NodeWidth, Box->NodePosY + Box->NodeHeight);
				bPlaced = !Taken.ContainsByPredicate([&Rect](const FIntRect& Other) { return Rect.Intersect(Other); })
					&& IsFreeCommentBox(Box, GraphNodes) && FreeCommentBoxEntry(Box, Entries) == &Entry;
				if (bPlaced)
				{
					LastDistance = Slot.Distance;
				}
			}
			if (!bPlaced)
			{
				return false;
			}
			Taken.Emplace(Box->NodePosX, Box->NodePosY, Box->NodePosX + Box->NodeWidth, Box->NodePosY + Box->NodeHeight);
		}
		return true;
	}

	bool IsTracksSection(const FDslForm& Form)
	{
		return Form.Kind == EDslFormKind::List && !Form.Items.IsEmpty() && IsSymbolNamed(Form.Items[0], TracksSectionHead);
	}

	bool MakeTracksSection(const FBlueprintDslTimelineTracks& Tracks, FDslForm& OutSection)
	{
		const float Length = Tracks.Length.Get(DefaultTimelineLength);
		if (Tracks.FloatTracks.IsEmpty() && Tracks.EventTracks.IsEmpty() && Length == DefaultTimelineLength && !Tracks.bLengthFromLastKeyframe)
		{
			return false;
		}
		OutSection = FDslForm::MakeList({ FDslForm::MakeSymbol(TracksSectionHead), FDslForm::MakeSymbol(TEXT(":length")),
			Tracks.bLengthFromLastKeyframe ? FDslForm::MakeSymbol(LastKeyframeLength) : NumberForm(Length) });
		for (const FBlueprintDslTimelineTracks::FFloatTrack& Track : Tracks.FloatTracks)
		{
			FDslForm Item = FDslForm::MakeList({ FDslForm::MakeSymbol(TEXT("float")), FDslForm::MakeExternalName(Track.Name) });
			for (const TPair<float, float>& Key : Track.Keys)
			{
				Item.Items.Add(FDslForm::MakeList({ NumberForm(Key.Key), NumberForm(Key.Value) }));
			}
			OutSection.Items.Add(MoveTemp(Item));
		}
		for (const FBlueprintDslTimelineTracks::FEventTrack& Track : Tracks.EventTracks)
		{
			FDslForm Item = FDslForm::MakeList({ FDslForm::MakeSymbol(TEXT("event")), FDslForm::MakeExternalName(Track.Name) });
			for (const float Time : Track.Times)
			{
				Item.Items.Add(NumberForm(Time));
			}
			OutSection.Items.Add(MoveTemp(Item));
		}
		return true;
	}

	bool ParseTracksSection(const FDslForm& Section, FBlueprintDslTimelineTracks& OutTracks, FString& OutError)
	{
		OutTracks = FBlueprintDslTimelineTracks();
		int32 Index = 1;
		while (Section.Items.IsValidIndex(Index) && Section.Items[Index].IsKeyword())
		{
			const FDslForm& Key = Section.Items[Index];
			float Length = 0.f;
			if (!Key.StringValue.Equals(TEXT(":length"), ESearchCase::CaseSensitive))
			{
				OutError = FString::Printf(TEXT("(tracks ...) takes only the keyword :length, got %s. The section is %s."), *DescribeForm(Key), TracksShape);
				return false;
			}
			if (Section.Items.IsValidIndex(Index + 1) && IsSymbolNamed(Section.Items[Index + 1], LastKeyframeLength))
			{
				OutTracks.Length.Reset();
				OutTracks.bLengthFromLastKeyframe = true;
				Index += 2;
				continue;
			}
			if (!Section.Items.IsValidIndex(Index + 1) || !TakeNumber(Section.Items[Index + 1], Length) || Length <= MinTimelineLength)
			{
				OutError = FString::Printf(TEXT("(tracks ...) :length takes a finite number of seconds greater than %s, the timeline editor's minimum, or %s to end at the last keyframe."),
					*CanonicalFloatText(MinTimelineLength), LastKeyframeLength);
				return false;
			}
			OutTracks.Length = Length;
			OutTracks.bLengthFromLastKeyframe = false;
			Index += 2;
		}
		for (; Index < Section.Items.Num(); ++Index)
		{
			const FDslForm& Item = Section.Items[Index];
			const bool bFloat = Item.Kind == EDslFormKind::List && Item.Items.Num() >= 2 && IsSymbolNamed(Item.Items[0], TEXT("float"));
			const bool bEvent = Item.Kind == EDslFormKind::List && Item.Items.Num() >= 2 && IsSymbolNamed(Item.Items[0], TEXT("event"));
			FString Name;
			if ((!bFloat && !bEvent) || !Forms::TryNameText(Item.Items[1], Name))
			{
				OutError = FString::Printf(TEXT("(tracks ...) holds (float `Name` (time value) ...) and (event `Name` time ...) items, got %s. The section is %s."),
					*DescribeForm(Item), TracksShape);
				return false;
			}
			FString NameError;
			if (!UE::BlueprintReferences::CheckNameLength(Name, NameError))
			{
				OutError = FString::Printf(TEXT("A timeline track name becomes an FName: %s Give the track a shorter name."), *NameError);
				return false;
			}
			if (bFloat)
			{
				FBlueprintDslTimelineTracks::FFloatTrack& Track = OutTracks.FloatTracks.Add_GetRef({ Name, {} });
				for (int32 KeyIndex = 2; KeyIndex < Item.Items.Num(); ++KeyIndex)
				{
					const FDslForm& Key = Item.Items[KeyIndex];
					float Time = 0.f;
					float Value = 0.f;
					if (Key.Kind != EDslFormKind::List || Key.Items.Num() != 2 || !TakeNumber(Key.Items[0], Time) || !TakeNumber(Key.Items[1], Value))
					{
						OutError = FString::Printf(TEXT("A key of the float track `%s` is (time value) with two finite numbers, got %s."), *Name, *DescribeForm(Key));
						return false;
					}
					Track.Keys.Emplace(Time, Value);
				}
			}
			else
			{
				FBlueprintDslTimelineTracks::FEventTrack& Track = OutTracks.EventTracks.Add_GetRef({ Name, {} });
				for (int32 KeyIndex = 2; KeyIndex < Item.Items.Num(); ++KeyIndex)
				{
					float Time = 0.f;
					if (!TakeNumber(Item.Items[KeyIndex], Time))
					{
						OutError = FString::Printf(TEXT("A key of the event track `%s` is a finite time in seconds, got %s."), *Name, *DescribeForm(Item.Items[KeyIndex]));
						return false;
					}
					Track.Times.Add(Time);
				}
			}
		}
		return true;
	}
}
