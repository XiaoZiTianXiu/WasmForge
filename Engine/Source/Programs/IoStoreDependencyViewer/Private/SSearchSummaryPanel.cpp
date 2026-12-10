// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SSearchSummaryPanel.h"

#include "IoStoreLoader.h" // FIoStoreAssetInfo

#include "Misc/Paths.h"
#include "Misc/ScopeLock.h"
#include "Styling/AppStyle.h"
#include "Tasks/Task.h"
#include "Widgets/Input/SComboBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SExpandableArea.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/SMultiLineEditableText.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/STableRow.h"

#define LOCTEXT_NAMESPACE "SSearchSummaryPanel"

namespace
{
	// Debounce window — long enough to absorb mid-word typing, short enough to feel live.
	constexpr float DebounceSeconds = 0.300f;
	// Active-timer interval — drives debounce check + "Computing... 0.4s" spinner refresh.
	constexpr float TickIntervalSeconds = 0.100f;
	// Display cap before we collapse the tail into "(other)".
	constexpr int32 TopExtensionLimit = 15;
	// Worker checks cancellation every Nth entry — coarse enough that the check is free.
	constexpr int32 CancelCheckStride = 1 << 16;

	FString FormatSize(uint64 Bytes)
	{
		const double GB = double(Bytes) / (1024.0 * 1024.0 * 1024.0);
		if (GB >= 1.0)
		{
			return FString::Printf(TEXT("%.2f GB"), GB);
		}
		const double MB = double(Bytes) / (1024.0 * 1024.0);
		if (MB >= 1.0)
		{
			return FString::Printf(TEXT("%.2f MB"), MB);
		}
		const double KB = double(Bytes) / 1024.0;
		return FString::Printf(TEXT("%.2f KB"), KB);
	}
}

// Per-extension display row. Lives in the rollup and (sorted/capped) in DisplayedRows.
struct FExtRollupRow
{
	FString Extension;
	int32 Count = 0;
	uint64 Size = 0;
	uint64 CompressedSize = 0;
};

// Immutable result handed from the worker to the game thread. Epoch lets the
// game thread discard a result that has been superseded by a newer keystroke.
struct FSummaryRollup
{
	int32 TotalCount = 0;
	uint64 TotalSize = 0;
	uint64 TotalCompressed = 0;
	TArray<FExtRollupRow> AllRows; // unsorted; full per-ext list (typically < 30 entries)
	uint64 Epoch = 0;
};

namespace
{
	// One-way hand-off payload to the worker thread. Holds a snapshot of the
	// asset pointers so the worker can do its own FileName-extension parsing and
	// per-ext accumulation off the game thread. TSharedPtr is thread-safe (atomic
	// refcount) and FIoStoreAssetInfo fields are immutable post-load, so reading
	// the assets off-thread is safe — game thread only pays for the array copy.
	struct FSummaryJob
	{
		TArray<TSharedPtr<FIoStoreAssetInfo>> AssetSnapshot;
		TSharedRef<std::atomic<bool>> CancelFlag;
		uint64 Epoch;

		FSummaryJob(TSharedRef<std::atomic<bool>> InFlag, uint64 InEpoch)
			: CancelFlag(MoveTemp(InFlag))
			, Epoch(InEpoch)
		{}
	};
}

void SSearchSummaryPanel::Construct(const FArguments& InArgs)
{
	// Sort combo data. Source-of-truth strings; the combo holds TSharedPtrs to them.
	SortBySizeLabel = MakeShared<FString>(TEXT("Sort by size"));
	SortByCountLabel = MakeShared<FString>(TEXT("Sort by count"));
	SortOptions = { SortBySizeLabel, SortByCountLabel };

	ChildSlot
	[
		SNew(SExpandableArea)
		.InitiallyCollapsed(true)
		.AreaTitle(LOCTEXT("AreaTitle", "Search Summary"))
		.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
		.Padding(4.0f)
		.BodyContent()
		[
			SNew(SBox)
			.MaxDesiredHeight(220.0f)
			[
				SNew(SVerticalBox)

				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.0f, 0.0f, 0.0f, 4.0f)
				[
					// Read-only editable so the rollup totals can be selected and Ctrl+C'd.
					SAssignNew(HeaderText, SMultiLineEditableText)
					.Text(LOCTEXT("Empty", "No assets"))
					.IsReadOnly(true)
				]

				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.0f, 0.0f, 0.0f, 4.0f)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					[
						SNew(SComboBox<TSharedPtr<FString>>)
						.OptionsSource(&SortOptions)
						.InitiallySelectedItem(SortBySizeLabel)
						.OnSelectionChanged(this, &SSearchSummaryPanel::OnSortModeChanged)
						.OnGenerateWidget_Lambda([](TSharedPtr<FString> Item)
						{
							return SNew(STextBlock).Text(FText::FromString(Item.IsValid() ? *Item : FString()));
						})
						[
							SNew(STextBlock)
							.Text_Lambda([this]()
							{
								return FText::FromString(SortMode == ESortMode::SizeDesc ? *SortBySizeLabel : *SortByCountLabel);
							})
						]
					]
					+ SHorizontalBox::Slot()
					.FillWidth(1.0f)
					.VAlign(VAlign_Center)
					.Padding(8.0f, 0.0f, 0.0f, 0.0f)
					[
						SAssignNew(StatusText, STextBlock)
						.Font(FAppStyle::GetFontStyle("SmallFont"))
						.ColorAndOpacity(FLinearColor(0.7f, 0.7f, 0.7f))
					]
				]

				+ SVerticalBox::Slot()
				.FillHeight(1.0f)
				[
					SAssignNew(RowsListView, SListView<TSharedPtr<FExtRollupRow>>)
					.ListItemsSource(&DisplayedRows)
					.OnGenerateRow(this, &SSearchSummaryPanel::OnGenerateExtRow)
					.SelectionMode(ESelectionMode::None)
				]
			]
		]
	];
}

