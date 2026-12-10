// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ScopedMarkedFrameLayout.h"
#include "Math/UnrealMathUtility.h"
#include "MovieSceneMarkedFrame.h"

namespace UE::Sequencer
{

FScopedMarkedFrameLayout::FScopedMarkedFrameLayout(const TArray<FMovieSceneMarkedFrame>& InGlobalMarkedFrames
	, const TArray<FMovieSceneMarkedFrame>& InMarkedFrames
	, const EMarkedFrameDisplayMode InDisplayMode
	, const float InLayerHeight
	, const bool bInBuildRows)
	: DisplayMode(InDisplayMode)
	, LayerHeight(InLayerHeight)
	, bUseRows(bInBuildRows && UseRows(InDisplayMode))
{
	if (bUseRows)
	{
		RangeRows = BuildRows(InGlobalMarkedFrames, InMarkedFrames);
		bHasSingleMarks = ContainsSingleMarkedFrame(InGlobalMarkedFrames) || ContainsSingleMarkedFrame(InMarkedFrames);
	}
}

bool FScopedMarkedFrameLayout::UseRows(const EMarkedFrameDisplayMode InDisplayMode)
{
	return InDisplayMode == EMarkedFrameDisplayMode::Layer
		|| InDisplayMode == EMarkedFrameDisplayMode::Compact;
}

bool FScopedMarkedFrameLayout::ContainsMarkedFrameRange(const TConstArrayView<FMovieSceneMarkedFrame>& InMarkedFrames)
{
	for (const FMovieSceneMarkedFrame& MarkedFrame : InMarkedFrames)
	{
		if (MarkedFrame.IsRange())
		{
			return true;
		}
	}
	return false;
}

bool FScopedMarkedFrameLayout::ContainsSingleMarkedFrame(const TConstArrayView<FMovieSceneMarkedFrame>& InMarkedFrames)
{
	for (const FMovieSceneMarkedFrame& MarkedFrame : InMarkedFrames)
	{
		if (!MarkedFrame.IsRange())
		{
			return true;
		}
	}
	return false;
}

bool FScopedMarkedFrameLayout::HasSingleMarks() const
{
	return bHasSingleMarks;
}

bool FScopedMarkedFrameLayout::UsesRows() const
{
	return bUseRows;
}

int32 FScopedMarkedFrameLayout::GetRowIndex(const bool bInIsGlobal, const int32 InMarkIndex) const
{
	for (const FRangeRow& Row : RangeRows)
	{
		if (Row.bIsGlobal == bInIsGlobal && Row.MarkIndex == InMarkIndex)
		{
			return Row.RowIndex;
		}
	}
	return 0;
}

int32 FScopedMarkedFrameLayout::GetRowCount() const
{
	if (!bUseRows)
	{
		return 1;
	}

	int32 RowCount = 0;
	for (const FRangeRow& Row : RangeRows)
	{
		RowCount = FMath::Max(RowCount, Row.RowIndex + 1);
	}

	// Single marks only share a row with mark ranges in Stack mode, which builds no rows. When both
	// are present in a row display mode, the row below the mark range rows belongs to the single marks.
	if (bHasSingleMarks && RowCount > 0)
	{
		++RowCount;
	}
	return FMath::Max(1, RowCount);
}

int32 FScopedMarkedFrameLayout::GetLayerCount() const
{
	if (!bUseRows || (RangeRows.IsEmpty() && !bHasSingleMarks))
	{
		return 0;
	}

	// Single marks never add height, because they draw on the base-timeline strip directly below the added rows
	const int32 RowCount = GetRowCount();
	return bHasSingleMarks ? RowCount - 1 : RowCount;
}

bool FScopedMarkedFrameLayout::FitsRows(const float InAvailableHeight) const
{
	return UsesRows() && InAvailableHeight >= GetRowCount() * LayerHeight;
}

int32 FScopedMarkedFrameLayout::GetMarkRowIndex(const FMovieSceneMarkedFrame& InMarkedFrame, const bool bInIsGlobal, const int32 InMarkIndex) const
{
	return InMarkedFrame.IsRange()
		? GetRowIndex(bInIsGlobal, InMarkIndex)
		: FMath::Max(0, GetRowCount() - 1);
}

float FScopedMarkedFrameLayout::GetRowOffset(const int32 InRowIndex, const float InAvailableHeight) const
{
	if (UsesRows())
	{
		return InRowIndex * LayerHeight;
	}
	return 0.f;
}

float FScopedMarkedFrameLayout::GetRowHeight(const int32 InRowIndex, const float InAvailableHeight) const
{
	if (UsesRows())
	{
		const float RowOffsetY = GetRowOffset(InRowIndex, InAvailableHeight);
		return FMath::Min(LayerHeight, FMath::Max(0.f, InAvailableHeight - RowOffsetY));
	}
	return FMath::Min(LayerHeight, FMath::Max(0.f, FMath::FloorToFloat(InAvailableHeight)));
}

bool FScopedMarkedFrameLayout::DoMarkedFrameRangesOverlapForRows(const FMovieSceneMarkedFrame& InA, const FMovieSceneMarkedFrame& InB)
{
	return InA.IsRange()
		&& InB.IsRange()
		&& InA.GetStartFrame() < InB.GetEndFrame()
		&& InB.GetStartFrame() < InA.GetEndFrame();
}

TArray<FScopedMarkedFrameLayout::FRangeRow> FScopedMarkedFrameLayout::BuildRows(const TConstArrayView<FMovieSceneMarkedFrame>& InGlobalMarkedFrames
	, const TConstArrayView<FMovieSceneMarkedFrame>& InMarkedFrames) const
{
	TArray<FRangeRow> Rows;

	auto AddMarkRanges = [&Rows](TConstArrayView<FMovieSceneMarkedFrame> InSourceMarkedFrames, const bool bInIsGlobal)
	{
		for (int32 MarkIndex = 0; MarkIndex < InSourceMarkedFrames.Num(); ++MarkIndex)
		{
			const FMovieSceneMarkedFrame& MarkedFrame = InSourceMarkedFrames[MarkIndex];
			if (MarkedFrame.IsRange())
			{
				FRangeRow& Row = Rows.AddDefaulted_GetRef();
				Row.MarkedFrame = &MarkedFrame;
				Row.MarkIndex = MarkIndex;
				Row.bIsGlobal = bInIsGlobal;
			}
		}
	};

	AddMarkRanges(InGlobalMarkedFrames, true);
	AddMarkRanges(InMarkedFrames, false);

	if (DisplayMode == EMarkedFrameDisplayMode::Layer)
	{
		for (int32 RowIndex = 0; RowIndex < Rows.Num(); ++RowIndex)
		{
			Rows[RowIndex].RowIndex = RowIndex;
		}
	}
	else if (DisplayMode == EMarkedFrameDisplayMode::Compact)
	{
		TArray<int32> SortedMarkRangeIndices;
		SortedMarkRangeIndices.Reserve(Rows.Num());

		for (int32 Index = 0; Index < Rows.Num(); ++Index)
		{
			SortedMarkRangeIndices.Add(Index);
		}

		SortedMarkRangeIndices.Sort([&Rows](const int32 InA, const int32 InB)
			{
				const FMovieSceneMarkedFrame& MarkedFrameA = *Rows[InA].MarkedFrame;
				const FMovieSceneMarkedFrame& MarkedFrameB = *Rows[InB].MarkedFrame;

				const FFrameNumber StartFrameA = MarkedFrameA.GetStartFrame();
				const FFrameNumber StartFrameB = MarkedFrameB.GetStartFrame();
				if (StartFrameA != StartFrameB)
				{
					return StartFrameA < StartFrameB;
				}

				const FFrameNumber EndFrameA = MarkedFrameA.GetEndFrame();
				const FFrameNumber EndFrameB = MarkedFrameB.GetEndFrame();
				if (EndFrameA != EndFrameB)
				{
					return EndFrameA > EndFrameB;
				}

				if (Rows[InA].bIsGlobal != Rows[InB].bIsGlobal)
				{
					return Rows[InA].bIsGlobal;
				}
				return Rows[InA].MarkIndex < Rows[InB].MarkIndex;
			});

		TArray<TArray<int32>> MarkRangeIndicesByRow;
		for (const int32 Index : SortedMarkRangeIndices)
		{
			const FMovieSceneMarkedFrame& MarkedFrame = *Rows[Index].MarkedFrame;

			int32 RowIndex = INDEX_NONE;
			for (int32 ExistingRowIndex = 0; ExistingRowIndex < MarkRangeIndicesByRow.Num(); ++ExistingRowIndex)
			{
				bool bOverlapsExistingMarkRangeInRow = false;
				for (const int32 ExistingIndex : MarkRangeIndicesByRow[ExistingRowIndex])
				{
					if (DoMarkedFrameRangesOverlapForRows(MarkedFrame, *Rows[ExistingIndex].MarkedFrame))
					{
						bOverlapsExistingMarkRangeInRow = true;
						break;
					}
				}

				if (!bOverlapsExistingMarkRangeInRow)
				{
					RowIndex = ExistingRowIndex;
					break;
				}
			}

			if (RowIndex == INDEX_NONE)
			{
				RowIndex = MarkRangeIndicesByRow.AddDefaulted();
			}

			Rows[Index].RowIndex = RowIndex;
			MarkRangeIndicesByRow[RowIndex].Add(Index);
		}
	}

	return Rows;
}

} // namespace UE::Sequencer
