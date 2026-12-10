// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AutomationState.h"
#include "Containers/VersePath.h"
#include "CoreMinimal.h"
#include "Misc/FilterCollection.h"
#include "Misc/TextFilter.h"
#include "ModularTestConfig.h"
#include "Styling/SlateTypes.h"
#include "Templates/Function.h"

#if WITH_MODULAR_TEST_RUNNER

class FTestItemBase;
class FPluginItem;
class FSuiteItem;
class FTestCaseItem;
class FAutomationTestExecutionInfo;
struct ITestItemVisitor;
struct FSlateBrush;
struct FTestLogMessage;
struct FModularTestLiveStatus;
struct FModularTestPhaseEvent;
enum class EPluginMountState : uint8;
enum class EPluginOrigin : uint8;
enum class EModularTestPhaseOutcome : uint8;
enum class EMTFBackend : uint8;

namespace ModularTestRunnerUICore
{
	// A run count is an in-process pass loop, so an unbounded value burns the whole session instead of failing fast.
	constexpr int32 MinRunCount = 1;
	constexpr int32 MaxRunCount = 100;

	// The framework setter rejects non-positive scales; the floor keeps the spinbox from ever offering one.
	constexpr double MinTimeoutScale = 0.1;
	constexpr double MaxTimeoutScale = 100.0;

	struct FRunTally
	{
		int32 Total = 0;
		int32 Passed = 0;
		int32 Failed = 0;
		int32 Skipped = 0;
		int32 XFail = 0;
		int32 Excluded = 0;
		TSet<FString> PluginNames;
	};

	struct FRunButtonMode
	{
		bool bMountMode = false;
		int32 SelectedMountableCount = 0;
	};

	MODULARTESTRUNNERUI_API FRunButtonMode ComputeRunButtonMode(const TArray<TSharedPtr<FTestItemBase>>& SelectedItems);


	struct FPreservedTestState
	{
		bool bChecked = false;
		EAutomationState Status = EAutomationState::NotRun;
		TArray<TSharedRef<FTestLogMessage>> LogMessages;
	};

	struct FPreservedTreeState
	{
		TMap<FName, FPreservedTestState> States;
		TMap<FName, TArray<TSharedRef<FTestLogMessage>>> PluginLogs;
		TMap<FName, FPreservedTestState> SuiteStates;
	};

	enum class ERunManifestRowKind : uint8
	{
		Test,
		SuiteSetup,
		SuiteTeardown
	};

	enum class ERunManifestDispatch : uint8
	{
		Dispatched,
		ContextExcluded,
		CollisionExcluded
	};

	struct FRunManifestRow
	{
		FString BroadcastKey;

		// The executor's raw registered path; the live status echoes this exact string, never the normalized key.
		FString RegisteredPath;

		FString DisplayName;
		FString SuiteDisplayName;
		FString PluginName;
		ERunManifestRowKind Kind = ERunManifestRowKind::Test;
		ERunManifestDispatch Dispatch = ERunManifestDispatch::Dispatched;
	};

	// The dispatched set captured at accept; rows carry no order claim because dispatch order is runner-internal.
	struct FRunManifest
	{
		TArray<FRunManifestRow> Rows;
		int32 RunCount = 1;

		// Links a parked run's later dispatch back to its queued tab; INDEX_NONE for runs that never queued.
		int32 QueueId = INDEX_NONE;
	};

	struct FRunTestState
	{
		FString BroadcastKey;
		EAutomationState Status = EAutomationState::NotRun;
		double DurationSeconds = 0.0;
		bool bHasWarnings = false;
		TArray<FTestLogMessage> Entries;
	};

	MODULARTESTRUNNERUI_API FString MakeBroadcastKey(const FString& RegisteredPath);

	MODULARTESTRUNNERUI_API bool HasSkipEntry(const FAutomationTestExecutionInfo& Info);

	MODULARTESTRUNNERUI_API bool HasXFailEntry(const FAutomationTestExecutionInfo& Info);

	MODULARTESTRUNNERUI_API bool HasWarningEntry(const FAutomationTestExecutionInfo& Info);

	MODULARTESTRUNNERUI_API EAutomationState MergeTestStatus(EAutomationState CurrentStatus, EAutomationState NewStatus);

	MODULARTESTRUNNERUI_API const FSlateBrush* GetTestStatusBrush(EAutomationState Status);

	MODULARTESTRUNNERUI_API FString DescribeRunOutcome(EModularTestPhaseOutcome Outcome);

	MODULARTESTRUNNERUI_API TSharedPtr<FTestItemBase> LookupByBroadcastKey(const TMap<FString, TSharedPtr<FTestItemBase>>& TestItemsByBroadcastKey, const FString& FullName);

