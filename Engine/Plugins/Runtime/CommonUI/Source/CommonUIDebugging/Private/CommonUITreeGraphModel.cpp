// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "CommonUITreeGraphModel.h"
#include "Algo/Reverse.h"
#include "CommonUIDebuggingTypes.h"
#include "Containers/BitArray.h"
#include "CoreGlobals.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/CString.h"
#include "Misc/ConfigCacheIni.h"
#include "Templates/Function.h"
#include "Templates/UnrealTemplate.h"

const TCHAR* const FCommonUITreeGraphPrefs::ConfigSection = TEXT("CommonUITreeGraphWindow");

namespace CommonUITreeGraphPrivate
{
	static constexpr float FitMargin = 60.0f;
	static constexpr float FitMinScale = 0.08f;
	static constexpr float FitMaxScale = 1.6f;
	static constexpr float ZoomStep = 1.12f;
	static constexpr float ZoomMinScale = 0.06f;
	static constexpr float ZoomMaxScale = 3.0f;
	static constexpr float ReadableMinScale = 0.7f;
	static constexpr float ReadableMaxScale = 1.3f;
	static constexpr float ReadableScale = 1.0f;

	/** Half-size of the square hit box around the chevron glyph. */
	static constexpr float ChevronHitHalfSize = 10.0f;
	static constexpr float ChevronGlyphSize = 12.0f;
	static constexpr float ChevronRightInset = 18.0f;

	static FString FormatFloat(float Value)
	{
		return FString::SanitizeFloat(Value, 0);
	}

	/** Post-order cross-axis placement of one root's subtree: leaves take consecutive slots, parents center over their children. */
	static void PlaceSubtree(const FCommonUITreeGraphVisible& Visible, int32 RootSlot, float CrossSize, float SiblingGap, TArray<float>& OutCross, float& InOutCursor)
	{
		// Explicit stack: a deep activatable stack would otherwise recurse once per level.
		struct FFrame
		{
			int32 Slot;
			bool bChildrenPlaced;
		};
		TArray<FFrame> Pending;
		Pending.Push({ RootSlot, false });

		while (Pending.Num() > 0)
		{
			const FFrame Frame = Pending.Last();
			const FCommonUITreeGraphVisible::FEntry& Entry = Visible.List[Frame.Slot];

			if (Entry.Children.Num() == 0)
			{
				OutCross[Frame.Slot] = InOutCursor;
				InOutCursor += CrossSize + SiblingGap;
				Pending.Pop();
				continue;
			}

			if (!Frame.bChildrenPlaced)
			{
				Pending.Last().bChildrenPlaced = true;
				// Pushed in reverse so the first child is placed first and takes the lowest slot.
				for (int32 ChildIndex = Entry.Children.Num() - 1; ChildIndex >= 0; --ChildIndex)
				{
					Pending.Push({ Entry.Children[ChildIndex], false });
				}
				continue;
			}

			const float First = OutCross[Entry.Children[0]];
			const float Last = OutCross[Entry.Children.Last()];
			OutCross[Frame.Slot] = (First + Last) * 0.5f;
			Pending.Pop();
		}
	}
}

const TCHAR* LexToString(ECommonUITreeGraphNodeState State)
{
	switch (State)
	{
	case ECommonUITreeGraphNodeState::Deactivated:                return TEXT("Deactivated");
	case ECommonUITreeGraphNodeState::ActivatedOutsideActiveRoot: return TEXT("ActivatedOutsideActiveRoot");
	case ECommonUITreeGraphNodeState::Activated:                  return TEXT("Activated");
	case ECommonUITreeGraphNodeState::Leafmost:                   return TEXT("Leafmost");
	default:                                                      return TEXT("Unknown");
	}
}

const TCHAR* LexToString(ECommonUITreeGraphRootKind Kind)
{
	switch (Kind)
	{
	case ECommonUITreeGraphRootKind::Standard:     return TEXT("Standard");
	case ECommonUITreeGraphRootKind::ActionDomain: return TEXT("ActionDomain");
	default:                                       return TEXT("Unknown");
	}
}

const TCHAR* LexToString(ECommonUITreeGraphOrientation Orientation)
{
	return Orientation == ECommonUITreeGraphOrientation::LeftToRight ? TEXT("lr") : TEXT("td");
}

bool LexTryParseString(ECommonUITreeGraphOrientation& OutOrientation, const TCHAR* Buffer)
{
	if (FCString::Stricmp(Buffer, TEXT("lr")) == 0)
	{
		OutOrientation = ECommonUITreeGraphOrientation::LeftToRight;
		return true;
	}
	if (FCString::Stricmp(Buffer, TEXT("td")) == 0)
	{
		OutOrientation = ECommonUITreeGraphOrientation::TopDown;
		return true;
	}
	return false;
}

