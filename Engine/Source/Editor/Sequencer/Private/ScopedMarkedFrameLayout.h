// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "HAL/Platform.h"
#include "MarkedFrameDisplayMode.h"
#include "Templates/UnrealTemplate.h"

struct FMovieSceneMarkedFrame;

namespace UE::Sequencer
{

class FScopedMarkedFrameLayout : public FNoncopyable
{
public:
	/** @return True if rows are used for a specific display mode */
	static bool UseRows(const EMarkedFrameDisplayMode InDisplayMode);

	/** @return True if any mark in the array is a mark range */
	static bool ContainsMarkedFrameRange(const TConstArrayView<FMovieSceneMarkedFrame>& InMarkedFrames);

	/**
	 * The layout keeps pointers into both mark arrays, so they must outlive this object. The deleted
	 * overloads reject temporary arrays, which the mark accessors that return by value would
	 * otherwise silently bind here.
	 *
	 * @param InGlobalMarkedFrames Marks shown from other sequences. They occupy rows like the focused
	 *        sequence's marks so the two sets never draw on top of each other.
	 * @param InMarkedFrames The focused sequence's marks
	 * @param InDisplayMode The active mark display mode. Only Layer and Compact use rows.
	 * @param InLayerHeight Height of one mark row in slate units
	 * @param bInBuildRows Runs the per-mark row assignment that the row queries (UsesRows, FitsRows,
	 *        GetMarkRowIndex, GetRowCount, HasSingleMarks) report from. Callers that only test or draw
	 *        horizontally, with no per-row vertical constraints, pass false to skip the row packing
	 *        cost and get the single-band layout.
	 */
	FScopedMarkedFrameLayout(const TArray<FMovieSceneMarkedFrame>& InGlobalMarkedFrames
		, const TArray<FMovieSceneMarkedFrame>& InMarkedFrames
		, const EMarkedFrameDisplayMode InDisplayMode
		, const float InLayerHeight
		, const bool bInBuildRows);

	FScopedMarkedFrameLayout(const TArray<FMovieSceneMarkedFrame>&&, const TArray<FMovieSceneMarkedFrame>&, const EMarkedFrameDisplayMode, const float, const bool) = delete;
	FScopedMarkedFrameLayout(const TArray<FMovieSceneMarkedFrame>&, const TArray<FMovieSceneMarkedFrame>&&, const EMarkedFrameDisplayMode, const float, const bool) = delete;

	FScopedMarkedFrameLayout(FScopedMarkedFrameLayout&&) = delete;

	FScopedMarkedFrameLayout& operator=(FScopedMarkedFrameLayout&&) = delete;

	bool HasSingleMarks() const;

	bool UsesRows() const;
	int32 GetRowIndex(const bool bInIsGlobal, const int32 InMarkIndex) const;
	int32 GetRowCount() const;

	/** Number of rows that add height above the base timeline. Zero without row assignment or when the
	 * layout holds no marks. Single marks never add height, because they draw on the base-timeline
	 * strip below the added rows. */
	int32 GetLayerCount() const;

	/** True when rows are in use and every row fits in InAvailableHeight. When false, draw and hit-test collapse to the single-band layout. */
	bool FitsRows(const float InAvailableHeight) const;

	/** Row a mark draws and hit-tests on. Ranges use their assigned row, single marks the last row. */
	int32 GetMarkRowIndex(const FMovieSceneMarkedFrame& InMarkedFrame, const bool bInIsGlobal, const int32 InMarkIndex) const;

	/** InAvailableHeight is currently unused, but kept so the signature stays uniform with GetRowHeight, which callers always invoke as a pair */
	float GetRowOffset(const int32 InRowIndex, const float InAvailableHeight) const;
	float GetRowHeight(const int32 InRowIndex, const float InAvailableHeight) const;

private:
	struct FRangeRow
	{
		const FMovieSceneMarkedFrame* MarkedFrame = nullptr;
		int32 MarkIndex = INDEX_NONE;
		int32 RowIndex = 0;
		bool bIsGlobal = false;
	};

	/** @return True if any mark in the array is a single mark rather than a mark range */
	static bool ContainsSingleMarkedFrame(const TConstArrayView<FMovieSceneMarkedFrame>& InMarkedFrames);

	static bool DoMarkedFrameRangesOverlapForRows(const FMovieSceneMarkedFrame& InA, const FMovieSceneMarkedFrame& InB);

	TArray<FRangeRow> BuildRows(const TConstArrayView<FMovieSceneMarkedFrame>& InGlobalMarkedFrames
		, const TConstArrayView<FMovieSceneMarkedFrame>& InMarkedFrames) const;

	TArray<FRangeRow> RangeRows;
	EMarkedFrameDisplayMode DisplayMode = EMarkedFrameDisplayMode::Stack;
	float LayerHeight = 0.f;
	bool bUseRows = false;
	bool bHasSingleMarks = false;
};

} // namespace UE::Sequencer