	MODULARTESTRUNNERUI_API bool TryAddBroadcastKey(TMap<FString, TSharedPtr<FTestItemBase>>& TestItemsByBroadcastKey, const FString& RegisteredPath, const TSharedPtr<FTestItemBase>& Item);

	MODULARTESTRUNNERUI_API TArray<FTestLogMessage> TranslateExecutionEntries(const FAutomationTestExecutionInfo& Info);

	MODULARTESTRUNNERUI_API TMap<UE::Core::FVersePath, FString> BuildVersePathToPluginNameMap();

	MODULARTESTRUNNERUI_API FString ResolveRefToLocalPluginName(const FModularTestUnresolvedPluginRef& Ref, const TMap<UE::Core::FVersePath, FString>& VersePathToName);

	MODULARTESTRUNNERUI_API bool IsRefLocallyResolvable(const FModularTestUnresolvedPluginRef& Ref, const TMap<UE::Core::FVersePath, FString>& VersePathToName, const TFunction<bool(const FString&)>& IsPluginValid);

	MODULARTESTRUNNERUI_API bool AreAllEntryRefsLocal(const FModularTestConfig& Config, const TMap<UE::Core::FVersePath, FString>& VersePathToName, const TFunction<bool(const FString&)>& IsPluginValid);

	MODULARTESTRUNNERUI_API TMap<FString, EPluginMountState> ClassifyParentMountStates(const TArray<FString>& RegisteredParents, const TMap<FString, FModularTestConfig>& ConfigsByParent, const TSet<FModularTestUnresolvedPluginRef>& MountedRefSet, const TFunction<bool(const FModularTestConfig&)>& HasMountedCompanion, const TFunction<bool(const FModularTestConfig&)>& HasFailedCompanion, const TFunction<FModularTestUnresolvedPluginRef(const FString&)>& ResolveParentRef = nullptr);

	MODULARTESTRUNNERUI_API void BuildParentLogMessages(const TArray<TSharedPtr<FTestItemBase>>& RootItems, const TSet<FModularTestUnresolvedPluginRef>& MountedRefSet, const TMap<FString, FModularTestConfig>& ConfigsByParent, const TMap<FString, FString>& CompanionSkipReasons, const TMap<FString, FString>& CompanionFailureReasons);

	// An Error or Warning entry anywhere in the log means the panel has something worth the user's attention.
	MODULARTESTRUNNERUI_API bool ShouldAutoExpandLogPanel(const TArray<TSharedRef<FTestLogMessage>>& Logs);

	// Which plugin root a discovered test plugin's folder sits under; one the manager cannot place falls to Self Tests.
	MODULARTESTRUNNERUI_API EPluginOrigin ClassifyPluginOrigin(const FString& PluginName);

	// Nests plugin roots under their origin group rows in a fixed order; empty groups are omitted.
	MODULARTESTRUNNERUI_API TArray<TSharedPtr<FTestItemBase>> BuildOriginGroups(const TArray<TSharedPtr<FTestItemBase>>& PluginRoots);
	MODULARTESTRUNNERUI_API TArray<TSharedPtr<FTestItemBase>> BuildOriginGroups(const TArray<TSharedPtr<FTestItemBase>>& PluginRoots, TFunctionRef<EPluginOrigin(const FString&)> ClassifyOrigin);

	// Yields the plugin-level roots, descending one level through any origin group; flat plugin roots pass through unchanged.
	MODULARTESTRUNNERUI_API TArray<TSharedPtr<FTestItemBase>> ExpandGroupRoots(const TArray<TSharedPtr<FTestItemBase>>& RootItems);


	struct FRunConfigCounts
	{
		int32 Checked = 0;
		int32 WillRun = 0;
		int32 SkippedSuites = 0;
		int32 SkippedTests = 0;
		bool bAnyBackendConcept = false;
	};

	// One row per suite holding checked tests, in tree order; RequiredBackend is set exactly when bWillSkip.
	struct FRunConfigSuiteRow
	{
		FString SuiteDisplayName;
		int32 CheckedTests = 0;
		bool bWillSkip = false;
		TOptional<EMTFBackend> RequiredBackend;
	};

	// One walk produces every count, so the surfaces reading them cannot diverge. Checked and bAnyBackendConcept are backend-invariant; SelectedBackend only splits WillRun from the skip counts. OutSuiteRows is reset and holds the walk's suite breakdown.
	MODULARTESTRUNNERUI_API FRunConfigCounts ComputeRunConfigCounts(const TArray<TSharedPtr<FTestItemBase>>& RootItems, EMTFBackend SelectedBackend, const TFunction<bool(const FTestCaseItem&)>& IsApplicable, const TFunction<bool(const TSharedPtr<FTestItemBase>&)>& IsVisible = {}, TArray<FRunConfigSuiteRow>* OutSuiteRows = nullptr);