void FCommonUITreeGraphPrefs::Clamp()
{
	NodeWidth = FMath::Clamp(NodeWidth, 120.0f, 420.0f);
	NodeHeight = FMath::Clamp(NodeHeight, 32.0f, 90.0f);
	LevelGap = FMath::Clamp(LevelGap, 16.0f, 200.0f);
	SiblingGap = FMath::Clamp(SiblingGap, 4.0f, 120.0f);
	RootGap = FMath::Max(RootGap, 0.0f);
	Curve = FMath::Clamp(Curve, 0.0f, 1.0f);
	MaxDepth = FMath::Clamp(MaxDepth, 0, 40);
	PollMs = FMath::Clamp(PollMs, 100, 5000);
	DetailsWidth = FMath::Clamp(DetailsWidth, 200.0f, 560.0f);
}

void FCommonUITreeGraphPrefs::Load(const TCHAR* Section)
{
	if (!GConfig)
	{
		return;
	}

	FString OrientationText;
	if (GConfig->GetString(Section, TEXT("Orientation"), OrientationText, GEditorPerProjectIni))
	{
		LexTryParseString(Orientation, *OrientationText);
	}
	GConfig->GetFloat(Section, TEXT("NodeWidth"), NodeWidth, GEditorPerProjectIni);
	GConfig->GetFloat(Section, TEXT("NodeHeight"), NodeHeight, GEditorPerProjectIni);
	GConfig->GetFloat(Section, TEXT("LevelGap"), LevelGap, GEditorPerProjectIni);
	GConfig->GetFloat(Section, TEXT("SiblingGap"), SiblingGap, GEditorPerProjectIni);
	GConfig->GetFloat(Section, TEXT("RootGap"), RootGap, GEditorPerProjectIni);
	GConfig->GetFloat(Section, TEXT("Curve"), Curve, GEditorPerProjectIni);
	GConfig->GetInt(Section, TEXT("PollMs"), PollMs, GEditorPerProjectIni);
	GConfig->GetBool(Section, TEXT("ShowDeactivated"), bShowDeactivated, GEditorPerProjectIni);
	GConfig->GetBool(Section, TEXT("ShowBindings"), bShowBindings, GEditorPerProjectIni);
	GConfig->GetBool(Section, TEXT("ShowLayer"), bShowLayer, GEditorPerProjectIni);
	GConfig->GetInt(Section, TEXT("MaxDepth"), MaxDepth, GEditorPerProjectIni);
	GConfig->GetBool(Section, TEXT("DimUnmatched"), bDimUnmatched, GEditorPerProjectIni);
	GConfig->GetFloat(Section, TEXT("DetailsWidth"), DetailsWidth, GEditorPerProjectIni);
	GConfig->GetInt(Section, TEXT("ActivePlayer"), ActivePlayer, GEditorPerProjectIni);

	Clamp();
}

void FCommonUITreeGraphPrefs::Save(const TCHAR* Section) const
{
	if (!GConfig)
	{
		return;
	}

	GConfig->SetString(Section, TEXT("Orientation"), LexToString(Orientation), GEditorPerProjectIni);
	GConfig->SetFloat(Section, TEXT("NodeWidth"), NodeWidth, GEditorPerProjectIni);
	GConfig->SetFloat(Section, TEXT("NodeHeight"), NodeHeight, GEditorPerProjectIni);
	GConfig->SetFloat(Section, TEXT("LevelGap"), LevelGap, GEditorPerProjectIni);
	GConfig->SetFloat(Section, TEXT("SiblingGap"), SiblingGap, GEditorPerProjectIni);
	GConfig->SetFloat(Section, TEXT("RootGap"), RootGap, GEditorPerProjectIni);
	GConfig->SetFloat(Section, TEXT("Curve"), Curve, GEditorPerProjectIni);
	GConfig->SetInt(Section, TEXT("PollMs"), PollMs, GEditorPerProjectIni);
	GConfig->SetBool(Section, TEXT("ShowDeactivated"), bShowDeactivated, GEditorPerProjectIni);
	GConfig->SetBool(Section, TEXT("ShowBindings"), bShowBindings, GEditorPerProjectIni);
	GConfig->SetBool(Section, TEXT("ShowLayer"), bShowLayer, GEditorPerProjectIni);
	GConfig->SetInt(Section, TEXT("MaxDepth"), MaxDepth, GEditorPerProjectIni);
	GConfig->SetBool(Section, TEXT("DimUnmatched"), bDimUnmatched, GEditorPerProjectIni);
	GConfig->SetFloat(Section, TEXT("DetailsWidth"), DetailsWidth, GEditorPerProjectIni);
	GConfig->SetInt(Section, TEXT("ActivePlayer"), ActivePlayer, GEditorPerProjectIni);
}

void FCommonUITreeGraphView::Fit(const FBox2f& Bounds, const FVector2f& CanvasSize)
{
	using namespace CommonUITreeGraphPrivate;

	const float Width = FMath::Max(Bounds.Max.X - Bounds.Min.X, 1.0f);
	const float Height = FMath::Max(Bounds.Max.Y - Bounds.Min.Y, 1.0f);
	Scale = FMath::Clamp(FMath::Min((CanvasSize.X - FitMargin) / Width, (CanvasSize.Y - FitMargin) / Height), FitMinScale, FitMaxScale);
	Offset.X = (CanvasSize.X - Width * Scale) * 0.5f - Bounds.Min.X * Scale;
	Offset.Y = (CanvasSize.Y - Height * Scale) * 0.5f - Bounds.Min.Y * Scale;
}