SSearchSummaryPanel::~SSearchSummaryPanel()
{
	// Drain the worker before our members tear down. The viewer's
	// WaitForBackgroundTask() normally drains us first, but be defensive in case
	// the panel outlives the viewer's explicit wait.
	WaitForBackgroundTask();
}

void SSearchSummaryPanel::RequestRecompute(const TArray<TSharedPtr<FIoStoreAssetInfo>>& InFilteredAssets)
{
	SourcePtr = &InFilteredAssets;

	// Cancel any in-flight work — its delivery will be discarded by the epoch check.
	if (InFlightCancelFlag.IsValid())
	{
		InFlightCancelFlag->store(true, std::memory_order_relaxed);
		InFlightCancelFlag.Reset();
	}

	++RequestEpoch;

	if (InFilteredAssets.Num() == 0)
	{
		// Skip the debounce + worker round-trip entirely for the trivial case.
		ClearDisplayedState();
		return;
	}

	State = EState::PendingDebounce;
	DebounceFireTime = FSlateApplication::Get().GetCurrentTime() + DebounceSeconds;
	StartTimerIfNeeded();
}

void SSearchSummaryPanel::Reset()
{
	SourcePtr = nullptr;
	// Bump the epoch here too — RequestRecompute bumps before calling its empty-set
	// branch, but Reset is called directly and needs the same race-window guard so a
	// late-arriving worker result can't be mis-applied to a cleared panel.
	++RequestEpoch;
	ClearDisplayedState();
}

void SSearchSummaryPanel::ClearDisplayedState()
{
	if (InFlightCancelFlag.IsValid())
	{
		InFlightCancelFlag->store(true, std::memory_order_relaxed);
		InFlightCancelFlag.Reset();
	}
	State = EState::Idle;
	CurrentRollup.Reset();
	DisplayedRows.Reset();
	if (HeaderText.IsValid())
	{
		HeaderText->SetText(LOCTEXT("Empty", "No assets"));
	}
	if (StatusText.IsValid())
	{
		StatusText->SetText(FText::GetEmpty());
	}
	if (RowsListView.IsValid())
	{
		RowsListView->RequestListRefresh();
	}
}

void SSearchSummaryPanel::WaitForBackgroundTask()
{
	// Flip the cancel flag so the worker bails at its next stride check rather
	// than completing a now-superseded rollup we'd just discard.
	if (InFlightCancelFlag.IsValid())
	{
		InFlightCancelFlag->store(true, std::memory_order_relaxed);
		InFlightCancelFlag.Reset();
	}

	// Block until the worker exits. This is what makes IsOperationInProgress()
	// in the host viewer truthful for the export-entry gate and shutdown — without
	// this wait the worker could still be reading FIoStoreAssetInfo storage that
	// BeginExportAssetsToJson is about to walk under SharedDataLock.
	if (ActiveTask.IsValid() && !ActiveTask.IsCompleted())
	{
		ActiveTask.Wait();
	}
	ActiveTask = UE::Tasks::FTask();

	// Drop any rollup the worker may have stashed between flagging cancel and
	// honoring it — it carries a stale epoch by definition.
	{
		FScopeLock Lock(&PendingLock);
		PendingRollup.Reset();
	}

	State = EState::Idle;
}

void SSearchSummaryPanel::StartTimerIfNeeded()
{
	if (bTimerRegistered)
	{
		return;
	}
	bTimerRegistered = true;
	RegisterActiveTimer(TickIntervalSeconds, FWidgetActiveTimerDelegate::CreateSP(this, &SSearchSummaryPanel::TimerTick));
}