	MODULARTESTRUNNERUI_API TSet<FString> BuildCheckedRunPaths(const TMap<FString, TSharedPtr<FTestItemBase>>& TestItemsByBroadcastKey, const TFunction<bool(const FTestCaseItem&)>& IsApplicable, const TFunction<bool(const TSharedPtr<FTestItemBase>&)>& IsVisible = {});

	MODULARTESTRUNNERUI_API FRunManifest BuildRunManifest(const TMap<FString, TSharedPtr<FTestItemBase>>& TestItemsByBroadcastKey, const TSet<FString>& CheckedRunPaths, const TArray<TSharedPtr<FTestItemBase>>& VisibleCheckedTests, const TFunction<bool(const FTestCaseItem&)>& IsApplicable);

	// Empty for dispatched rows, so the label doubles as the row's not-dispatched marker.
	MODULARTESTRUNNERUI_API FString DescribeManifestRowExclusion(ERunManifestDispatch Dispatch);

	// Empty when no Error entry exists; multi-line errors flatten so the excerpt stays a single row.
	MODULARTESTRUNNERUI_API FString MakeFirstErrorExcerpt(const TArray<FTestLogMessage>& Entries, int32 MaxChars);

	// Empty when no total exists yet; both counts describe the pass in flight, which CompletedPasses names.
	MODULARTESTRUNNERUI_API FString FormatRunTabProgress(int32 CompletedTests, int32 TotalTests, int32 RunCount, int32 CompletedPasses);

	// Empty when nothing dispatched, so the caller can fall back to an ordinal label.
	MODULARTESTRUNNERUI_API FString ComputeRunScopeLabel(const FRunManifest& Manifest);

	MODULARTESTRUNNERUI_API void AccumulateTestEnd(FRunTally& Tally, EAutomationState NewStatus, const FString& PluginName, bool bIsExpectedFailure);

	MODULARTESTRUNNERUI_API bool EmitAndResetSummary(FRunTally& Tally, const TArray<TSharedPtr<FTestItemBase>>& RootItems);

	MODULARTESTRUNNERUI_API void ResetForRun(FRunTally& Tally, const TArray<TSharedPtr<FTestItemBase>>& RootItems, const TArray<TSharedPtr<FTestItemBase>>& CheckedTests, const TSet<FString>& CheckedPluginNames);

	MODULARTESTRUNNERUI_API TArray<FPluginItem*> SelectMountablePlugins(const TArray<TSharedPtr<FTestItemBase>>& PluginItems);

	MODULARTESTRUNNERUI_API TArray<FPluginItem*> SelectUnmountablePlugins(const TArray<TSharedPtr<FTestItemBase>>& PluginItems);

	MODULARTESTRUNNERUI_API bool MarkMountingAndAccumulate(const TArray<FPluginItem*>& MountablePlugins, TArray<FModularTestUnresolvedPluginRef>& MountedRefs, EPluginMountState PendingState);
	MODULARTESTRUNNERUI_API void PromoteQueuedMountsToMounting(const TArray<TSharedPtr<FTestItemBase>>& RootItems);

	MODULARTESTRUNNERUI_API FPreservedTreeState CapturePreservedState(const TArray<TSharedPtr<FTestItemBase>>& RootItems);

	MODULARTESTRUNNERUI_API void ApplyPreservedState(const TArray<TSharedPtr<FTestItemBase>>& FreshRoots, const FPreservedTreeState& Preserved, const TSet<FModularTestUnresolvedPluginRef>& MountedRefSet, bool bResetCheckDefaults = false);

	MODULARTESTRUNNERUI_API bool IsAutomationDispatchBusyForUI();

	using FTestItemPtr = TSharedPtr<FTestItemBase>;

	MODULARTESTRUNNERUI_API TArray<FString> ParseBracketTags(const FString& TagString);

	MODULARTESTRUNNERUI_API TArray<FString> CollectDistinctTags(const TArray<FTestItemPtr>& Roots);

	struct FFilteredItemsBuilder
	{
		MODULARTESTRUNNERUI_API FFilteredItemsBuilder(const TSharedPtr<TFilterCollection<FTestItemPtr>>& CustomFilters, const TSharedPtr<TTextFilter<FTestItemPtr>>& TextFilter, const TSharedPtr<TTextFilter<FTestItemPtr>>& TagsTextFilter = nullptr);

		const TSharedPtr<TFilterCollection<FTestItemPtr>> CustomFilters;
		const TSharedPtr<TTextFilter<FTestItemPtr>> TextFilter;
		const TSharedPtr<TTextFilter<FTestItemPtr>> TagsTextFilter;
		TMap<FTestItemPtr, bool> FilteredItems;

