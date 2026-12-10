// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SUnrealCanvasFacePanel.h"

#include "Layout/ArrangedChildren.h"

SUnrealCanvasFacePanel::SUnrealCanvasFacePanel()
	: Children(this)
{
	SetCanTick(false);
	bCanSupportFocus = false;
}

void SUnrealCanvasFacePanel::Construct(const FArguments& InArgs, const FUnrealCanvasFace& InFace)
{
	Face = InFace;
	Gap = InArgs._Gap;
}

void SUnrealCanvasFacePanel::AddLeaf(const FString& Key, const TSharedRef<SWidget>& Content)
{
	Children.Add(Content);
	Placements.Add(FPlacement{ Key, INDEX_NONE, 0.f });
}

void SUnrealCanvasFacePanel::AddDivider(int32 DividerIndex, const TSharedRef<SWidget>& Content, float Inflate)
{
	Children.Add(Content);
	Placements.Add(FPlacement{ FString(), DividerIndex, Inflate });
}

void SUnrealCanvasFacePanel::ClearLeaves()
{
	Children.Empty();
	Placements.Reset();

	SolvedFor = FVector2f(-1.f, -1.f);
	Solved = FUnrealCanvasFaceArrangement();
}

void SUnrealCanvasFacePanel::SetFace(const FUnrealCanvasFace& InFace)
{
	Face = InFace;

	// Drop the memo, not the children. Layout rather than Paint because the desired size moves with the
	// weights too, and a face nested inside anything that reads it would keep the old floor.
	SolvedFor = FVector2f(-1.f, -1.f);
	Invalidate(EInvalidateWidgetReason::Layout);
}

const FUnrealCanvasFaceArrangement& SUnrealCanvasFacePanel::SolveFor(FVector2f LocalSize) const
{
	if (LocalSize != SolvedFor)
	{
		SolvedFor = LocalSize;
		Solved = Face.SolveArrangement(LocalSize.X, LocalSize.Y, Gap);
	}
	return Solved;
}

FUnrealCanvasFaceArrangement SUnrealCanvasFacePanel::Arrange(FVector2f LocalSize) const
{
	return SolveFor(LocalSize);
}

void SUnrealCanvasFacePanel::OnArrangeChildren(const FGeometry& AllottedGeometry, FArrangedChildren& ArrangedChildren) const
{
	const FUnrealCanvasFaceArrangement& Arrangement = SolveFor(FVector2f(AllottedGeometry.GetLocalSize()));

	for (int32 Index = 0; Index < Children.Num() && Index < Placements.Num(); ++Index)
	{
		const TSharedRef<SWidget> Child = ConstCastSharedRef<SWidget>(Children.GetChildAt(Index));

		const EVisibility ChildVisibility = Child->GetVisibility();
		if (!ArrangedChildren.Accepts(ChildVisibility))
		{
			continue;
		}

		const FPlacement& Placement = Placements[Index];

		FVector2f Offset = FVector2f::ZeroVector;
		FVector2f Size = FVector2f::ZeroVector;

		if (Placement.DividerIndex != INDEX_NONE)
		{
			// A grip the solver does not report arranges at zero, same as an unknown leaf key: the face
			// changed under a stale child list, and an invisible grip is better than one on a seam that
			// is no longer there.
			if (Arrangement.Dividers.IsValidIndex(Placement.DividerIndex))
			{
				const FUnrealCanvasFaceDivider& Divider = Arrangement.Dividers[Placement.DividerIndex];
				const FVector2f Grow = (Divider.Axis == EUnrealCanvasFaceAxis::Row)
					? FVector2f(Placement.Inflate, 0.f)
					: FVector2f(0.f, Placement.Inflate);

				Offset = Divider.Rect.Min - Grow;
				Size = Divider.Rect.GetSize() + Grow * 2.f;
			}
		}
		else if (const FBox2f* Rect = Arrangement.LeafRects.Find(Placement.Key))
		{
			Offset = Rect->Min;
			Size = Rect->GetSize();
		}

		ArrangedChildren.AddWidget(ChildVisibility,
			AllottedGeometry.MakeChild(Child, Size, FSlateLayoutTransform(Offset)));
	}
}

FVector2D SUnrealCanvasFacePanel::ComputeDesiredSize(float LayoutScaleMultiplier) const
{
	// What the face REQUIRES, not what it would like: the fixed tiles plus the gaps and inset around
	// them, and zero on an axis with nothing fixed on it. The tiles' own desired sizes are deliberately
	// not consulted -- a tile is sized by the document, and letting a preview's natural size push the
	// face outward is exactly the box-panel behaviour this panel exists to avoid.
	return FVector2D(Face.FixedDemand(Gap));
}

FChildren* SUnrealCanvasFacePanel::GetChildren()
{
	return &Children;
}
