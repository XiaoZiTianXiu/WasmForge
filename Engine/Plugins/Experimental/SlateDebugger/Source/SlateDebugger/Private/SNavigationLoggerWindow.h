// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once
#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Views/SListView.h"
#include "Widgets/Views/SHeaderRow.h"
#include "NavLogTypes.h"

class FStructOnScope;
class IStructureDetailsView;
class ITableRow;
class STableViewBase;
struct FSlateIcon;

// Editor tab: live view of recorded Slate/CommonUI focus & navigation events with recording
// controls, filters, and a per-event detail panel. Reads the recorder singleton in-process.
class SNavigationLoggerWindow : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SNavigationLoggerWindow) {}
	SLATE_END_ARGS()

	virtual ~SNavigationLoggerWindow() override;
	void Construct(const FArguments& InArgs);

private:
	using FEntryPtr = TSharedPtr<FNavLogTimelineEntry>;

	TSharedRef<ITableRow> OnGenerateRow(FEntryPtr Item, const TSharedRef<STableViewBase>& Owner);
	void OnSelectionChanged(FEntryPtr Item, ESelectInfo::Type SelectInfo);
	EActiveTimerReturnType TickRefresh(double InCurrentTime, float InDeltaTime);

	void PullNewEntries();   // append entries with Seq > LastSeenSeq (while recording)
	void RebuildVisible();   // apply filters -> VisibleEntries, refresh the list

	bool PassesFilter(const FNavLogTimelineEntry& E) const;

	FReply OnStartClicked();
	FReply OnStopClicked();
	FReply OnClearClicked();

	// Toolbar
	FText GetRecordToggleLabel() const;
	FSlateIcon GetRecordToggleIcon() const;
	bool IsRecordingChecked() const;
	void OnToggleRecord();
	TSharedRef<SWidget> MakeFilterMenu();
	TSharedRef<SWidget> MakeOptionsMenu();
	TSharedRef<SWidget> BuildToolbar();

	FText GetStatusText() const;
	FText GetSummaryText() const;
	FText GetEmptyListText() const;
	EVisibility GetEmptyListVisibility() const;
	EVisibility GetSelectedVisibility() const;
	FText GetCallstackText() const;
	FText GetWidgetPathText() const;

	EColumnSortMode::Type GetSortModeForColumn(FName ColumnId) const;
	void OnColumnSort(EColumnSortPriority::Type, const FName& ColumnId, EColumnSortMode::Type NewMode);
	void SaveColumnConfig() const;
	void LoadColumnConfig();
	void OnHiddenColumnsChanged();

	TArray<FEntryPtr> AllEntries;
	TArray<FEntryPtr> VisibleEntries;
	int64 LastSeenSeq = -1;
	int64 LastNextSeq = -1;   // last recorder GetNextSeq() we processed (change/reset detection)
	TSharedPtr<SListView<FEntryPtr>> ListView;
	TSharedPtr<SHeaderRow> HeaderRow;
	FName SortColumn = FName("Seq");
	bool bSortAscending = true;
	double BaseTimeSeconds = 0.0;
	TArray<FName> HiddenColumnsCfg;   // loaded from config; applied after header build

	TBitArray<> EnabledTypes;   // indexed by (int32)ENavLogEventType; initialized in Construct
	FString SearchLower;
	int32 FilterUser = -1;

	int32 PendingBufferSize = 16384;
	bool bCaptureCallstack = true;
	bool bIgnoreOwnEvents = true;        // applied on Start: drop events from this tab
	bool bCaptureNavCandidates = true;   // applied on Start: record the hit-test candidates of each navigation

	FNavLogRecord SelectedRecord;
	FString SelectedSummary;
	bool bHasSelected = false;

	TSharedPtr<IStructureDetailsView> DetailsView;
	TSharedPtr<FStructOnScope> DetailStruct;
};