EActiveTimerReturnType SSearchSummaryPanel::TimerTick(double Now, float DeltaTime)
{
	// First, drain any rollup the worker thread stashed since the last tick. This is
	// how worker results actually reach the UI — standalone Slate apps don't pump
	// the GameThread task queue, so we poll our own slot.
	DrainPendingRollup();

	if (State == EState::PendingDebounce)
	{
		if (Now >= DebounceFireTime)
		{
			LaunchWorker();
		}
		else if (StatusText.IsValid())
		{
			StatusText->SetText(LOCTEXT("Waiting", "Waiting for input..."));
		}
		return EActiveTimerReturnType::Continue;
	}

	if (State == EState::Computing)
	{
		// Drive a low-key elapsed-time readout so users can see we're alive on big sets.
		if (StatusText.IsValid())
		{
			const double Elapsed = Now - WorkerStartTime;
			StatusText->SetText(FText::FromString(FString::Printf(TEXT("Computing summary... %.1fs"), Elapsed)));
		}
		return EActiveTimerReturnType::Continue;
	}

	// Idle — nothing pending, nothing in flight; stand down until the next request.
	bTimerRegistered = false;
	return EActiveTimerReturnType::Stop;
}

void SSearchSummaryPanel::LaunchWorker()
{
	if (!SourcePtr || SourcePtr->Num() == 0)
	{
		State = EState::Idle;
		return;
	}

	auto CancelFlag = MakeShared<std::atomic<bool>>(false);
	InFlightCancelFlag = CancelFlag;

	auto Job = MakeShared<FSummaryJob>(CancelFlag, RequestEpoch);
	// Shallow-copy the pointer array on the game thread. Cheap (one atomic refcount
	// bump per entry, no FString or TMap work — measured ~30ms for ~2.7M entries on
	// Fortnite-scale data) vs ~1 s if we did the per-asset string parsing here.
	// The worker does the per-asset extension extraction and accumulation.
	Job->AssetSnapshot = *SourcePtr;

	State = EState::Computing;
	WorkerStartTime = FSlateApplication::Get().GetCurrentTime();

	TWeakPtr<SSearchSummaryPanel> WeakSelf = SharedThis(this);

	ActiveTask = UE::Tasks::Launch(TEXT("SearchSummaryRollup"), [Job, WeakSelf]()
	{
		if (Job->CancelFlag->load(std::memory_order_relaxed))
		{
			return;
		}

		struct FAccum { int32 Count = 0; uint64 Size = 0; uint64 CompressedSize = 0; };
		TMap<FString, FAccum> AccumsByExt;
		AccumsByExt.Reserve(32);

		uint64 TotalSize = 0;
		uint64 TotalCompressed = 0;
		int32 TotalCount = 0;

		const int32 NumEntries = Job->AssetSnapshot.Num();
		for (int32 i = 0; i < NumEntries; ++i)
		{
			if ((i & (CancelCheckStride - 1)) == 0)
			{
				if (Job->CancelFlag->load(std::memory_order_relaxed))
				{
					return;
				}
			}
			const TSharedPtr<FIoStoreAssetInfo>& Asset = Job->AssetSnapshot[i];
			if (!Asset.IsValid())
			{
				continue;
			}
			// Lowercase so ".uasset" / ".UASSET" roll up together.
			FString Ext = FPaths::GetExtension(Asset->FileName, /*bIncludeDot*/ false).ToLower();
			FAccum& A = AccumsByExt.FindOrAdd(MoveTemp(Ext));
			++A.Count;
			A.Size += Asset->Size;
			A.CompressedSize += Asset->CompressedSize;
			TotalSize += Asset->Size;
			TotalCompressed += Asset->CompressedSize;
			++TotalCount;
		}

		TSharedRef<FSummaryRollup> Rollup = MakeShared<FSummaryRollup>();
		Rollup->TotalCount = TotalCount;
		Rollup->TotalSize = TotalSize;
		Rollup->TotalCompressed = TotalCompressed;
		Rollup->Epoch = Job->Epoch;
		Rollup->AllRows.Reserve(AccumsByExt.Num());
		for (TPair<FString, FAccum>& Pair : AccumsByExt)
		{
			Rollup->AllRows.Add({ MoveTemp(Pair.Key), Pair.Value.Count, Pair.Value.Size, Pair.Value.CompressedSize });
		}

		if (Job->CancelFlag->load(std::memory_order_relaxed))
		{
			return;
		}

		// Standalone Slate apps don't pump GameThread task queues — hand the result
		// off via a mutex-guarded slot that the panel's active timer polls.
		if (TSharedPtr<SSearchSummaryPanel> Self = WeakSelf.Pin())
		{
			FScopeLock Lock(&Self->PendingLock);
			Self->PendingRollup = Rollup;
		}
	});
}

