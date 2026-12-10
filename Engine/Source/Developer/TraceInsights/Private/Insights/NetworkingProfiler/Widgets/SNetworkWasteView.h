// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Misc/FilterCollection.h"
#include "Misc/TextFilter.h"
#include "SlateFwd.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Views/SHeaderRow.h"
#include "Widgets/Views/STableRow.h"
#include "Widgets/Views/SListView.h"

// TraceServices
#include "TraceServices/Model/NetProfiler.h"

// TraceInsights
#include "Insights/NetworkingProfiler/ViewModels/NetWasteNode.h"

class FMenuBuilder;
class SSearchBox;
class SScrollBar;

namespace TraceServices { class IAnalysisSession; }

namespace UE::Insights { class FTable; class FTableColumn; class ITableCellValueSorter; }

namespace UE::Insights::NetworkingProfiler
{

class SNetworkingProfilerWindow;

typedef TFilterCollection<const FNetWasteNodePtr&> FNetWasteNodeFilterCollection;
typedef TTextFilter<const FNetWasteNodePtr&> FNetWasteNodeTextFilter;

/**
 * Network Waste view. Aggregated FNetProfilerAggregatedTypeStats for the selected
 * packet range, per BridgeConfig TypeStats category. Iris-only; Outgoing connection only.
 */
class SNetworkWasteView : public SCompoundWidget
{
public:
	SNetworkWasteView();
	virtual ~SNetworkWasteView();

	SLATE_BEGIN_ARGS(SNetworkWasteView) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, TSharedPtr<SNetworkingProfilerWindow> InProfilerWindow);

	TSharedPtr<FTable> GetTable() const { return Table; }

	void Reset();
	void ResetStats();
	void UpdateStats(uint32 InGameInstanceIndex, uint32 InConnectionIndex, TraceServices::ENetProfilerConnectionMode InConnectionMode, uint32 InPacketStartIndex, uint32 InPacketEndIndex);

protected:
	// ListView callbacks
	TSharedRef<ITableRow> ListView_OnGenerateRow(FNetWasteNodePtr Node, const TSharedRef<STableViewBase>& OwnerTable);
	void ListView_OnSelectionChanged(FNetWasteNodePtr SelectedItem, ESelectInfo::Type SelectInfo);

	// Header / columns
	void InitializeAndShowHeaderColumns();
	FText GetColumnHeaderText(const FName ColumnId) const;
	TSharedRef<SWidget> TreeViewHeaderRow_GenerateColumnMenu(const FTableColumn& Column);

	// Sorting
	void CreateSortings();
	void UpdateCurrentSortingByColumn();
	void SortNodes();
	EColumnSortMode::Type GetSortModeForColumn(const FName ColumnId) const;
	void SetSortModeForColumn(const FName& ColumnId, EColumnSortMode::Type SortMode);
	void OnSortModeChanged(const EColumnSortPriority::Type SortPriority, const FName& ColumnId, const EColumnSortMode::Type SortMode);

	// Sort actions (header menu)
	bool HeaderMenu_SortMode_IsChecked(const FName ColumnId, const EColumnSortMode::Type InSortMode);
	bool HeaderMenu_SortMode_CanExecute(const FName ColumnId, const EColumnSortMode::Type InSortMode) const;
	void HeaderMenu_SortMode_Execute(const FName ColumnId, const EColumnSortMode::Type InSortMode);

	// Column visibility actions
	bool CanShowColumn(const FName ColumnId) const;
	void ShowColumn(const FName ColumnId);
	bool CanHideColumn(const FName ColumnId) const;
	void HideColumn(const FName ColumnId);
	bool IsColumnVisible(const FName ColumnId) const;
	bool CanToggleColumnVisibility(const FName ColumnId) const;
	void ToggleColumnVisibility(const FName ColumnId);
	bool ContextMenu_ShowAllColumns_CanExecute() const;
	void ContextMenu_ShowAllColumns_Execute();
	bool ContextMenu_ResetColumns_CanExecute() const;
	void ContextMenu_ResetColumns_Execute();

	// Search
	void SearchBox_OnTextChanged(const FText& InFilterText);
	bool SearchBox_IsEnabled() const;
	void HandleItemToStringArray(const FNetWasteNodePtr& NodePtr, TArray<FString>& OutSearchStrings) const;
	void ApplyFiltering();

	// Empty-state hint above the list
	FText GetEmptyHintText() const;
	EVisibility GetEmptyHintVisibility() const;

	void InsightsManager_OnSessionChanged();

protected:
	TSharedPtr<SNetworkingProfilerWindow> ProfilerWindow;
	TSharedPtr<FTable> Table;
	TSharedPtr<const TraceServices::IAnalysisSession>/*Weak*/ Session;

	TSharedPtr<SListView<FNetWasteNodePtr>> ListView;
	TSharedPtr<SHeaderRow> ListHeaderRow;
	TSharedPtr<SScrollBar> ExternalScrollbar;

	TArray<FNetWasteNodePtr> AllItems;
	TArray<FNetWasteNodePtr> FilteredItems;

	TSharedPtr<SSearchBox> SearchBox;
	TSharedPtr<FNetWasteNodeTextFilter> TextFilter;
	TSharedPtr<FNetWasteNodeFilterCollection> Filters;

	// Sorting
	TArray<TSharedPtr<ITableCellValueSorter>> AvailableSorters;
	TSharedPtr<ITableCellValueSorter> CurrentSorter;
	FName ColumnBeingSorted;
	EColumnSortMode::Type ColumnSortMode;

	// Aggregation parameters last set by UpdateStats
	uint32 GameInstanceIndex = 0;
	uint32 ConnectionIndex = 0;
	TraceServices::ENetProfilerConnectionMode ConnectionMode = TraceServices::ENetProfilerConnectionMode::Outgoing;
	uint32 PacketStartIndex = 0;
	uint32 PacketEndIndex = 0;
	bool bStatsValid = false;
};

} // namespace UE::Insights::NetworkingProfiler