void FCommonUITreeGraphView::ZoomAt(const FVector2f& Cursor, float WheelDelta)
{
	using namespace CommonUITreeGraphPrivate;

	if (WheelDelta == 0.0f)
	{
		return;
	}

	const float Factor = WheelDelta > 0.0f ? ZoomStep : 1.0f / ZoomStep;
	const float Next = FMath::Clamp(Scale * Factor, ZoomMinScale, ZoomMaxScale);
	Offset = Cursor - (Cursor - Offset) * (Next / Scale);
	Scale = Next;
}

void FCommonUITreeGraphView::CenterOn(const FBox2f& NodeRect, const FVector2f& CanvasSize)
{
	using namespace CommonUITreeGraphPrivate;

	if (Scale < ReadableMinScale || Scale > ReadableMaxScale)
	{
		Scale = ReadableScale;
	}
	Offset = CanvasSize * 0.5f - NodeRect.GetCenter() * Scale;
}

FVector2f FCommonUITreeGraphView::GraphToCanvas(const FVector2f& GraphPoint) const
{
	return GraphPoint * Scale + Offset;
}

FVector2f FCommonUITreeGraphView::CanvasToGraph(const FVector2f& CanvasPoint) const
{
	return (CanvasPoint - Offset) / Scale;
}

void FCommonUITreeGraphChangeTracker::Note(const FCommonUITreeGraph& Graph, double Now)
{
	NodeKeys.Reset(Graph.Nodes.Num());
	TSet<FString> Seen;
	Seen.Reserve(Graph.Nodes.Num());
	for (int32 NodeIndex = 0; NodeIndex < Graph.Nodes.Num(); ++NodeIndex)
	{
		const FString& ParsedKey = Graph.Nodes[NodeIndex].Key;
		const FString& NodeKey = NodeKeys.Add_GetRef(ParsedKey.IsEmpty() ? CommonUITreeGraph::MakeNodeKey(Graph, NodeIndex) : ParsedKey);
		Seen.Add(NodeKey);

		const ECommonUITreeGraphNodeState State = Graph.Nodes[NodeIndex].State;
		if (const ECommonUITreeGraphNodeState* Previous = PreviousStates.Find(NodeKey))
		{
			if (*Previous != State)
			{
				ChangedAt.Add(NodeKey, Now);
			}
		}
		PreviousStates.Add(NodeKey, State);
	}

	TArray<FString> Departed;
	for (const TPair<FString, ECommonUITreeGraphNodeState>& Pair : PreviousStates)
	{
		if (!Seen.Contains(Pair.Key))
		{
			Departed.Add(Pair.Key);
		}
	}
	for (const FString& NodeKey : Departed)
	{
		PreviousStates.Remove(NodeKey);
		ChangedAt.Remove(NodeKey);
	}
}

void FCommonUITreeGraphChangeTracker::Reset()
{
	PreviousStates.Reset();
	ChangedAt.Reset();
	NodeKeys.Reset();
}

bool FCommonUITreeGraphChangeTracker::IsFresh(int32 NodeIndex, double Now) const
{
	return GetFreshAlpha(NodeIndex, Now) > 0.0f;
}

float FCommonUITreeGraphChangeTracker::GetFreshAlpha(int32 NodeIndex, double Now) const
{
	if (!NodeKeys.IsValidIndex(NodeIndex))
	{
		return 0.0f;
	}
	const double* Changed = ChangedAt.Find(NodeKeys[NodeIndex]);
	if (!Changed)
	{
		return 0.0f;
	}
	const double Elapsed = Now - *Changed;
	if (Elapsed < 0.0 || Elapsed >= FreshSeconds)
	{
		return 0.0f;
	}
	return static_cast<float>(1.0 - Elapsed / FreshSeconds);
}

bool FCommonUITreeGraphChangeTracker::HasAnyFresh(double Now) const
{
	for (const TPair<FString, double>& Pair : ChangedAt)
	{
		const double Elapsed = Now - Pair.Value;
		if (Elapsed >= 0.0 && Elapsed < FreshSeconds)
		{
			return true;
		}
	}
	return false;
}

namespace CommonUITreeGraph
{
	const TCHAR* const InvalidNodeName = TEXT("!!INVALID NODE!!");

