// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#if WITH_MODULAR_TEST_RUNNER

#include "Framework/Text/TextLayout.h"
#include "Misc/FilterCollection.h"
#include "Misc/TextFilter.h"
#include "ModularTestLiveStatus.h"
#include "MTFResolutionPreference.h"
#include "Widgets/Layout/SSplitter.h"
#include "Styling/SlateTypes.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Views/STreeView.h"

class FModularTestViewModel;
struct FTestLogMessage;
class FTestItemBase;
class IDetailsView;
class SCheckBox;
class SComboButton;
class SEditableTextBox;
class SDockTab;
class SFilterSearchBox;
class SHeaderRow;
class SModularTestRunTabs;
class SMultiLineEditableTextBox;
class SScrollBar;
struct FModularTestRunTabConfig;

namespace ModularTestRunnerUICore
{
	struct FRunManifest;
	struct FRunTestState;
}

using FTestItemPtr = TSharedPtr<FTestItemBase>;

class SModularTestRunnerWindow : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SModularTestRunnerWindow) {}
		SLATE_ARGUMENT(TSharedPtr<FModularTestViewModel>, InjectedViewModel)
		SLATE_ARGUMENT(TSharedPtr<SDockTab>, OwnerTab)
	SLATE_END_ARGS()

	MODULARTESTRUNNERUI_API void Construct(const FArguments& InArgs);
	MODULARTESTRUNNERUI_API virtual ~SModularTestRunnerWindow() override;

