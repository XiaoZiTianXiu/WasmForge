// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tools/DoodleSlateSelectionTool.h"
#include "DoodleScene.h"
#include "DoodleSceneFunctions.h"
#include "Framework/Application/SlateApplication.h"
#include "Layout/Geometry.h"
#include "Layout/PaintGeometry.h"
#include "Math/Box2D.h"
#include "Rendering/DrawElementTypes.h"
#include "Rendering/SlateLayoutTransform.h"
#include "Styling/AppStyle.h"
#include "Tools/DoodleSlateToolContext.h"

#define LOCTEXT_NAMESPACE "DoodleSlateSelectionTool"

namespace UE::Doodle
{
namespace Private
{
namespace
{

FBox2f MakeSingleClickHitBox(FVector2f InLocalPosition)
{
	constexpr float SingleClickHitRadius = 2.f;
	return FBox2f::BuildAABB(InLocalPosition, FVector2f(SingleClickHitRadius));
}

} // Anonymous namespace
} // Private

void FSlateSelectionTool::OnStart(const FSlateToolContext& InContext)
{
	EndMoveSelection(InContext);
	bMarqueeActive = false;

	if (!InContext.CanvasPoint.IsSet())
	{
		return;
	}

	StartPosition = *InContext.CanvasPoint;
	CurrentPosition = StartPosition;

	const FBox2f HitBox = Private::MakeSingleClickHitBox(StartPosition);

	// Pressing on the existing selection keeps it so that the whole of it can be dragged
	const FBox2f SelectionBox = InContext.Canvas.GetSelectionBox();
	if (!SelectionBox.bIsValid || !SelectionBox.Intersect(HitBox))
	{
		ModifySelection(InContext, HitBox, GetSelectionBehavior(InContext), ESelectionHitTest::Single);
	}

	bPendingMoveSelection = !InContext.Canvas.GetSelectedPrimitives().IsEmpty();
}

void FSlateSelectionTool::OnUpdate(const FSlateToolContext& InContext)
{
	if (!InContext.CanvasPoint.IsSet())
	{
		return;
	}

	CurrentPosition = *InContext.CanvasPoint;

	if (bMovingSelection)
	{
		// The indices found for an earlier selection would keep moving primitives that are no longer selected
		const uint32 SelectionChangeCount = InContext.Canvas.GetSelectionChangeCount();
		if (SelectionChangeCount != MovedSelectionChangeCount)
		{
			MovedPrimitives.Reset();
			MovedSelectionChangeCount = SelectionChangeCount;
		}

		const TSet<FGuid>& SelectedIds = InContext.Canvas.GetSelectedPrimitives();
		const FVector2f Delta = InContext.Delta;

		InContext.Canvas.ModifyScenes(LOCTEXT("MoveSelection", "Move Selection"),
			[this, &SelectedIds, Delta](FDoodleScene& InScene)
			{
				return MoveScenePrimitives(InScene, SelectedIds, Delta);
			});
	}
	else if (!bMarqueeActive && FVector2f::Distance(StartPosition, CurrentPosition) > FSlateApplication::Get().GetDragTriggerDistance())
	{
		if (bPendingMoveSelection)
		{
			BeginMoveSelection(InContext);
		}
		else
		{
			bMarqueeActive = true;
		}
	}
}

void FSlateSelectionTool::OnCommit(const FSlateToolContext& InContext)
{
	if (InContext.CanvasPoint.IsSet())
	{
		CurrentPosition = *InContext.CanvasPoint;
	}

	if (bMovingSelection)
	{
		EndMoveSelection(InContext);
		return;
	}

	const ESelectionHitTest HitTest = bMarqueeActive
		? ESelectionHitTest::Multi
		: ESelectionHitTest::Single;

	const FBox2f HitBox = bMarqueeActive
		? MakeMarqueeBox()
		: Private::MakeSingleClickHitBox(CurrentPosition);

	bMarqueeActive = false;

	ModifySelection(InContext, HitBox, GetSelectionBehavior(InContext), HitTest);
}

void FSlateSelectionTool::OnEnd(const FSlateToolContext& InContext)
{
	EndMoveSelection(InContext);
	bMarqueeActive = false;
}

int32 FSlateSelectionTool::OnPaint(const FSlateToolPaintArgs& InArgs) const
{
	const FBox2f MarqueeBox = MakeMarqueeBox();
	if (MarqueeBox.bIsValid)
	{
		FSlateDrawElement::MakeBox(InArgs.DrawElements
			, InArgs.LayerId
			, InArgs.AllottedGeometry.ToPaintGeometry(MarqueeBox.GetSize(), FSlateLayoutTransform(1.f, MarqueeBox.Min))
			, FAppStyle::GetBrush(TEXT("MarqueeSelection")));
	}
	return InArgs.LayerId;
}

EMouseCursor::Type FSlateSelectionTool::OnCursorQuery() const
{
	return EMouseCursor::Default;
}

FSlateSelectionTool::ESelectionBehavior FSlateSelectionTool::GetSelectionBehavior(const FSlateToolContext& InContext)
{
	if (InContext.ModifierKeys.IsControlDown())
	{
		return ESelectionBehavior::Append;
	}

	if (InContext.ModifierKeys.IsAltDown())
	{
		return ESelectionBehavior::Remove;
	}

	return ESelectionBehavior::Set;
}

void FSlateSelectionTool::ModifySelection(const FSlateToolContext& InContext, const FBox2f& InHitBox, ESelectionBehavior InBehavior, ESelectionHitTest InHitTest)
{
	TSet<FGuid> SelectedIds = InContext.Canvas.GetSelectedPrimitives();

	if (InBehavior == ESelectionBehavior::Set)
	{
		SelectedIds.Reset();
	}

	InContext.Canvas.ForEachPrimitiveOverlapping(InHitBox,
		[&SelectedIds, InBehavior, InHitTest](const FGuid& InId)->bool
		{
			if (InBehavior == ESelectionBehavior::Remove)
			{
				SelectedIds.Remove(InId);
			}
			else
			{
				SelectedIds.Add(InId);
			}
			return InHitTest == ESelectionHitTest::Multi; // continue on multi selection, break immediately for single selection
		});

	InContext.Canvas.SetSelectedPrimitives(MoveTemp(SelectedIds));
}

FBox2f FSlateSelectionTool::MakeMarqueeBox() const
{
	if (!bMarqueeActive)
	{
		return FBox2f(ForceInit);
	}

	FBox2f Box(ForceInit);
	Box += StartPosition;
	Box += CurrentPosition;
	return Box;
}

void FSlateSelectionTool::BeginMoveSelection(const FSlateToolContext& InContext)
{
	bPendingMoveSelection = false;

	if (!bMovingSelection)
	{
		bMovingSelection = true;
		InContext.Canvas.BeginMoveSelection();
	}
}

void FSlateSelectionTool::EndMoveSelection(const FSlateToolContext& InContext)
{
	bPendingMoveSelection = false;

	if (bMovingSelection)
	{
		bMovingSelection = false;
		MovedPrimitives.Empty();
		InContext.Canvas.EndMoveSelection();
	}
}

bool FSlateSelectionTool::MoveScenePrimitives(FDoodleScene& InOutScene, const TSet<FGuid>& InSelectedIds, FVector2f InDelta)
{
	const FGuid GeometryChangeId = InOutScene.GetGeometryChangeId();
	const FScenePrimitiveIndices* Indices = MovedPrimitives.Find(GeometryChangeId);
	if (!Indices)
	{
		Indices = &MovedPrimitives.Add(GeometryChangeId, FScenePrimitiveIndices::Find(InOutScene, InSelectedIds));
	}
	return OffsetPrimitives(InOutScene, *Indices, InDelta);
}

} // UE::Doodle

#undef LOCTEXT_NAMESPACE
