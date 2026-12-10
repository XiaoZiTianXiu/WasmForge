// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasFaceEdits.h"

namespace
{
	using FLayoutPtr = TSharedPtr<FUnrealCanvasFaceLayoutNode>;

	/** A split with these children, built in one place so no caller forgets a field. */
	FLayoutPtr MakeSplit(EUnrealCanvasFaceAxis Direction, TArray<FUnrealCanvasFaceChild> Children)
	{
		TSharedRef<FUnrealCanvasFaceLayoutNode> Split = MakeShared<FUnrealCanvasFaceLayoutNode>();
		Split->bLeaf = false;
		Split->Direction = Direction;
		Split->Children = MoveTemp(Children);
		return Split;
	}

	/** A split with the same axis and children, used where an operation rebuilds one node of the path
	 *  and shares everything below it. */
	FLayoutPtr CloneSplitWith(const FUnrealCanvasFaceLayoutNode& Source, TArray<FUnrealCanvasFaceChild> Children)
	{
		return MakeSplit(Source.Direction, MoveTemp(Children));
	}
}

namespace UnrealCanvasFaceEdits
{

EUnrealCanvasFaceAxis AxisOf(EUnrealCanvasFaceDropEdge Edge)
{
	return (Edge == EUnrealCanvasFaceDropEdge::Left || Edge == EUnrealCanvasFaceDropEdge::Right)
		? EUnrealCanvasFaceAxis::Row
		: EUnrealCanvasFaceAxis::Column;
}

bool IsLeadingEdge(EUnrealCanvasFaceDropEdge Edge)
{
	return Edge == EUnrealCanvasFaceDropEdge::Left || Edge == EUnrealCanvasFaceDropEdge::Top;
}

TOptional<EUnrealCanvasFaceDropEdge> DropZoneAt(float X, float Y, float W, float H, float Band)
{
	if (W <= 0.f || H <= 0.f)
	{
		return TOptional<EUnrealCanvasFaceDropEdge>();
	}

	// DOUBLE, deliberately, on float inputs. An exact corner -- the pointer equidistant from two
	// edges in fractions -- is decided below by which candidate is listed first, and in float32 the
	// two "equal" distances are not equal: 4/400 and 1 - 99/100 differ in the last bits and the tie
	// breaks the other way. 12 of the gate's 484 sampled corners came out differently from the web
	// for exactly that reason. The rule lives in a float64 runtime, so it is arithmetic in float64
	// that reproduces it; the inputs stay float because that is what Slate geometry hands over.
	const double Fx = static_cast<double>(X) / static_cast<double>(W);
	const double Fy = static_cast<double>(Y) / static_cast<double>(H);
	const double BandF = static_cast<double>(Band);

	// Distances are in FRACTIONS of the tile, not pixels, which is what makes a corner resolve to the
	// edge it is proportionally nearer rather than always to the tile's short axis.
	const struct
	{
		EUnrealCanvasFaceDropEdge Edge;
		double Dist;
		bool bActive;
	} Candidates[] = {
		{ EUnrealCanvasFaceDropEdge::Left,   Fx,        Fx <= BandF },
		{ EUnrealCanvasFaceDropEdge::Right,  1.0 - Fx,  Fx >= 1.0 - BandF },
		{ EUnrealCanvasFaceDropEdge::Top,    Fy,        Fy <= BandF },
		{ EUnrealCanvasFaceDropEdge::Bottom, 1.0 - Fy,  Fy >= 1.0 - BandF },
	};

	TOptional<EUnrealCanvasFaceDropEdge> Best;
	double BestDist = TNumericLimits<double>::Max();
	for (const auto& Candidate : Candidates)
	{
		if (Candidate.bActive && Candidate.Dist < BestDist)
		{
			BestDist = Candidate.Dist;
			Best = Candidate.Edge;
		}
	}
	return Best;
}

bool RefsEqual(const FUnrealCanvasFaceTileRef& A, const FUnrealCanvasFaceTileRef& B)
{
	return A == B;
}

bool LayoutsEqual(const FLayoutPtr& A, const FLayoutPtr& B)
{
	if (A.IsValid() != B.IsValid())
	{
		return false;
	}
	if (!A.IsValid())
	{
		return true;
	}
	if (A->bLeaf != B->bLeaf)
	{
		return false;
	}
	if (A->bLeaf)
	{
		return RefsEqual(A->Ref, B->Ref);
	}
	if (A->Direction != B->Direction || A->Children.Num() != B->Children.Num())
	{
		return false;
	}
	for (int32 Index = 0; Index < A->Children.Num(); ++Index)
	{
		if (A->Children[Index].Weight != B->Children[Index].Weight
			|| !LayoutsEqual(A->Children[Index].Node, B->Children[Index].Node))
		{
			return false;
		}
	}
	return true;
}

FLayoutPtr SplitAtLeaf(
	const FLayoutPtr& Layout,
	const FUnrealCanvasFaceTileRef& Target,
	EUnrealCanvasFaceDropEdge Edge,
	const FUnrealCanvasFaceTileRef& NewRef,
	float NewWeight)
{
	if (!Layout.IsValid())
	{
		return Layout;
	}

	if (Layout->bLeaf)
	{
		// A leaf that is not the target is returned BY POINTER, not copied -- the shared-subtree
		// contract. Every leaf in the face survives a split of one of its siblings untouched.
		if (!RefsEqual(Layout->Ref, Target))
		{
			return Layout;
		}

		const FUnrealCanvasFaceChild Existing{ 1.f - NewWeight, Layout };
		const FUnrealCanvasFaceChild Added{ NewWeight, FUnrealCanvasFaceLayoutNode::MakeLeaf(NewRef) };

		TArray<FUnrealCanvasFaceChild> Children;
		if (IsLeadingEdge(Edge))
		{
			Children = { Added, Existing };
		}
		else
		{
			Children = { Existing, Added };
		}
		return MakeSplit(AxisOf(Edge), MoveTemp(Children));
	}

	// Recurses into every child rather than stopping at the first hit. A ref is in the tree at most
	// once, so this is a search, not a broadcast -- and doing it unconditionally keeps the code the
	// same shape as the web's, which is what the corpus gate is comparing.
	TArray<FUnrealCanvasFaceChild> Children;
	Children.Reserve(Layout->Children.Num());
	for (const FUnrealCanvasFaceChild& Child : Layout->Children)
	{
		Children.Add(FUnrealCanvasFaceChild{ Child.Weight, SplitAtLeaf(Child.Node, Target, Edge, NewRef, NewWeight) });
	}
	return CloneSplitWith(*Layout, MoveTemp(Children));
}

FLayoutPtr SplitRoot(
	const FLayoutPtr& Layout,
	EUnrealCanvasFaceDropEdge Edge,
	const FUnrealCanvasFaceTileRef& NewRef,
	float NewWeight)
{
	const EUnrealCanvasFaceAxis Direction = AxisOf(Edge);
	const FLayoutPtr Leaf = FUnrealCanvasFaceLayoutNode::MakeLeaf(NewRef);
	const bool bFirst = IsLeadingEdge(Edge);

	// An empty face has no root to split -- the tile simply becomes the layout. The web reaches the
	// same result through `placeTile`'s empty-face branch rather than here, because JavaScript would
	// have thrown on the null; folding it in keeps every caller from having to remember the case.
	if (!Layout.IsValid())
	{
		return Leaf;
	}

	if (!Layout->bLeaf && Layout->Direction == Direction)
	{
		// Joining the existing split instead of nesting a new one. Weights inside a split are
		// relative, so the newcomer's weight is derived from the sum it is joining, not from
		// NewWeight directly -- see the header.
		float Total = 0.f;
		for (const FUnrealCanvasFaceChild& Child : Layout->Children)
		{
			Total += FMath::Max(Child.Weight, 0.0001f);
		}

		const FUnrealCanvasFaceChild Added{ (Total * NewWeight) / (1.f - NewWeight), Leaf };

		TArray<FUnrealCanvasFaceChild> Children;
		Children.Reserve(Layout->Children.Num() + 1);
		if (bFirst)
		{
			Children.Add(Added);
			Children.Append(Layout->Children);
		}
		else
		{
			Children.Append(Layout->Children);
			Children.Add(Added);
		}
		return CloneSplitWith(*Layout, MoveTemp(Children));
	}

	const FUnrealCanvasFaceChild Existing{ 1.f - NewWeight, Layout };
	const FUnrealCanvasFaceChild Added{ NewWeight, Leaf };

	TArray<FUnrealCanvasFaceChild> Children;
	if (bFirst)
	{
		Children = { Added, Existing };
	}
	else
	{
		Children = { Existing, Added };
	}
	return MakeSplit(Direction, MoveTemp(Children));
}

namespace
{
	/** RemoveLeaf and PruneToRefs differ only in the predicate deciding whether a leaf stays, and in
	 *  nothing else -- same collapse rule, same null-on-empty. Written once so the two cannot drift;
	 *  the web has them as two near-identical functions and that is the copy worth not making. */
	FLayoutPtr FilterLeaves(const FLayoutPtr& Layout, const TFunctionRef<bool(const FUnrealCanvasFaceTileRef&)>& KeepLeaf)
	{
		if (!Layout.IsValid())
		{
			return nullptr;
		}
		if (Layout->bLeaf)
		{
			return KeepLeaf(Layout->Ref) ? Layout : nullptr;
		}

		TArray<FUnrealCanvasFaceChild> Kept;
		Kept.Reserve(Layout->Children.Num());
		for (const FUnrealCanvasFaceChild& Child : Layout->Children)
		{
			if (const FLayoutPtr Filtered = FilterLeaves(Child.Node, KeepLeaf))
			{
				Kept.Add(FUnrealCanvasFaceChild{ Child.Weight, Filtered });
			}
		}

		if (Kept.Num() == 0)
		{
			return nullptr;
		}
		// A split that no longer divides anything is not a split. Collapsing here is what keeps the
		// tree canonical, and it is also what FromJson does on load -- so a layout that has been
		// through either path compares equal to one that has been through the other.
		if (Kept.Num() == 1)
		{
			return Kept[0].Node;
		}
		return CloneSplitWith(*Layout, MoveTemp(Kept));
	}
}

FLayoutPtr RemoveLeaf(const FLayoutPtr& Layout, const FUnrealCanvasFaceTileRef& Ref)
{
	return FilterLeaves(Layout, [&Ref](const FUnrealCanvasFaceTileRef& Leaf) { return !RefsEqual(Leaf, Ref); });
}

FLayoutPtr PruneToRefs(const FLayoutPtr& Layout, const TArray<FUnrealCanvasFaceTileRef>& Keep)
{
	return FilterLeaves(Layout, [&Keep](const FUnrealCanvasFaceTileRef& Leaf)
	{
		return Keep.ContainsByPredicate([&Leaf](const FUnrealCanvasFaceTileRef& K) { return RefsEqual(K, Leaf); });
	});
}

TArray<float> DividerWeights(const TArray<float>& Weights, int32 Index, float DeltaPx, float SplitExtent)
{
	if (!Weights.IsValidIndex(Index) || !Weights.IsValidIndex(Index + 1) || SplitExtent <= 0.f)
	{
		return Weights;
	}

	// Floored at 0.0001 exactly as the web does. A stored weight of 0 would make the pair's combined
	// weight 0 too, and then every clamp below collapses and the grip stops responding entirely --
	// which reads as a frozen UI rather than as a degenerate document.
	TArray<float> Next;
	Next.Reserve(Weights.Num());
	float Sum = 0.f;
	for (const float Weight : Weights)
	{
		const float Floored = FMath::Max(Weight, 0.0001f);
		Next.Add(Floored);
		Sum += Floored;
	}

	// Pointer px -> a fraction of the split -> weight, THROUGH the sum: weights are relative within a
	// split and are not normalised anywhere, so a split totalling 3 has to move three times the weight
	// per pixel to move the same distance on screen.
	const float DeltaWeight = (DeltaPx / SplitExtent) * Sum;
	const float Combined = Next[Index] + Next[Index + 1];
	const float Min = DividerMinShare * Combined;

	const float Lead = FMath::Clamp(Next[Index] + DeltaWeight, Min, Combined - Min);
	Next[Index] = Lead;
	Next[Index + 1] = Combined - Lead;
	return Next;
}

FLayoutPtr SetWeightsAtPath(const FLayoutPtr& Layout, const TArray<int32>& Path, const TArray<float>& Weights)
{
	if (!Layout.IsValid() || Layout->bLeaf)
	{
		return Layout;
	}

	if (Path.Num() == 0)
	{
		// Arity mismatch is a no-op, not a partial write -- see the header.
		if (Weights.Num() != Layout->Children.Num())
		{
			return Layout;
		}
		TArray<FUnrealCanvasFaceChild> Children;
		Children.Reserve(Layout->Children.Num());
		for (int32 Index = 0; Index < Layout->Children.Num(); ++Index)
		{
			Children.Add(FUnrealCanvasFaceChild{ Weights[Index], Layout->Children[Index].Node });
		}
		return CloneSplitWith(*Layout, MoveTemp(Children));
	}

	const int32 Head = Path[0];
	if (!Layout->Children.IsValidIndex(Head))
	{
		return Layout;
	}

	TArray<int32> Rest(Path.GetData() + 1, Path.Num() - 1);

	TArray<FUnrealCanvasFaceChild> Children;
	Children.Reserve(Layout->Children.Num());
	for (int32 Index = 0; Index < Layout->Children.Num(); ++Index)
	{
		const FUnrealCanvasFaceChild& Child = Layout->Children[Index];
		Children.Add(FUnrealCanvasFaceChild{
			Child.Weight,
			Index == Head ? SetWeightsAtPath(Child.Node, Rest, Weights) : Child.Node });
	}
	return CloneSplitWith(*Layout, MoveTemp(Children));
}

FLayoutPtr PlaceTile(
	const FLayoutPtr& Layout,
	const FUnrealCanvasFaceTileRef* Target,
	EUnrealCanvasFaceDropEdge Edge,
	const FUnrealCanvasFaceTileRef& NewRef,
	float NewWeight)
{
	if (!Layout.IsValid())
	{
		return FUnrealCanvasFaceLayoutNode::MakeLeaf(NewRef);
	}
	return Target
		? SplitAtLeaf(Layout, *Target, Edge, NewRef, NewWeight)
		: SplitRoot(Layout, Edge, NewRef, NewWeight);
}

FLayoutPtr MoveTile(
	const FLayoutPtr& Layout,
	const FUnrealCanvasFaceTileRef& Ref,
	const FUnrealCanvasFaceTileRef* Target,
	EUnrealCanvasFaceDropEdge Edge,
	float NewWeight)
{
	if (!Layout.IsValid())
	{
		return Layout;
	}

	// The tile leaves its slot before it is re-dropped, so the target is looked up in the layout the
	// user will actually get. PlaceTile then covers the case where it was the only leaf.
	const FLayoutPtr Placed = PlaceTile(RemoveLeaf(Layout, Ref), Target, Edge, Ref, NewWeight);

	// ...and if the drop had nowhere to land, the tile does NOT just evaporate. SplitAtLeaf returns
	// the tree untouched when the target is not in it, so a move whose target is the moved tile
	// itself -- or a target that vanished mid-drag -- would otherwise remove the tile and place
	// nothing. The web has the same hole and covers it one call site away, in the designer's hover
	// filter (`FaceLayoutStep.tsx`: `if (!refsEqual(targetRef, drag.ref))`), so no call it makes can
	// reach this. That makes the check below observably equivalent for every real drop and a refusal
	// for the one the guard was protecting -- a footgun closed where it lives, rather than in a
	// component that has to remember.
	TArray<FUnrealCanvasFaceTileRef> Landed;
	if (Placed.IsValid())
	{
		Placed->CollectLeafRefs(Landed);
	}
	const bool bLanded = Landed.ContainsByPredicate([&Ref](const FUnrealCanvasFaceTileRef& Leaf) { return RefsEqual(Leaf, Ref); });
	return bLanded ? Placed : Layout;
}

}