private:
	// The editor-context test companion injects live-status state and drives these handlers directly.
	friend class FModularTestRunnerWindowTestAccessor;

	MODULARTESTRUNNERUI_API TSharedRef<ITableRow> OnGenerateRow(FTestItemPtr Item, const TSharedRef<STableViewBase>& OwnerTable);
	void OnGetChildren(FTestItemPtr Item, TArray<FTestItemPtr>& OutChildren);
	MODULARTESTRUNNERUI_API void OnSelectionChanged(FTestItemPtr Item, ESelectInfo::Type);
	MODULARTESTRUNNERUI_API void OnItemDoubleClicked(FTestItemPtr Item);
	void OnMountRequested(const TArray<FTestItemPtr>& Items) const;
	void OnUnmountRequested(const TArray<FTestItemPtr>& Items) const;

	MODULARTESTRUNNERUI_API void OnCheckStateChanged(ECheckBoxState NewState, FTestItemPtr Item);
	void OnDataChanged();
	void ReselectRebuiltItem();
	MODULARTESTRUNNERUI_API FReply OnClickRunButton();
	MODULARTESTRUNNERUI_API void OpenRunConfigDialog();
	TSharedRef<SWidget> BuildRunConfigContent();
	void CloseRunConfigDialog();
	MODULARTESTRUNNERUI_API void HandleRunConfigAccepted();
	FModularTestRunTabConfig BuildTabConfigForManifest(const ModularTestRunnerUICore::FRunManifest& Manifest) const;
	void HandleRunDispatched(const ModularTestRunnerUICore::FRunManifest& Manifest);
	void HandleRunQueued(const ModularTestRunnerUICore::FRunManifest& Manifest);
	void HandleDequeueRequested(int32 QueueId);
	void HandleQueuedRunRefused(int32 QueueId);
	MODULARTESTRUNNERUI_API void HandleRerunRequested(const ModularTestRunnerUICore::FRunManifest& Manifest, const FModularTestRunTabConfig& Config);
	bool CanRerunNow() const;
	void HandleRunTestStateChanged(const ModularTestRunnerUICore::FRunTestState& State);
	void HandleRunPhaseEvent(const FModularTestPhaseEvent& Event);
	void RequestCancelRun();
	void OnRunStateChanged() const;
	MODULARTESTRUNNERUI_API void OnFilterTextChanged(const FText& InText);
	MODULARTESTRUNNERUI_API void OnTagsFilterTextChanged(const FText& InText);
	void UpdateFilters();
	void OnFilterChanged();

	TSet<FName> GetExpansionKeys() const;
	void SetExpansionFromKeys(const TArray<TSharedPtr<FTestItemBase>>& Items, const TSet<FName>& Keys);
	MODULARTESTRUNNERUI_API FText OnGetCheckedTestsCount() const;
	bool IsInMountMode() const;
	MODULARTESTRUNNERUI_API FText GetRunButtonLabel() const;
	MODULARTESTRUNNERUI_API bool IsRunButtonEnabled() const;
	FText OnGetLogMessageTitle() const;
	MODULARTESTRUNNERUI_API TSharedPtr<SWidget> OnContextMenuOpening() const;

	MODULARTESTRUNNERUI_API ECheckBoxState GetCheckState(FTestItemPtr Item) const;
	void SetCheckState(const FTestItemPtr& Item, bool bChecked, bool bIsCascade = false, bool bRespectFilters = true) const;
	MODULARTESTRUNNERUI_API void SetCheckStateForAllItems(bool bCheckAllItems);
	TOptional<ECheckBoxState> ComputeFilteredAllItemsCheckState() const;
	MODULARTESTRUNNERUI_API ECheckBoxState GetAllItemsCheckState() const;
	MODULARTESTRUNNERUI_API void OnAllItemsCheckStateChanged(ECheckBoxState NewState);
	MODULARTESTRUNNERUI_API EVisibility GetDetailsPanelVisibility() const;
	MODULARTESTRUNNERUI_API FReply OnLogBarClicked();
	MODULARTESTRUNNERUI_API EVisibility GetLogContentVisibility() const;
	SSplitter::ESizeRule GetLogPanelSizeRule() const;
	const FSlateBrush* GetLogBarArrowBrush() const;
	ECheckBoxState GetDetailsToggleCheckState() const;
	void OnDetailsToggleCheckStateChanged(ECheckBoxState NewState);
	MODULARTESTRUNNERUI_API void ToggleDetailsPanel();
	MODULARTESTRUNNERUI_API const FSlateBrush* GetRunAutomationIcon() const;
	MODULARTESTRUNNERUI_API FSlateColor GetRunAutomationIconColor() const;
	TSharedRef<SWidget> BuildRunButton();
	TSharedRef<SWidget> BuildRefreshButton() const;
	TSharedRef<SWidget> BuildResolveButton();
	TSharedRef<SWidget> BuildResolveMenuContent();
	TSharedRef<SWidget> BuildWorkersButton() const;
	void ResolveExternal(const FString& UnresolvedRef);
	TSharedRef<SWidget> BuildResolutionPreferenceComboBox();
	TSharedRef<SWidget> BuildTagsInsertDropdown();
	TSharedRef<SWidget> BuildLiveStatusRow() const;
	void UpdateMessageLogs(bool bIgnoreFocus = false);
	MODULARTESTRUNNERUI_API bool DoesItemPassesFilters(const FTestItemPtr& Item) const;
	bool IsItemVisibleForScope(const TSharedPtr<FTestItemBase>& Item) const;

	EActiveTimerReturnType RefreshLiveStatus(double InCurrentTime, float InDeltaTime);
	MODULARTESTRUNNERUI_API void ApplyLiveStatusSnapshot(const FModularTestLiveStatus& NewSnapshot);
	MODULARTESTRUNNERUI_API FText GetLiveStatusHeadline() const;
	MODULARTESTRUNNERUI_API FText GetLiveStatusDetailText() const;
	MODULARTESTRUNNERUI_API EVisibility GetLiveStatusRowVisibility() const;
	MODULARTESTRUNNERUI_API EVisibility GetLiveStatusBudgetVisibility() const;
	MODULARTESTRUNNERUI_API EVisibility GetLiveStatusDetailVisibility() const;
	MODULARTESTRUNNERUI_API TOptional<float> GetLiveStatusBudgetFraction() const;
	MODULARTESTRUNNERUI_API FSlateColor GetLiveStatusBudgetColor() const;
	MODULARTESTRUNNERUI_API EVisibility GetLiveTestRowVisibility(const FString& ItemRegisteredPath) const;
	MODULARTESTRUNNERUI_API EVisibility GetLiveSuiteRowVisibility(const FString& SuiteDisplayName) const;
	MODULARTESTRUNNERUI_API FText GetLiveRowElapsedText() const;

	TSharedPtr<FModularTestViewModel> ViewModel;
	TSharedPtr<STreeView<FTestItemPtr>> TreeView;
	TSharedPtr<SHeaderRow> TreeHeaderRow;
	TSharedPtr<SModularTestRunTabs> RunTabs;
	TSharedPtr<SMultiLineEditableTextBox> LogTextBox;
	TSharedPtr<SScrollBar> LogScrollBar;
	TSharedPtr<SComboButton> ResolveComboButton;
	TSharedPtr<SEditableTextBox> ResolveTextBox;
	FEditableTextBoxStyle LogTextBoxStyle;
	FTextLocation LastLogLine;
	bool bLogTextStale = false;
	bool bLogScrollToEndPending = false;
	bool bReselectingRebuiltItem = false;
	FTestItemPtr SelectedItem;
	TArray<TSharedRef<FTestLogMessage>> MessageLogs;
	TSharedPtr<IDetailsView> DetailsView;
	TArray<TSharedPtr<EModularTestResolutionPreference>> ResolutionPreferenceOptions;
	TSharedPtr<SCheckBox> DetailsToggleCheckbox;
	bool bDetailsPanelVisible = false;
	bool bLogPanelExpanded = false;

	TSharedPtr<TFilterCollection<FTestItemPtr> > FilterCollection;
	TSharedPtr<TTextFilter<FTestItemPtr>> TextFilter;
	TSharedPtr<TTextFilter<FTestItemPtr>> TagsTextFilter;
	TSharedPtr<SFilterSearchBox> TagsSearchBox;
	TMap<FTestItemPtr, bool> FilteredItems;
	TArray<FTestItemPtr> FilteredRootItems;

	TSet<FName> ExpandedKeys;
	bool bHasLoadedExpandedKeys = false;

	FModularTestLiveStatus LiveStatusSnapshot;
	bool bCancelRequested = false;

	// Retained so a test can stop the poll overwriting an injected snapshot; production never unregisters it.
	TSharedPtr<FActiveTimerHandle> LiveStatusPollHandle;
};

#endif // WITH_MODULAR_TEST_RUNNER
