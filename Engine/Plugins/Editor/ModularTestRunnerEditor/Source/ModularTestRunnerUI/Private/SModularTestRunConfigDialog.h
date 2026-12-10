// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#if WITH_MODULAR_TEST_RUNNER

#include "E2E/MTFEnv.h"
#include "ModularTestRunnerUICore.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Views/SHeaderRow.h"

class FModularTestViewModel;
class ITableRow;
class STableViewBase;
template <typename ItemType> class SListView;

// The env-recycle override is genuinely three-valued: leave it to each suite, force on, or force off.
enum class EMTFEnvRecycleChoice : uint8
{
	SuiteDefault,
	ForceOn,
	ForceOff
};

class SModularTestRunConfigDialog : public SCompoundWidget
{
public:
	DECLARE_DELEGATE(FOnRunRequested);
	DECLARE_DELEGATE(FOnCancelRequested);

	SLATE_BEGIN_ARGS(SModularTestRunConfigDialog) {}
		SLATE_ARGUMENT(TSharedPtr<FModularTestViewModel>, ViewModel)
		SLATE_EVENT(FOnRunRequested, OnRunRequested)
		SLATE_EVENT(FOnCancelRequested, OnCancelRequested)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	// Escape and Enter are handled here rather than per control, so the popup answers them wherever focus sits.
	virtual bool SupportsKeyboardFocus() const override { return true; }
	MODULARTESTRUNNERUI_API virtual FReply OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override;

private:
	// The editor-context test companion drives these handlers directly, without Slate input simulation.
	friend class FModularTestRunConfigDialogTestAccessor;

	// Every count on the popup comes from the viewmodel's fold, the same one the window's checked count reads.
	ModularTestRunnerUICore::FRunConfigCounts ComputeRunConfigCounts(TArray<ModularTestRunnerUICore::FRunConfigSuiteRow>* OutSuiteRows = nullptr) const;

	TSharedRef<SWidget> BuildSuiteBreakdown();
	EActiveTimerReturnType RefreshSuiteRowsTick(double InCurrentTime, float InDeltaTime);
	MODULARTESTRUNNERUI_API void RefreshSuiteRows();
	void SortSuiteRows();
	void OnSuiteRowsSortChanged(EColumnSortPriority::Type SortPriority, const FName& ColumnId, EColumnSortMode::Type NewSortMode);
	EColumnSortMode::Type GetSuiteRowsSortMode(FName ColumnId) const;

	MODULARTESTRUNNERUI_API FText GetCheckedTestsSummary() const;
	MODULARTESTRUNNERUI_API FText GetCheckedTestsSummaryToolTip() const;
	EMTFBackend GetBackend() const;
	void OnBackendChanged(EMTFBackend NewBackend);
	MODULARTESTRUNNERUI_API int32 GetRunCount() const;
	MODULARTESTRUNNERUI_API void OnRunCountChanged(int32 NewRunCount);
	MODULARTESTRUNNERUI_API void OnRunCountCommitted(int32 NewRunCount, ETextCommit::Type CommitType);
	TOptional<FText> GetTransientConfigDisabledReason() const;
	TOptional<FText> GetBackendControlDisabledReason() const;
	bool IsBackendControlEnabled() const;
	FText GetBackendControlToolTip() const;

	ECheckBoxState GetTestDependenciesCheckState() const;
	MODULARTESTRUNNERUI_API void OnTestDependenciesChanged(ECheckBoxState NewState);
	ECheckBoxState GetSuspendTimeoutsCheckState() const;
	MODULARTESTRUNNERUI_API void OnSuspendTimeoutsChanged(ECheckBoxState NewState);
	ECheckBoxState GetTimeoutScaleEnabledCheckState() const;
	MODULARTESTRUNNERUI_API void OnTimeoutScaleEnabledChanged(ECheckBoxState NewState);
	MODULARTESTRUNNERUI_API double GetTimeoutScaleValue() const;
	void OnTimeoutScaleChanged(double NewScale);
	MODULARTESTRUNNERUI_API void OnTimeoutScaleCommitted(double NewScale, ETextCommit::Type CommitType);
	EMTFEnvRecycleChoice GetRecycleEnvChoice() const;
	MODULARTESTRUNNERUI_API void OnRecycleEnvChanged(EMTFEnvRecycleChoice NewChoice);
	MODULARTESTRUNNERUI_API bool IsResetAdvancedEnabled() const;
	MODULARTESTRUNNERUI_API FReply OnClickResetAdvanced();
	bool IsAdvancedControlEnabled() const;
	bool IsTimeoutScaleValueEnabled() const;
	FText GetAdvancedControlToolTip(FText EnabledToolTip) const;
	MODULARTESTRUNNERUI_API bool IsRunEnabled() const;
	MODULARTESTRUNNERUI_API FText GetRunButtonText() const;
	MODULARTESTRUNNERUI_API FText GetRunButtonToolTip() const;
	MODULARTESTRUNNERUI_API FReply OnClickRun();
	MODULARTESTRUNNERUI_API FReply OnClickCancel();

	TSharedRef<SWidget> BuildBackendControl();
	TSharedRef<SWidget> BuildRunCountControl();
	TSharedRef<SWidget> BuildAdvancedHeader();
	TSharedRef<SWidget> BuildAdvancedControls();
	TSharedRef<SWidget> BuildTimeoutScaleControl();
	TSharedRef<SWidget> BuildRecycleEnvControl();

	TSharedPtr<FModularTestViewModel> ViewModel;

	// Re-minted from the fold only when the dirty serial moves; the pointers persist across quiet ticks so SListView reuses the widgets keyed on them.
	TArray<TSharedPtr<ModularTestRunnerUICore::FRunConfigSuiteRow>> SuiteRows;
	TSharedPtr<SListView<TSharedPtr<ModularTestRunnerUICore::FRunConfigSuiteRow>>> SuiteRowsListView;

	FName SuiteRowsSortColumn;
	EColumnSortMode::Type SuiteRowsSortMode = EColumnSortMode::Descending;

	// MAX_uint64 never matches a live serial, so the first tick always refreshes.
	uint64 LastRefreshedDirtySerial = MAX_uint64;

	FOnRunRequested OnRunRequested;
	FOnCancelRequested OnCancelRequested;
};

#endif // WITH_MODULAR_TEST_RUNNER