		// A plugin whose name matches the text filter keeps its tests visible too, so bAncestorMatchedText waives their own text match.
		MODULARTESTRUNNERUI_API bool DoesItemPassesFilter(const FTestItemPtr& Item, bool bAncestorMatchedText = false) const;
		MODULARTESTRUNNERUI_API void Build(const TArray<FTestItemPtr>& Items, bool bAncestorMatchedText = false);
	};

	// True when the subtree rooted at Item contains at least one run-by-default test; false for an empty,
	// invalid, or all-opted-out subtree. A childless plugin or suite is not itself a test and never counts.
	MODULARTESTRUNNERUI_API bool HasRunByDefaultDescendant(const FTestItemPtr& Item);

	MODULARTESTRUNNERUI_API void ApplyCheckCascade(const FTestItemPtr& Item, bool bChecked, bool bIsCascade, bool bRespectFilters, const TFunction<bool(const FTestItemPtr&)>& PassesFilter);

	MODULARTESTRUNNERUI_API FTestItemPtr FindItemByPathKey(const TArray<FTestItemPtr>& Items, const FName PathKey);

	MODULARTESTRUNNERUI_API bool HasRunnableContent(const FTestItemPtr& Item);

	// Item-intrinsic reason a row cannot run or is excluded from default runs; empty when nothing is wrong or the status suffix already names it.
	MODULARTESTRUNNERUI_API FText GetItemAvailabilityToolTip(const FTestItemPtr& Item);

	// Unset when no item is checkable, so the all-items checkbox has no state to reflect.
	MODULARTESTRUNNERUI_API TOptional<ECheckBoxState> ComputeAllItemsCheckState(const TArray<TSharedPtr<FTestItemBase>>& RootItems, const TFunction<bool(const TSharedPtr<FTestItemBase>&)>& PassesFilter = {});

	MODULARTESTRUNNERUI_API TSet<FName> CaptureCheckedTestKeys(const TArray<TSharedPtr<FTestItemBase>>& RootItems);

	// Keys the rebuilt tree no longer carries drop, so a selection cannot outlive the rows it named.
	MODULARTESTRUNNERUI_API void ApplyCheckedTestKeys(const TArray<TSharedPtr<FTestItemBase>>& RootItems, const TSet<FName>& CheckedKeys);

	MODULARTESTRUNNERUI_API FText GetPluginStatusSuffix(const FTestItemPtr& Item);

	MODULARTESTRUNNERUI_API FString FormatPhaseEventBody(const FModularTestPhaseEvent& Event);

	// Unset when no displayable time fraction exists: the phase has no bounded budget, or no start stamp to measure from.
	MODULARTESTRUNNERUI_API TOptional<float> ComputeBudgetFraction(double PhaseStartSeconds, double PhaseBudgetSeconds, double NowSeconds);

	MODULARTESTRUNNERUI_API bool IsOverBudget(double PhaseStartSeconds, double PhaseBudgetSeconds, double NowSeconds);

	// Unset when the run counts no tests, so no completion fraction exists to report.
	MODULARTESTRUNNERUI_API TOptional<float> ComputeRunFraction(int32 CompletedTests, int32 TotalTests);

	// True when a phase-budget fraction is meaningful for this status, false when only the completed-test count is.
	MODULARTESTRUNNERUI_API bool IsPhaseBudgetBarMode(const FModularTestLiveStatus& Status, double NowSeconds);

	MODULARTESTRUNNERUI_API FString BuildLiveStatusHeadline(const FModularTestLiveStatus& Status, double NowSeconds, bool bCancelRequested);

	// Rows key on the tree's slash-joined path, while the live status carries the executor's registered dot path.
	// Composed raw, never space-normalized: the executor keys dispatch on this exact string and echoes it into the live status, so a normalized copy would match no row.
	// The tree's broadcast keys are a separate, normalized space used only for log routing.
	MODULARTESTRUNNERUI_API FString MakeRegisteredTestPath(const FTestItemPtr& Item);

	MODULARTESTRUNNERUI_API bool IsLiveTestRow(const FModularTestLiveStatus& Status, const FString& ItemRegisteredPath);

	MODULARTESTRUNNERUI_API bool IsLiveSuiteRow(const FModularTestLiveStatus& Status, const FString& SuiteDisplayName);

	// True only for a stamped phase: any suite phase, or a test phase past the display threshold.
	MODULARTESTRUNNERUI_API bool ShouldShowPhaseElapsed(const FString& PhaseDisplayName, double PhaseStartSeconds, double NowSeconds);

	// Empty when ShouldShowPhaseElapsed rejects the phase, or when there is no start stamp to measure from.
	MODULARTESTRUNNERUI_API FString FormatLiveRowElapsed(const FString& PhaseDisplayName, double PhaseStartSeconds, double NowSeconds);
}

#endif // WITH_MODULAR_TEST_RUNNER
