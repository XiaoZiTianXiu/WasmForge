// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SUnrealCanvasCompareGrid.h"

#include "Layout/ArrangedChildren.h"
#include "Styling/AppStyle.h"
#include "Types/ISlateMetaData.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/SNullWidget.h"

#define LOCTEXT_NAMESPACE "SUnrealCanvasCompareGrid"

namespace UnrealCanvasCompareGridDefs
{
	/** Gap around each cell. Enough that two dark renders do not read as one wide picture, small enough
	 *  that it is not a layout in its own right. */
	static constexpr float CellPadding = 3.f;
}

SUnrealCanvasCompareGrid::SUnrealCanvasCompareGrid()
	: Children(this)
{
	SetCanTick(true);
}

void SUnrealCanvasCompareGrid::Construct(const FArguments& InArgs)
{
	// `Cells` and `Children` must stay index-for-index, so a cell with no widget is dropped from both --
	// otherwise the leader border and the driving view can end up on different cells.
	for (const FUnrealCanvasBuiltPreview& Cell : InArgs._Cells)
	{
		if (Cell.Widget.IsValid())
		{
			Cells.Add(Cell);
		}
	}

	for (int32 Index = 0; Index < Cells.Num(); ++Index)
	{
		const TSharedPtr<SWidget> Content = Cells[Index].Widget;
		const bool bLeader = (Index == 0);

		// Followers are hit-test-invisible; the leader carries a visible border. A grid gives no positional
		// hint about which cell is live, so without the border the first thing a user does is drag a
		// follower and conclude the grid is dead.
		Children.Add(
			SNew(SBorder)
			.AddMetaData<FTagMetaData>(FTagMetaData(bLeader
				? TEXT("UnrealCanvas.CompareGrid.Leader")
				: TEXT("UnrealCanvas.CompareGrid.Cell")))
			.Padding(1.f)
			.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
			.BorderBackgroundColor(bLeader
				? FSlateColor(FLinearColor(1.f, 1.f, 1.f, 0.35f))
				: FSlateColor(FLinearColor(0.f, 0.f, 0.f, 0.f)))
			.Visibility(bLeader ? EVisibility::Visible : EVisibility::HitTestInvisible)
			[
				Content.ToSharedRef()
			]);
	}

	SWidget::AddMetadata<FTagMetaData>(MakeShared<FTagMetaData>(FTagMetaData(TEXT("UnrealCanvas.CompareGrid"))));
}

int32 SUnrealCanvasCompareGrid::ColumnsFor(int32 CellCount, const FVector2D& Area)
{
	if (CellCount <= 1 || Area.X <= 0.0 || Area.Y <= 0.0)
	{
		return FMath::Max(1, CellCount);
	}

	/**
	 * Pick the column count whose cells come out closest to square, scored on the log of the cell aspect
	 * so twice-as-wide and twice-as-tall count equally.
	 *
	 * Square is the target because the results' own aspects are unknown and may differ from each other --
	 * it is never badly wrong, rather than optimal for one set. Knowing better would mean the cells
	 * telling this panel what they hold, which is the knowledge it is built without.
	 */
	int32 Best = 1;
	double BestScore = TNumericLimits<double>::Max();
	for (int32 Columns = 1; Columns <= CellCount; ++Columns)
	{
		const int32 Rows = FMath::DivideAndRoundUp(CellCount, Columns);
		const double CellWidth = Area.X / Columns;
		const double CellHeight = Area.Y / Rows;
		if (CellWidth <= 0.0 || CellHeight <= 0.0)
		{
			continue;
		}

		const double Score = FMath::Abs(FMath::Loge(CellWidth / CellHeight));
		if (Score < BestScore)
		{
			BestScore = Score;
			Best = Columns;
		}
	}

	return Best;
}