	FCommonUITreeGraph BuildGraphFromSnapshot(const FCommonUITreeSnapshot& Snapshot)
	{
		FCommonUITreeGraph Graph;

		Graph.Nodes.Reserve(Snapshot.TreeNodes.Num());
		for (const FCommonUITreeNodeInfo& Info : Snapshot.TreeNodes)
		{
			const int32 Index = Graph.Nodes.Num();
			FCommonUITreeGraphNode& Node = Graph.Nodes.AddDefaulted_GetRef();
			// An invalid node has no widget left to name it, but it still occupies a slot in the tree.
			Node.WidgetName = Info.bIsInvalid ? InvalidNodeName : Info.WidgetName;
			Node.bIsActivated = Info.bIsActivated;
			Node.bSupportsActivationFocus = Info.bSupportsActivationFocus;
			Node.bIsInvalid = Info.bIsInvalid;
			Node.PaintLayer = Info.PaintLayer;
			Node.NumBindings = Info.NumActionBindings;
			Node.Depth = Info.Depth;
			// A parent that is not already built is no parent: the tree stays acyclic however the
			// snapshot came in, and the walks over it below and in MakeNodeKey always terminate.
			Node.Parent = Info.ParentIndex >= 0 && Info.ParentIndex < Index ? Info.ParentIndex : INDEX_NONE;

			Node.Bindings.Reserve(Info.Bindings.Num());
			for (const FCommonUITreeBindingInfo& BindingInfo : Info.Bindings)
			{
				FCommonUITreeGraphBinding& Binding = Node.Bindings.AddDefaulted_GetRef();
				Binding.ActionName = BindingInfo.ActionName;
				Binding.InputMode = BindingInfo.InputMode;
				Binding.bDisplayInActionBar = BindingInfo.bDisplayInActionBar;
			}
		}

		// Every parent precedes its children, so one forward pass leaves each child list in tree order.
		for (int32 NodeIndex = 0; NodeIndex < Graph.Nodes.Num(); ++NodeIndex)
		{
			const int32 Parent = Graph.Nodes[NodeIndex].Parent;
			if (Parent != INDEX_NONE)
			{
				Graph.Nodes[Parent].Children.Add(NodeIndex);
			}
		}

		Graph.Roots.Reserve(Snapshot.TreeRoots.Num());
		for (const FCommonUITreeRootInfo& RootInfo : Snapshot.TreeRoots)
		{
			if (!Graph.Nodes.IsValidIndex(RootInfo.NodeIndex))
			{
				continue;
			}
			FCommonUITreeGraphRoot& Root = Graph.Roots.AddDefaulted_GetRef();
			Root.NodeIndex = RootInfo.NodeIndex;
			Root.DomainName = RootInfo.DomainName;
			Root.Kind = RootInfo.DomainName.IsEmpty() ? ECommonUITreeGraphRootKind::Standard : ECommonUITreeGraphRootKind::ActionDomain;
			Root.bIsActiveRoot = RootInfo.bIsActiveRoot;
		}

		// Keys read the roots, so they come last.
		for (int32 NodeIndex = 0; NodeIndex < Graph.Nodes.Num(); ++NodeIndex)
		{
			Graph.Nodes[NodeIndex].Key = MakeNodeKey(Graph, NodeIndex);
		}

		return Graph;
	}

	FString MakeNodeKey(const FCommonUITreeGraph& Graph, int32 NodeIndex)
	{
		if (!Graph.Nodes.IsValidIndex(NodeIndex))
		{
			return FString();
		}

		// Collected leaf-first, then reversed. Only same-named siblings get an ordinal.
		TArray<FString> Segments;
		FString RootDomain;
		int32 Current = NodeIndex;
		while (Graph.Nodes.IsValidIndex(Current))
		{
			const FCommonUITreeGraphNode& Node = Graph.Nodes[Current];
			const bool bIsRoot = !Graph.Nodes.IsValidIndex(Node.Parent);
			FString Domain;
			int32 Ordinal = 0;
			if (bIsRoot)
			{
				const FCommonUITreeGraphRoot* Root = Graph.Roots.FindByPredicate([Current](const FCommonUITreeGraphRoot& Candidate)
				{
					return Candidate.NodeIndex == Current;
				});
				Domain = Root ? Root->DomainName : FString();
				for (const FCommonUITreeGraphRoot& Candidate : Graph.Roots)
				{
					if (Candidate.NodeIndex == Current)
					{
						break;
					}
					if (Candidate.DomainName == Domain
						&& Graph.Nodes.IsValidIndex(Candidate.NodeIndex)
						&& Graph.Nodes[Candidate.NodeIndex].WidgetName == Node.WidgetName)
					{
						++Ordinal;
					}
				}
			}
			else
			{
				for (const int32 Sibling : Graph.Nodes[Node.Parent].Children)
				{
					if (Sibling == Current)
					{
						break;
					}
					if (Graph.Nodes[Sibling].WidgetName == Node.WidgetName)
					{
						++Ordinal;
					}
				}
			}

			Segments.Add(Ordinal > 0 ? FString::Printf(TEXT("%s#%d"), *Node.WidgetName, Ordinal) : Node.WidgetName);
			if (bIsRoot)
			{
				RootDomain = MoveTemp(Domain);
				break;
			}
			Current = Node.Parent;
		}

		Algo::Reverse(Segments);
		const FString Path = FString::Join(Segments, TEXT("/"));
		return RootDomain.IsEmpty() ? Path : RootDomain + TEXT(":") + Path;
	}