void SSearchSummaryPanel::DrainPendingRollup()
{
	TSharedPtr<const FSummaryRollup> Picked;
	{
		FScopeLock Lock(&PendingLock);
		Picked = MoveTemp(PendingRollup);
		PendingRollup.Reset();
	}
	if (Picked.IsValid())
	{
		OnRollupReady(Picked.ToSharedRef());
	}
}

void SSearchSummaryPanel::OnRollupReady(TSharedRef<const FSummaryRollup> Rollup)
{
	// Discard superseded results — newer keystrokes have already requested fresh work.
	if (Rollup->Epoch != RequestEpoch)
	{
		return;
	}

	CurrentRollup = Rollup;
	InFlightCancelFlag.Reset();
	State = EState::Idle;

	PopulateDisplayedRows();
	RefreshHeaderText();
	if (StatusText.IsValid())
	{
		StatusText->SetText(FText::GetEmpty());
	}
}

void SSearchSummaryPanel::PopulateDisplayedRows()
{
	DisplayedRows.Reset();
	if (!CurrentRollup.IsValid())
	{
		if (RowsListView.IsValid())
		{
			RowsListView->RequestListRefresh();
		}
		return;
	}

	// Copy + sort the immutable rollup's rows so the cap+sort choice stays in the
	// game thread without mutating worker output.
	TArray<FExtRollupRow> Rows = CurrentRollup->AllRows;
	if (SortMode == ESortMode::SizeDesc)
	{
		Rows.Sort([](const FExtRollupRow& A, const FExtRollupRow& B) { return A.Size > B.Size; });
	}
	else
	{
		Rows.Sort([](const FExtRollupRow& A, const FExtRollupRow& B) { return A.Count > B.Count; });
	}

	// Top-N + "(other)" aggregate so the listview stays scannable even on builds
	// with long tails of one-off extensions.
	const int32 TotalRows = Rows.Num();
	if (TotalRows > TopExtensionLimit + 1)
	{
		FExtRollupRow Other;
		Other.Extension = TEXT("(other)");
		for (int32 i = TopExtensionLimit; i < TotalRows; ++i)
		{
			Other.Count += Rows[i].Count;
			Other.Size += Rows[i].Size;
			Other.CompressedSize += Rows[i].CompressedSize;
		}
		Rows.SetNum(TopExtensionLimit);
		Rows.Add(MoveTemp(Other));
	}

	DisplayedRows.Reserve(Rows.Num());
	for (FExtRollupRow& Row : Rows)
	{
		DisplayedRows.Add(MakeShared<FExtRollupRow>(MoveTemp(Row)));
	}
	if (RowsListView.IsValid())
	{
		RowsListView->RequestListRefresh();
	}
}

void SSearchSummaryPanel::RefreshHeaderText()
{
	if (!HeaderText.IsValid())
	{
		return;
	}
	if (!CurrentRollup.IsValid())
	{
		HeaderText->SetText(LOCTEXT("Empty", "No assets"));
		return;
	}
	HeaderText->SetText(FText::FromString(FString::Printf(
		TEXT("Total: %d assets  -  %s  (%s compressed)"),
		CurrentRollup->TotalCount,
		*FormatSize(CurrentRollup->TotalSize),
		*FormatSize(CurrentRollup->TotalCompressed))));
}

TSharedRef<ITableRow> SSearchSummaryPanel::OnGenerateExtRow(TSharedPtr<FExtRollupRow> Row, const TSharedRef<STableViewBase>& OwnerTable)
{
	const FString DisplayExt = (Row.IsValid() && !Row->Extension.IsEmpty())
		? (Row->Extension == TEXT("(other)") ? Row->Extension : (TEXT(".") + Row->Extension))
		: TEXT("(no ext)");
	const FString Line = Row.IsValid()
		? FString::Printf(TEXT("%-14s  %7d  %10s  %10s"),
			*DisplayExt, Row->Count, *FormatSize(Row->Size), *FormatSize(Row->CompressedSize))
		: FString();
	// Read-only editable so per-extension row text can be selected and Ctrl+C'd.
	// ListView SelectionMode is None (set at construction), so the row doesn't
	// intercept mouse events that would otherwise prevent text selection.
	return SNew(STableRow<TSharedPtr<FExtRollupRow>>, OwnerTable)
		[
			SNew(SMultiLineEditableText)
			.Text(FText::FromString(Line))
			.Font(FAppStyle::GetFontStyle("MonospacedText"))
			.IsReadOnly(true)
		];
}

void SSearchSummaryPanel::OnSortModeChanged(TSharedPtr<FString> NewItem, ESelectInfo::Type SelectInfo)
{
	const ESortMode New = (NewItem == SortByCountLabel) ? ESortMode::CountDesc : ESortMode::SizeDesc;
	if (New == SortMode)
	{
		return;
	}
	SortMode = New;
	PopulateDisplayedRows();
}

#undef LOCTEXT_NAMESPACE
