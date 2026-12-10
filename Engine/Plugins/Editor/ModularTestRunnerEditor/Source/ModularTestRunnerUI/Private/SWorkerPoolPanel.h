// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#if WITH_MODULAR_TEST_RUNNER

#include "E2E/MTFE2EWarmPool.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Views/SListView.h"

class ITableRow;
class STableViewBase;

// One row's worth of live data; RefreshFromPool reuses the existing row for a still-present slot so SListView selection survives the poll.
struct FWorkerPoolRowItem
{
	UE::MTF::E2E::FWarmPoolSlotSnapshot Snapshot;
};

class SWorkerPoolPanel : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SWorkerPoolPanel) {}
#if !UE_BUILD_SHIPPING
		// SLATE_ARGUMENT alone leaves this uninitialized.
		SLATE_ARGUMENT_DEFAULT(UE::MTF::E2E::FMTFE2EWarmPool*, PoolOverrideForTest) { nullptr };
#endif
	SLATE_END_ARGS()

	MODULARTESTRUNNERUI_API void Construct(const FArguments& InArgs);
	MODULARTESTRUNNERUI_API virtual ~SWorkerPoolPanel() override;

private:
	friend class FWorkerPoolPanelTestAccessor;

	UE::MTF::E2E::FMTFE2EWarmPool* GetActivePool() const;

	// Timer callback: re-pulls the pool and rebuilds RowItems + the summary text.
	MODULARTESTRUNNERUI_API EActiveTimerReturnType RefreshFromPool(double CurrentTime, float DeltaTime);

	TSharedRef<ITableRow> OnGenerateRow(TSharedPtr<FWorkerPoolRowItem> Item, const TSharedRef<STableViewBase>& OwnerTable);
	TSharedPtr<SWidget> OnContextMenuOpening();
	void OnKillSelectedClicked();
	FText GetSummaryText() const;

	TArray<TSharedPtr<FWorkerPoolRowItem>> RowItems;
	TSharedPtr<SListView<TSharedPtr<FWorkerPoolRowItem>>> ListView;
	FText SummaryText;

#if !UE_BUILD_SHIPPING
	// Caller's pool must outlive this widget.
	UE::MTF::E2E::FMTFE2EWarmPool* PoolOverrideForTest = nullptr;
#endif
};

#endif // WITH_MODULAR_TEST_RUNNER
