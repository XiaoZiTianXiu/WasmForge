// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Tasks/Task.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Views/SListView.h"

#include <atomic>

class SMultiLineEditableText;
class STextBlock;
struct FIoStoreAssetInfo;
struct FSummaryRollup;
struct FExtRollupRow;

/**
 * Rollup of size and per-extension counts over whatever the asset list is currently
 * showing. Lives below the left-pane SListView. Recompute is kicked from the tail
 * of UpdateAssetList(); a short debounce window absorbs typing, then a worker task
 * walks a POD snapshot off-thread so the UI stays snappy at multi-million-asset
 * scale. Cancellation is via a shared atomic flag — a fresh request flips the
 * in-flight worker's flag and supersedes its delivery via an epoch check.
 */
class SSearchSummaryPanel : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SSearchSummaryPanel) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual ~SSearchSummaryPanel();

	/**
	 * Notify that FilteredAssets has changed. Resets the debounce window; an active
	 * recompute (if any) is cancelled. The reference must remain valid for the
	 * panel's lifetime (FIoStoreAssetInfo storage outlives the widget by design).
	 */
	void RequestRecompute(const TArray<TSharedPtr<FIoStoreAssetInfo>>& InFilteredAssets);

	/** Cancel in-flight work and clear the displayed rollup. */
	void Reset();

	/** True while a recompute is debounced or a worker task is running off-thread.
	 *  Surfaced so SIoStoreDependencyViewer::IsOperationInProgress() can include the
	 *  summary worker — script automation and the export-entry gate then naturally
	 *  serialize against it instead of racing the same FIoStoreAssetInfo storage. */
	bool IsBusy() const { return State != EState::Idle; }

	/** Cancel any pending/in-flight work and block until the worker task exits.
	 *  Called from the viewer's WaitForBackgroundTask() so shutdown and the export
	 *  entry can drain the panel without racing its off-thread reads. */
	void WaitForBackgroundTask();

private:
	enum class EState : uint8 { Idle, PendingDebounce, Computing };
	enum class ESortMode : uint8 { SizeDesc, CountDesc };

	void StartTimerIfNeeded();
	EActiveTimerReturnType TimerTick(double Now, float DeltaTime);

	void LaunchWorker();
	void DrainPendingRollup();
	void OnRollupReady(TSharedRef<const FSummaryRollup> Rollup);
	/** Cancel in-flight work and blank the displayed rollup. Shared by Reset() and the empty-set branch of RequestRecompute(). */
	void ClearDisplayedState();

	void PopulateDisplayedRows();
	void RefreshHeaderText();
	TSharedRef<ITableRow> OnGenerateExtRow(TSharedPtr<FExtRollupRow> Row, const TSharedRef<STableViewBase>& OwnerTable);
	void OnSortModeChanged(TSharedPtr<FString> NewItem, ESelectInfo::Type SelectInfo);

	// Source array (owned by the host widget). Borrowed reference; valid for our lifetime.
	const TArray<TSharedPtr<FIoStoreAssetInfo>>* SourcePtr = nullptr;

	// State + scheduling
	EState State = EState::Idle;
	uint64 RequestEpoch = 0;
	double DebounceFireTime = 0.0;
	double WorkerStartTime = 0.0;
	bool bTimerRegistered = false;

	// In-flight worker hand-off
	TSharedPtr<std::atomic<bool>> InFlightCancelFlag;

	// Handle to the launched worker so WaitForBackgroundTask() can block on it.
	// Set under game thread in LaunchWorker; cleared in WaitForBackgroundTask.
	UE::Tasks::FTask ActiveTask;

	// Worker → game-thread handoff. Standalone Slate apps don't pump
	// ENamedThreads::GameThread tasks, so the worker drops its result here
	// behind a critical section; the panel's active timer picks it up.
	FCriticalSection PendingLock;
	TSharedPtr<const FSummaryRollup> PendingRollup;

	// Last successfully delivered rollup (immutable from here on)
	TSharedPtr<const FSummaryRollup> CurrentRollup;

	// Display rows (top-N + (other), sorted per current SortMode)
	TArray<TSharedPtr<FExtRollupRow>> DisplayedRows;

	// Sort UI
	ESortMode SortMode = ESortMode::SizeDesc;
	TArray<TSharedPtr<FString>> SortOptions;
	TSharedPtr<FString> SortByCountLabel;
	TSharedPtr<FString> SortBySizeLabel;

	// Widgets
	TSharedPtr<SMultiLineEditableText> HeaderText;
	TSharedPtr<STextBlock> StatusText;
	TSharedPtr<SListView<TSharedPtr<FExtRollupRow>>> RowsListView;
};