	FString MakeFocusCaption(const FCommonUIFocusState& FocusState)
	{
		if (!FocusState.FocusedUMGWidgetName.IsEmpty())
		{
			return FocusState.FocusedUMGWidgetClass.IsEmpty()
				? FocusState.FocusedUMGWidgetName
				: FString::Printf(TEXT("%s (%s)"), *FocusState.FocusedUMGWidgetName, *FocusState.FocusedUMGWidgetClass);
		}
		if (!FocusState.FocusedUMGWidgetClass.IsEmpty())
		{
			return FocusState.FocusedUMGWidgetClass;
		}
		if (!FocusState.FocusedSlateWidgetType.IsEmpty())
		{
			return FString::Printf(TEXT("%s (Slate)"), *FocusState.FocusedSlateWidgetType);
		}
		return FString();
	}

	FCommonUITreeGraphFocusInput MakeFocusInput(const FCommonUIFocusState& FocusState)
	{
		FCommonUITreeGraphFocusInput Input;
		Input.OwnerName = FocusState.FocusedOwningActivatableName;
		Input.OwnerClass = FocusState.FocusedOwningActivatableClass;
		Input.Caption = MakeFocusCaption(FocusState);
		return Input;
	}

	void ClassifyNodes(FCommonUITreeGraph& Graph, const FString& LeafmostName, const FCommonUITreeGraphFocusInput& Focus)
	{
		for (FCommonUITreeGraphNode& Node : Graph.Nodes)
		{
			Node.State = Node.bIsActivated ? ECommonUITreeGraphNodeState::Activated : ECommonUITreeGraphNodeState::Deactivated;
			Node.bIsActiveRootNode = false;
			Node.bOwnsFocus = false;
			Node.bFocusMatchedByClass = false;
			Node.FocusCaption.Reset();
		}

		// Activated under a non-active root is unreachable, a distinct state from deactivated.
		TArray<int32> Pending;
		for (const FCommonUITreeGraphRoot& Root : Graph.Roots)
		{
			if (Root.bIsActiveRoot)
			{
				continue;
			}
			Pending.Reset();
			Pending.Add(Root.NodeIndex);
			while (Pending.Num() > 0)
			{
				const int32 Index = Pending.Pop();
				if (!Graph.Nodes.IsValidIndex(Index))
				{
					continue;
				}
				FCommonUITreeGraphNode& Node = Graph.Nodes[Index];
				if (Node.State == ECommonUITreeGraphNodeState::Activated)
				{
					Node.State = ECommonUITreeGraphNodeState::ActivatedOutsideActiveRoot;
				}
				Pending.Append(Node.Children);
			}
		}

		for (const FCommonUITreeGraphRoot& Root : Graph.Roots)
		{
			if (Root.bIsActiveRoot && Graph.Nodes.IsValidIndex(Root.NodeIndex))
			{
				Graph.Nodes[Root.NodeIndex].bIsActiveRootNode = true;
			}
		}

		// Names repeat across roots and domains, so a match under the active root wins; the whole
		// graph is searched only when nothing there matches.
		TBitArray<> InActiveRoot(false, Graph.Nodes.Num());
		for (const FCommonUITreeGraphRoot& Root : Graph.Roots)
		{
			if (!Root.bIsActiveRoot)
			{
				continue;
			}
			Pending.Reset();
			Pending.Add(Root.NodeIndex);
			while (Pending.Num() > 0)
			{
				const int32 Index = Pending.Pop();
				if (!Graph.Nodes.IsValidIndex(Index))
				{
					continue;
				}
				InActiveRoot[Index] = true;
				Pending.Append(Graph.Nodes[Index].Children);
			}
		}

		// The router has one leafmost node and one focus owner, so a name resolves to a single node.
		const auto FindBestMatch = [&Graph, &InActiveRoot](TFunctionRef<bool(const FCommonUITreeGraphNode&)> Matches) -> int32
			{
				int32 BestIndex = INDEX_NONE;
				int32 BestTier = MAX_int32;
				for (int32 Index = 0; Index < Graph.Nodes.Num(); ++Index)
				{
					const FCommonUITreeGraphNode& Node = Graph.Nodes[Index];
					if (!Matches(Node))
					{
						continue;
					}
					const int32 Tier = (InActiveRoot[Index] ? 0 : 2) + (Node.bIsActivated ? 0 : 1);
					if (Tier < BestTier)
					{
						BestIndex = Index;
						BestTier = Tier;
					}
				}
				return BestIndex;
			};

		if (!LeafmostName.IsEmpty())
		{
			const int32 LeafmostIndex = FindBestMatch([&LeafmostName](const FCommonUITreeGraphNode& Node)
				{
					return Node.WidgetName == LeafmostName;
				});
			if (LeafmostIndex != INDEX_NONE)
			{
				Graph.Nodes[LeafmostIndex].State = ECommonUITreeGraphNodeState::Leafmost;
			}
		}

		int32 OwnerIndex = INDEX_NONE;
		if (!Focus.OwnerName.IsEmpty())
		{
			OwnerIndex = FindBestMatch([&Focus](const FCommonUITreeGraphNode& Node)
				{
					return Node.WidgetName == Focus.OwnerName;
				});
		}

		// The class fallback only finds default-named widgets, so it is flagged as inexact.
		bool bMatchedByClass = false;
		if (OwnerIndex == INDEX_NONE && !Focus.OwnerClass.IsEmpty())
		{
			const FString ClassPrefix = Focus.OwnerClass + TEXT("_");
			OwnerIndex = FindBestMatch([&Focus, &ClassPrefix](const FCommonUITreeGraphNode& Node)
				{
					return Node.WidgetName == Focus.OwnerClass || Node.WidgetName.StartsWith(ClassPrefix, ESearchCase::CaseSensitive);
				});
			bMatchedByClass = OwnerIndex != INDEX_NONE;
		}

		if (OwnerIndex != INDEX_NONE)
		{
			FCommonUITreeGraphNode& Owner = Graph.Nodes[OwnerIndex];
			Owner.bOwnsFocus = true;
			Owner.bFocusMatchedByClass = bMatchedByClass;
			Owner.FocusCaption = Focus.Caption;
		}
	}

