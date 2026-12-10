// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/BitArray.h"
#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Internationalization/Text.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"
#include "Debugging/WidgetLifetimeLogTypes.h"
#include "Debugging/UMGDebuggerSubsystem.h"
#include "Debugging/WidgetLifetimeRecorder.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Views/SHeaderRow.h"
#include "Widgets/Views/SListView.h"

namespace UE::UMGEditor
{
	/** Nomad tab id shared by the spawner and ShowWidgetLifetimeLogWindow. */
	inline const FName WidgetLifetimeLogTabId("WidgetLifetimeLog");
}

class FStructOnScope;
class IStructureDetailsView;
class ITableRow;
class STableViewBase;
struct FSlateIcon;

/**
 * Editor tab over the widget lifetime recorder: controls, filters and a detail panel. Shares the
 * recorder singleton with the AI tools, so either side's Start, Stop or Clear shows in both.
 */
class SWidgetLifetimeLogWindow : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SWidgetLifetimeLogWindow) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

private:
	using FEntryPtr = TSharedPtr<FUMGWidgetLifetimeEvent>;

	TSharedRef<ITableRow> OnGenerateRow(FEntryPtr Item, const TSharedRef<STableViewBase>& Owner);
	void OnSelectionChanged(FEntryPtr Item, ESelectInfo::Type SelectInfo);
	EActiveTimerReturnType TickRefresh(double InCurrentTime, float InDeltaTime);

	/** Appends unseen events, resetting first if the recorder's epoch changed. */
	void PullNewEntries();
	void RebuildVisible();
	bool PassesFilter(const FUMGWidgetLifetimeEvent& Entry) const;

	/** Drops the rows after a Start or Clear from any caller. */
	void ResetAccumulation();

	void OnStartRecording();
	void OnStopRecording();
	void OnClearLog();

	bool IsRecordingChecked() const;
	FText GetRecordToggleLabel() const;
	FSlateIcon GetRecordToggleIcon() const;
	void OnToggleRecording();

	TSharedRef<SWidget> MakeFilterMenu();

	/** Players in the retained rows, plus the active filter so a stale one can be cleared. */
	void GatherFilterablePlayers(TArray<TPair<int32, int32>>& OutPlayers) const;

	TSharedRef<SWidget> MakeOptionsMenu();
	TSharedRef<SWidget> BuildToolbar();

	FText GetStatusText() const;
	FText GetLifetimeText() const;
	FText GetObjectPathText() const;

	EColumnSortMode::Type GetSortModeForColumn(FName ColumnId) const;
	void OnColumnSort(EColumnSortPriority::Type Priority, const FName& ColumnId, EColumnSortMode::Type NewMode);

	/** Sort, hidden columns and capture options persist in the per-user editor config. */
	void SaveViewConfig() const;
	void LoadViewConfig();
	void OnHiddenColumnsChanged();

	TArray<FEntryPtr> AllEntries;
	TArray<FEntryPtr> VisibleEntries;
	int64 LastSeenSeq = INDEX_NONE;
	/** Recorder GetNextSeq() at the last pull. */
	int64 LastNextSeq = INDEX_NONE;
	/** Recorder GetEpoch() at the last pull; a change invalidates the rows. */
	int64 LastEpoch = INDEX_NONE;
	TSharedPtr<SListView<FEntryPtr>> ListView;
	TSharedPtr<SHeaderRow> HeaderRow;
	FName SortColumn = FName("Seq");
	bool bSortAscending = true;
	/** Zero of the Time column: the first retained row. */
	double BaseTimeSeconds = 0.0;
	TArray<FName> HiddenColumnsCfg;

	/** Indexed by (int32)EUMGWidgetLifetimeEventType; initialized in Construct. */
	TBitArray<> EnabledTypes;
	FString SearchText;
	/** Player index shown; INDEX_NONE shows all. */
	int32 FilterPlayerIndex = INDEX_NONE;
	/** Keeps FilterPlayerIndex distinct across PIE clients. */
	int32 FilterPIEInstance = INDEX_NONE;

	/** Applied on the next Start; persisted with the view config. */
	int32 PendingBufferSize = FWidgetLifetimeRecorder::DefaultBufferSize;
	bool bCaptureInvalidations = false;

	FUMGWidgetLifetimeEvent SelectedEvent;
	bool bHasSelected = false;

	TSharedPtr<IStructureDetailsView> DetailsView;
	TSharedPtr<FStructOnScope> DetailStruct;
};