void SUnrealCanvasCompareGrid::OnArrangeChildren(const FGeometry& AllottedGeometry, FArrangedChildren& ArrangedChildren) const
{
	const int32 Count = Children.Num();
	if (Count == 0)
	{
		return;
	}

	const FVector2D Area = FVector2D(AllottedGeometry.GetLocalSize());
	const int32 Columns = ColumnsFor(Count, Area);
	const int32 Rows = FMath::Max(1, FMath::DivideAndRoundUp(Count, Columns));
	LastColumns = Columns;

	const float CellWidth = float(Area.X) / Columns;
	const float CellHeight = float(Area.Y) / Rows;
	const float Pad = UnrealCanvasCompareGridDefs::CellPadding;

	for (int32 Index = 0; Index < Count; ++Index)
	{
		const TSharedRef<SWidget> Child = ConstCastSharedRef<SWidget>(Children.GetChildAt(Index));
		if (Child->GetVisibility() == EVisibility::Collapsed)
		{
			continue;
		}

		const int32 Row = Index / Columns;
		const int32 Column = Index % Columns;

		// A partly-filled last row is centred: an orphan under the first column reads as a layout mistake.
		const int32 InThisRow = (Row == Rows - 1) ? (Count - Row * Columns) : Columns;
		const float RowInset = (Columns - InThisRow) * CellWidth * 0.5f;

		const FVector2f Offset(
			RowInset + Column * CellWidth + Pad,
			Row * CellHeight + Pad);
		const FVector2f Size(
			FMath::Max(1.f, CellWidth - 2.f * Pad),
			FMath::Max(1.f, CellHeight - 2.f * Pad));

		ArrangedChildren.AddWidget(AllottedGeometry.MakeChild(Child, Offset, Size));
	}
}

FVector2D SUnrealCanvasCompareGrid::ComputeDesiredSize(float) const
{
	// The largest cell's desire, once -- not the grid of them. An image preview desires its source
	// resolution, so multiplying by the column count would ask for a size no screen has. Callers mount
	// this to fill a surface anyway.
	FVector2D Desired = FVector2D::ZeroVector;
	for (int32 Index = 0; Index < Children.Num(); ++Index)
	{
		const TSharedRef<const SWidget> Child = Children.GetChildAt(Index);
		if (Child->GetVisibility() != EVisibility::Collapsed)
		{
			Desired = FVector2D::Max(Desired, FVector2D(Child->GetDesiredSize()));
		}
	}
	return Desired;
}

FChildren* SUnrealCanvasCompareGrid::GetChildren()
{
	return &Children;
}

void SUnrealCanvasCompareGrid::Tick(const FGeometry&, const double, const float)
{
	SyncFollowers();
	SyncFollowerPlayback();
}

bool SUnrealCanvasCompareGrid::IsLinked() const
{
	if (Cells.Num() < 2 || !Cells[0].Navigation.IsValid())
	{
		return false;
	}

	for (int32 Index = 1; Index < Cells.Num(); ++Index)
	{
		if (Cells[Index].Navigation.IsValid())
		{
			return true;
		}
	}
	return false;
}

FUnrealCanvasNavigationState SUnrealCanvasCompareGrid::GetCellNavigation(int32 Index) const
{
	return Cells.IsValidIndex(Index) && Cells[Index].Navigation.IsValid()
		? Cells[Index].Navigation->SaveNavigation()
		: FUnrealCanvasNavigationState();
}

void SUnrealCanvasCompareGrid::SyncFollowers()
{
	if (Cells.Num() < 2 || !Cells[0].Navigation.IsValid())
	{
		return;
	}

	// Shared with the wiper -- see UnrealCanvasViewSync. Pushing unconditionally costs N times more here.
	const TOptional<FUnrealCanvasNavigationState> Changed =
		UnrealCanvasViewSync::ConsumeChangedView(Cells[0].Navigation, LastPushed);
	if (!Changed.IsSet())
	{
		return;
	}

	for (int32 Index = 1; Index < Cells.Num(); ++Index)
	{
		if (Cells[Index].Navigation.IsValid())
		{
			UnrealCanvasViewSync::ApplyView(*Cells[Index].Navigation, Changed.GetValue());
		}
	}
}

void SUnrealCanvasCompareGrid::SyncFollowerPlayback()
{
	if (Cells.Num() < 2 || !Cells[0].Playback.IsValid())
	{
		return;
	}

	const FUnrealCanvasPlaybackTransport Transport = Cells[0].Playback->GetTransport();
	for (int32 Index = 1; Index < Cells.Num(); ++Index)
	{
		if (Cells[Index].Playback.IsValid())
		{
			Cells[Index].Playback->AdoptTransport(Transport);
		}
	}
}

#undef LOCTEXT_NAMESPACE