	bool MatchesFilter(const FString& WidgetName, const FString& FilterText)
	{
		return FilterText.IsEmpty() || WidgetName.Contains(FilterText, ESearchCase::IgnoreCase);
	}

	FCommonUITreeGraphVisible BuildVisibleNodes(const FCommonUITreeGraph& Graph, const FCommonUITreeGraphPrefs& Prefs, const TSet<FString>& Collapsed)
	{
		FCommonUITreeGraphVisible Visible;

		struct FPending
		{
			int32 NodeIndex;
			int32 ParentSlot;
			int32 Depth;
		};
		TArray<FPending> Pending;

		// Roots are pushed in reverse so the list comes out in pre-order with the first root first.
		for (int32 RootIndex = Graph.Roots.Num() - 1; RootIndex >= 0; --RootIndex)
		{
			Pending.Push({ Graph.Roots[RootIndex].NodeIndex, INDEX_NONE, 0 });
		}

		while (Pending.Num() > 0)
		{
			const FPending Current = Pending.Pop();
			if (!Graph.Nodes.IsValidIndex(Current.NodeIndex))
			{
				continue;
			}
			const FCommonUITreeGraphNode& Node = Graph.Nodes[Current.NodeIndex];
			if (!Prefs.bShowDeactivated && Node.State == ECommonUITreeGraphNodeState::Deactivated)
			{
				continue;
			}
			if (Prefs.MaxDepth > 0 && Current.Depth >= Prefs.MaxDepth)
			{
				continue;
			}

			const int32 Slot = Visible.List.Num();
			FCommonUITreeGraphVisible::FEntry& Entry = Visible.List.AddDefaulted_GetRef();
			Entry.Source = Current.NodeIndex;
			Entry.Depth = Current.Depth;
			Entry.Parent = Current.ParentSlot;
			Visible.ByIndex.Add(Current.NodeIndex, Slot);
			if (Current.ParentSlot != INDEX_NONE)
			{
				Visible.List[Current.ParentSlot].Children.Add(Slot);
			}

			// Children the depth limit or the deactivated filter drop are never showable, so the chevron
			// only appears where expanding or collapsing changes what is drawn.
			TArray<int32, TInlineAllocator<16>> ShowableChildren;
			for (const int32 ChildNodeIndex : Node.Children)
			{
				if (!Graph.Nodes.IsValidIndex(ChildNodeIndex))
				{
					continue;
				}
				const FCommonUITreeGraphNode& Child = Graph.Nodes[ChildNodeIndex];
				const bool bDeactivatedHidden = !Prefs.bShowDeactivated && Child.State == ECommonUITreeGraphNodeState::Deactivated;
				const bool bBeyondDepth = Prefs.MaxDepth > 0 && Current.Depth + 1 >= Prefs.MaxDepth;
				if (!bDeactivatedHidden && !bBeyondDepth)
				{
					ShowableChildren.Add(ChildNodeIndex);
				}
			}
			Entry.bHasChildren = ShowableChildren.Num() > 0;

			if (Collapsed.Contains(Node.Key))
			{
				Entry.bCollapsed = true;
				Entry.HiddenChildren = Node.Children.Num();
				continue;
			}

			Entry.HiddenChildren = Node.Children.Num() - ShowableChildren.Num();
			for (int32 ChildIndex = ShowableChildren.Num() - 1; ChildIndex >= 0; --ChildIndex)
			{
				Pending.Push({ ShowableChildren[ChildIndex], Slot, Current.Depth + 1 });
			}
		}

		return Visible;
	}

	FBox2f LayoutTree(FCommonUITreeGraphVisible& Visible, const FCommonUITreeGraphPrefs& Prefs)
	{
		using namespace CommonUITreeGraphPrivate;

		const bool bHorizontal = Prefs.Orientation == ECommonUITreeGraphOrientation::LeftToRight;
		const float CrossSize = bHorizontal ? Prefs.NodeHeight : Prefs.NodeWidth;
		const float MainStep = (bHorizontal ? Prefs.NodeWidth : Prefs.NodeHeight) + Prefs.LevelGap;

		TArray<float> Cross;
		Cross.SetNumZeroed(Visible.List.Num());
		float Cursor = 0.0f;
		for (int32 Slot = 0; Slot < Visible.List.Num(); ++Slot)
		{
			if (Visible.List[Slot].Parent == INDEX_NONE)
			{
				PlaceSubtree(Visible, Slot, CrossSize, Prefs.SiblingGap, Cross, Cursor);
				Cursor += Prefs.RootGap;
			}
		}

		FBox2f Bounds(EForceInit::ForceInit);
		for (int32 Slot = 0; Slot < Visible.List.Num(); ++Slot)
		{
			FCommonUITreeGraphVisible::FEntry& Entry = Visible.List[Slot];
			const float Main = Entry.Depth * MainStep;
			Entry.X = bHorizontal ? Main : Cross[Slot];
			Entry.Y = bHorizontal ? Cross[Slot] : Main;
			Bounds += FVector2f(Entry.X, Entry.Y);
			Bounds += FVector2f(Entry.X + Prefs.NodeWidth, Entry.Y + Prefs.NodeHeight);
		}

		if (!Bounds.bIsValid)
		{
			Bounds = FBox2f(FVector2f::ZeroVector, FVector2f(1.0f, 1.0f));
		}
		return Bounds;
	}

	FBox2f MakeNodeRect(const FCommonUITreeGraphVisible::FEntry& Entry, const FCommonUITreeGraphPrefs& Prefs)
	{
		return FBox2f(FVector2f(Entry.X, Entry.Y), FVector2f(Entry.X + Prefs.NodeWidth, Entry.Y + Prefs.NodeHeight));
	}

	bool RevealAncestors(const FCommonUITreeGraph& Graph, int32 NodeIndex, TSet<FString>& Collapsed)
	{
		bool bChangedAny = false;
		int32 Cursor = Graph.Nodes.IsValidIndex(NodeIndex) ? Graph.Nodes[NodeIndex].Parent : INDEX_NONE;
		while (Graph.Nodes.IsValidIndex(Cursor))
		{
			bChangedAny |= Collapsed.Remove(Graph.Nodes[Cursor].Key) > 0;
			Cursor = Graph.Nodes[Cursor].Parent;
		}
		return bChangedAny;
	}

	void CollapseAll(const FCommonUITreeGraph& Graph, TSet<FString>& Collapsed)
	{
		Collapsed.Reset();
		for (const FCommonUITreeGraphNode& Node : Graph.Nodes)
		{
			if (Node.Children.Num() > 0 && Node.Depth > 0)
			{
				Collapsed.Add(Node.Key);
			}
		}
	}

	int32 HitTestNode(const FCommonUITreeGraphVisible& Visible, const FCommonUITreeGraphPrefs& Prefs, const FVector2f& GraphPoint)
	{
		for (int32 Slot = 0; Slot < Visible.List.Num(); ++Slot)
		{
			if (MakeNodeRect(Visible.List[Slot], Prefs).IsInsideOrOn(GraphPoint))
			{
				return Slot;
			}
		}
		return INDEX_NONE;
	}

	bool HitTestChevron(const FCommonUITreeGraphVisible::FEntry& Entry, const FCommonUITreeGraphPrefs& Prefs, const FVector2f& GraphPoint)
	{
		using namespace CommonUITreeGraphPrivate;

		if (!Entry.bHasChildren)
		{
			return false;
		}

		const FVector2f GlyphCenter(
			Entry.X + Prefs.NodeWidth - ChevronRightInset + ChevronGlyphSize * 0.5f,
			Entry.Y + Prefs.NodeHeight * 0.5f);
		const FBox2f HitBox(GlyphCenter - FVector2f(ChevronHitHalfSize, ChevronHitHalfSize), GlyphCenter + FVector2f(ChevronHitHalfSize, ChevronHitHalfSize));
		return HitBox.IsInsideOrOn(GraphPoint);
	}

	const FCommonUITreeSnapshot* PickSnapshot(TArrayView<const FCommonUITreeSnapshot> Snapshots, int32& ActivePlayer)
	{
		if (Snapshots.Num() == 0)
		{
			return nullptr;
		}
		for (const FCommonUITreeSnapshot& Snapshot : Snapshots)
		{
			if (Snapshot.LocalPlayerIndex == ActivePlayer)
			{
				return &Snapshot;
			}
		}
		ActivePlayer = Snapshots[0].LocalPlayerIndex;
		return &Snapshots[0];
	}

	TArray<FString> FormatGraphDump(const FCommonUITreeGraphDumpInput& Input)
	{
		using namespace CommonUITreeGraphPrivate;

		static const TCHAR* None = TEXT("none");
		const auto NameOrNone = [](const FString& Name) -> const TCHAR*
		{
			return Name.IsEmpty() ? None : *Name;
		};
		const auto OnOff = [](bool bValue) -> const TCHAR*
		{
			return bValue ? TEXT("on") : TEXT("off");
		};

		TArray<FString> Lines;
		Lines.Add(TEXT("CommonUI Tree Graph"));
		Lines.Add(FString::Printf(TEXT("Player %d  InputMode %s  Leafmost %s"), Input.PlayerIndex, NameOrNone(Input.InputMode), NameOrNone(Input.LeafmostName)));
		Lines.Add(FString::Printf(TEXT("Focus: %s under %s"), NameOrNone(Input.FocusedWidgetName), NameOrNone(Input.FocusOwnerName)));
		Lines.Add(FString::Printf(TEXT("Polling: %s  Tracing: %s"), OnOff(Input.bPolling), OnOff(Input.bTracing)));
		if (!Input.Error.IsEmpty())
		{
			Lines.Add(FString::Printf(TEXT("Error: %s"), *Input.Error));
		}

		const FCommonUITreeGraphPrefs Prefs = Input.Prefs ? *Input.Prefs : FCommonUITreeGraphPrefs();
		Lines.Add(FString::Printf(
			TEXT("Prefs: orientation=%s nodeWidth=%s nodeHeight=%s levelGap=%s siblingGap=%s curve=%s maxDepth=%d pollMs=%d showDeactivated=%d showLayer=%d showBindings=%d dimUnmatched=%d"),
			LexToString(Prefs.Orientation),
			*FormatFloat(Prefs.NodeWidth),
			*FormatFloat(Prefs.NodeHeight),
			*FormatFloat(Prefs.LevelGap),
			*FormatFloat(Prefs.SiblingGap),
			*FormatFloat(Prefs.Curve),
			Prefs.MaxDepth,
			Prefs.PollMs,
			Prefs.bShowDeactivated ? 1 : 0,
			Prefs.bShowLayer ? 1 : 0,
			Prefs.bShowBindings ? 1 : 0,
			Prefs.bDimUnmatched ? 1 : 0));

		const FCommonUITreeGraphView View = Input.View ? *Input.View : FCommonUITreeGraphView();
		Lines.Add(FString::Printf(TEXT("View: x=%s y=%s k=%s  Selected: %s  Filter: %s"),
			*FormatFloat(View.Offset.X),
			*FormatFloat(View.Offset.Y),
			*FormatFloat(View.Scale),
			NameOrNone(Input.SelectedName),
			*Input.FilterText));

		const int32 NumNodes = Input.Graph ? Input.Graph->Nodes.Num() : 0;
		const int32 NumRoots = Input.Graph ? Input.Graph->Roots.Num() : 0;
		const int32 NumShown = Input.Visible ? Input.Visible->List.Num() : 0;
		Lines.Add(FString::Printf(TEXT("Nodes: %d  Roots: %d  Shown: %d"), NumNodes, NumRoots, NumShown));

		if (!Input.Graph)
		{
			return Lines;
		}

		for (int32 NodeIndex = 0; NodeIndex < Input.Graph->Nodes.Num(); ++NodeIndex)
		{
			const FCommonUITreeGraphNode& Node = Input.Graph->Nodes[NodeIndex];
			FString Line = FString::ChrN(Node.Depth * 2, TEXT(' '));
			Line += FString::Printf(TEXT("%s [%s]"), *Node.WidgetName, LexToString(Node.State));
			if (Node.bIsActiveRootNode)
			{
				Line += TEXT(" [ACTIVE ROOT]");
			}
			if (Node.bOwnsFocus)
			{
				Line += Node.FocusCaption.IsEmpty()
					? FString(TEXT(" [FOCUSED]"))
					: FString::Printf(TEXT(" [FOCUSED: %s]"), *Node.FocusCaption);
			}
			if (Input.Collapsed && Node.Children.Num() > 0 && Input.Collapsed->Contains(Node.Key))
			{
				Line += FString::Printf(TEXT(" [COLLAPSED +%d]"), Node.Children.Num());
			}
			if (Prefs.bDimUnmatched && !Input.FilterText.IsEmpty() && !MatchesFilter(Node.WidgetName, Input.FilterText))
			{
				Line += TEXT(" [DIM]");
			}
			if (Input.Visible && !Input.Visible->ByIndex.Contains(NodeIndex))
			{
				Line += TEXT(" [HIDDEN]");
			}
			if (Node.PaintLayer >= 0)
			{
				Line += FString::Printf(TEXT(" layer %d"), Node.PaintLayer);
			}
			if (Node.NumBindings > 0)
			{
				Line += FString::Printf(TEXT(" bindings %d"), Node.NumBindings);
			}
			Lines.Add(MoveTemp(Line));
		}

		return Lines;
	}
}
