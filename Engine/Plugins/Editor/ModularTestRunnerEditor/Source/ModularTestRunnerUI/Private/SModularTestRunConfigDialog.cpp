// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SModularTestRunConfigDialog.h"

#if WITH_MODULAR_TEST_RUNNER

#include "InputCoreTypes.h"
#include "ModularTestRunnerUICore.h"
#include "ModularTestViewModel.h"
#include "MTFTimeoutTypes.h"
#include "TestItems.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SSegmentedControl.h"
#include "Widgets/Input/SSpinBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SExpandableArea.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/SHeaderRow.h"
#include "Widgets/Views/SListView.h"
#include "Widgets/Views/STableRow.h"

#define LOCTEXT_NAMESPACE "ModularTestRunConfigDialog"

namespace ModularTestRunConfigDialog::Private
{
	static const FName SuiteColumnId("Suite");
	static const FName TestsColumnId("Tests");
	static const FName NoteColumnId("Note");
}

void SModularTestRunConfigDialog::Construct(const FArguments& InArgs)
{
	SuiteRowsSortColumn = ModularTestRunConfigDialog::Private::TestsColumnId;

	ViewModel = InArgs._ViewModel;
	OnRunRequested = InArgs._OnRunRequested;
	OnCancelRequested = InArgs._OnCancelRequested;

	check(ViewModel.IsValid());

	// A docked tab lives beside the tree it describes, so the breakdown polls rather than freezing at open.
	RegisterActiveTimer(0.25f, FWidgetActiveTimerDelegate::CreateSP(this, &SModularTestRunConfigDialog::RefreshSuiteRowsTick));

	// The breakdown fills whatever height the tab has and scrolls internally; everything else is pinned so Run and Cancel never leave the screen.
	ChildSlot
	.Padding(8.f)
	[
		SNew(SVerticalBox)

		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.f, 0.f, 0.f, 8.f)
		[
			SNew(STextBlock)
			.Text(this, &SModularTestRunConfigDialog::GetCheckedTestsSummary)
			.ToolTipText(this, &SModularTestRunConfigDialog::GetCheckedTestsSummaryToolTip)
		]

		+ SVerticalBox::Slot()
		.FillHeight(1.f)
		.Padding(0.f, 0.f, 0.f, 8.f)
		[
			BuildSuiteBreakdown()
		]

		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.f, 0.f, 0.f, 4.f)
		[
			BuildBackendControl()
		]

		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.f, 4.f, 0.f, 8.f)
		[
			SNew(SExpandableArea)
			// A hydrated knob is invisible behind a collapsed header, so any non-default option opens the section that owns it.
			.InitiallyCollapsed(ViewModel->GetRunCount() == ModularTestRunnerUICore::MinRunCount && ViewModel->AreAdvancedRunOptionsDefault())
			.HeaderContent()
			[
				BuildAdvancedHeader()
			]
			.BodyContent()
			[
				BuildAdvancedControls()
			]
		]

		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SNew(SHorizontalBox)

			+ SHorizontalBox::Slot()
			.FillWidth(1.f)
			[
				SNew(SSpacer)
			]

			+ SHorizontalBox::Slot()
			.AutoWidth()
			.Padding(0.f, 0.f, 4.f, 0.f)
			[
				SNew(SButton)
				.Text(this, &SModularTestRunConfigDialog::GetRunButtonText)
				.ToolTipText(this, &SModularTestRunConfigDialog::GetRunButtonToolTip)
				.IsEnabled(this, &SModularTestRunConfigDialog::IsRunEnabled)
				.OnClicked(this, &SModularTestRunConfigDialog::OnClickRun)
			]

			+ SHorizontalBox::Slot()
			.AutoWidth()
			[
				SNew(SButton)
				.Text(LOCTEXT("CancelButton", "Cancel"))
				.ToolTipText(LOCTEXT("CancelButtonTooltip", "Close without starting a run"))
				.OnClicked(this, &SModularTestRunConfigDialog::OnClickCancel)
			]
		]
	];
}

TSharedRef<SWidget> SModularTestRunConfigDialog::BuildBackendControl()
{
	return SNew(SHorizontalBox)

	+ SHorizontalBox::Slot()
	.AutoWidth()
	.VAlign(VAlign_Center)
	.Padding(0.f, 0.f, 8.f, 0.f)
	[
		SNew(STextBlock)
		.Text(LOCTEXT("BackendLabel", "Backend:"))
	]

	+ SHorizontalBox::Slot()
	.AutoWidth()
	.VAlign(VAlign_Center)
	[
		SNew(SSegmentedControl<EMTFBackend>)
		.ToolTipText(this, &SModularTestRunConfigDialog::GetBackendControlToolTip)
		.IsEnabled(this, &SModularTestRunConfigDialog::IsBackendControlEnabled)
		.Value(this, &SModularTestRunConfigDialog::GetBackend)
		.OnValueChanged(this, &SModularTestRunConfigDialog::OnBackendChanged)

		+ SSegmentedControl<EMTFBackend>::Slot(EMTFBackend::InProcess)
		.Text(LOCTEXT("BackendInProcess", "InProcess"))

		+ SSegmentedControl<EMTFBackend>::Slot(EMTFBackend::MultiProcess)
		.Text(LOCTEXT("BackendMultiProcess", "MultiProcess"))
	];
}

TSharedRef<SWidget> SModularTestRunConfigDialog::BuildRunCountControl()
{
	return SNew(SHorizontalBox)

	+ SHorizontalBox::Slot()
	.AutoWidth()
	.VAlign(VAlign_Center)
	.Padding(0.f, 0.f, 8.f, 0.f)
	[
		SNew(STextBlock)
		.Text(LOCTEXT("RunCountLabel", "Run count:"))
	]

	+ SHorizontalBox::Slot()
	.AutoWidth()
	.VAlign(VAlign_Center)
	[
		SNew(SBox)
		.WidthOverride(80.f)
		[
			SNew(SSpinBox<int32>)
			.ToolTipText(this, &SModularTestRunConfigDialog::GetAdvancedControlToolTip, LOCTEXT("RunCountTooltip", "Repeat the checked tests this many times in one run. Passes execute back to back in the same process; counts and timers accumulate and one summary is reported at the end."))
			.MinValue(ModularTestRunnerUICore::MinRunCount)
			.MinSliderValue(ModularTestRunnerUICore::MinRunCount)
			.MaxValue(ModularTestRunnerUICore::MaxRunCount)
			.MaxSliderValue(ModularTestRunnerUICore::MaxRunCount)
			.IsEnabled(this, &SModularTestRunConfigDialog::IsAdvancedControlEnabled)
			.Value(this, &SModularTestRunConfigDialog::GetRunCount)
			.OnValueChanged(this, &SModularTestRunConfigDialog::OnRunCountChanged)
			.OnValueCommitted(this, &SModularTestRunConfigDialog::OnRunCountCommitted)
		]
	];
}

// The reset affordance lives on the header so it stays reachable while the section is collapsed.
TSharedRef<SWidget> SModularTestRunConfigDialog::BuildAdvancedHeader()
{
	return SNew(SHorizontalBox)

	+ SHorizontalBox::Slot()
	.FillWidth(1.f)
	.VAlign(VAlign_Center)
	[
		SNew(STextBlock)
		.Text(LOCTEXT("AdvancedHeader", "Advanced"))
	]

	+ SHorizontalBox::Slot()
	.AutoWidth()
	.VAlign(VAlign_Center)
	.Padding(8.f, 0.f, 4.f, 0.f)
	[
		SNew(SButton)
		.Text(LOCTEXT("ResetAdvancedButton", "Reset all"))
		.ToolTipText(LOCTEXT("ResetAdvancedTooltip", "Restore the run configuration to defaults: InProcess backend, one pass, every override cleared."))
		.IsEnabled(this, &SModularTestRunConfigDialog::IsResetAdvancedEnabled)
		.OnClicked(this, &SModularTestRunConfigDialog::OnClickResetAdvanced)
	];
}

TSharedRef<SWidget> SModularTestRunConfigDialog::BuildAdvancedControls()
{
	return SNew(SVerticalBox)

	+ SVerticalBox::Slot()
	.AutoHeight()
	.Padding(0.f, 2.f)
	[
		BuildRunCountControl()
	]

	+ SVerticalBox::Slot()
	.AutoHeight()
	.Padding(0.f, 2.f)
	[
		SNew(SCheckBox)
		.ToolTipText(this, &SModularTestRunConfigDialog::GetAdvancedControlToolTip, LOCTEXT("TestDependenciesTooltip", "Order the run so each checked plugin's dependency plugins go first, and skip a dependent whose dependency failed. Only checked tests run."))
		.IsEnabled(this, &SModularTestRunConfigDialog::IsAdvancedControlEnabled)
		.IsChecked(this, &SModularTestRunConfigDialog::GetTestDependenciesCheckState)
		.OnCheckStateChanged(this, &SModularTestRunConfigDialog::OnTestDependenciesChanged)
		[
			SNew(STextBlock)
			.Text(LOCTEXT("TestDependenciesLabel", "Run dependencies first"))
		]
	]

	+ SVerticalBox::Slot()
	.AutoHeight()
	.Padding(0.f, 2.f)
	[
		SNew(SCheckBox)
		.ToolTipText(this, &SModularTestRunConfigDialog::GetAdvancedControlToolTip, LOCTEXT("SuspendTimeoutsTooltip", "Disable every test timeout. Applies to workers spawned for this run; a changed timeout setup respawns retained workers."))
		.IsEnabled(this, &SModularTestRunConfigDialog::IsAdvancedControlEnabled)
		.IsChecked(this, &SModularTestRunConfigDialog::GetSuspendTimeoutsCheckState)
		.OnCheckStateChanged(this, &SModularTestRunConfigDialog::OnSuspendTimeoutsChanged)
		[
			SNew(STextBlock)
			.Text(LOCTEXT("SuspendTimeoutsLabel", "Suspend timeouts"))
		]
	]

	+ SVerticalBox::Slot()
	.AutoHeight()
	.Padding(0.f, 2.f)
	[
		BuildTimeoutScaleControl()
	]

	+ SVerticalBox::Slot()
	.AutoHeight()
	.Padding(0.f, 2.f)
	[
		BuildRecycleEnvControl()
	];
}

TSharedRef<SWidget> SModularTestRunConfigDialog::BuildTimeoutScaleControl()
{
	return SNew(SHorizontalBox)

	+ SHorizontalBox::Slot()
	.AutoWidth()
	.VAlign(VAlign_Center)
	[
		SNew(SCheckBox)
		.ToolTipText(this, &SModularTestRunConfigDialog::GetAdvancedControlToolTip, LOCTEXT("TimeoutScaleEnableTooltip", "Override the timeout scale. Unchecked keeps the cmdline/settings value; a changed scale respawns retained workers."))
		.IsEnabled(this, &SModularTestRunConfigDialog::IsAdvancedControlEnabled)
		.IsChecked(this, &SModularTestRunConfigDialog::GetTimeoutScaleEnabledCheckState)
		.OnCheckStateChanged(this, &SModularTestRunConfigDialog::OnTimeoutScaleEnabledChanged)
		[
			SNew(STextBlock)
			.Text(LOCTEXT("TimeoutScaleLabel", "Timeout scale"))
		]
	]

	+ SHorizontalBox::Slot()
	.AutoWidth()
	.VAlign(VAlign_Center)
	.Padding(8.f, 0.f, 0.f, 0.f)
	[
		SNew(SBox)
		.WidthOverride(80.f)
		[
			SNew(SSpinBox<double>)
			.ToolTipText(this, &SModularTestRunConfigDialog::GetAdvancedControlToolTip, LOCTEXT("TimeoutScaleValueTooltip", "Multiplier applied to every test timeout. Disabled while the override checkbox is off."))
			.MinValue(ModularTestRunnerUICore::MinTimeoutScale)
			.MinSliderValue(ModularTestRunnerUICore::MinTimeoutScale)
			.MaxValue(ModularTestRunnerUICore::MaxTimeoutScale)
			.MaxSliderValue(ModularTestRunnerUICore::MaxTimeoutScale)
			.Delta(0.1)
			.IsEnabled(this, &SModularTestRunConfigDialog::IsTimeoutScaleValueEnabled)
			.Value(this, &SModularTestRunConfigDialog::GetTimeoutScaleValue)
			.OnValueChanged(this, &SModularTestRunConfigDialog::OnTimeoutScaleChanged)
			.OnValueCommitted(this, &SModularTestRunConfigDialog::OnTimeoutScaleCommitted)
		]
	];
}

TSharedRef<SWidget> SModularTestRunConfigDialog::BuildRecycleEnvControl()
{
	return SNew(SHorizontalBox)

	+ SHorizontalBox::Slot()
	.AutoWidth()
	.VAlign(VAlign_Center)
	.Padding(0.f, 0.f, 8.f, 0.f)
	[
		SNew(STextBlock)
		.Text(LOCTEXT("RecycleEnvLabel", "Recycle env between tests:"))
	]

	+ SHorizontalBox::Slot()
	.AutoWidth()
	.VAlign(VAlign_Center)
	[
		SNew(SSegmentedControl<EMTFEnvRecycleChoice>)
		.ToolTipText(this, &SModularTestRunConfigDialog::GetAdvancedControlToolTip, LOCTEXT("RecycleEnvTooltip", "Force env recycle on or off for every suite. A failed recycled suite setup skips that suite's remaining tests."))
		.IsEnabled(this, &SModularTestRunConfigDialog::IsAdvancedControlEnabled)
		.Value(this, &SModularTestRunConfigDialog::GetRecycleEnvChoice)
		.OnValueChanged(this, &SModularTestRunConfigDialog::OnRecycleEnvChanged)

		+ SSegmentedControl<EMTFEnvRecycleChoice>::Slot(EMTFEnvRecycleChoice::SuiteDefault)
		.Text(LOCTEXT("RecycleEnvSuiteDefault", "Suite default"))

		+ SSegmentedControl<EMTFEnvRecycleChoice>::Slot(EMTFEnvRecycleChoice::ForceOn)
		.Text(LOCTEXT("RecycleEnvForceOn", "On"))

		+ SSegmentedControl<EMTFEnvRecycleChoice>::Slot(EMTFEnvRecycleChoice::ForceOff)
		.Text(LOCTEXT("RecycleEnvForceOff", "Off"))
	];
}

ModularTestRunnerUICore::FRunConfigCounts SModularTestRunConfigDialog::ComputeRunConfigCounts(TArray<ModularTestRunnerUICore::FRunConfigSuiteRow>* OutSuiteRows) const
{
	return ViewModel->ComputeRunConfigCounts(OutSuiteRows);
}

namespace ModularTestRunConfigDialog::Private
{
	// Row data is re-minted on every refresh, so the cells bake their text at generation instead of binding attributes.
	class SSuiteBreakdownRow : public SMultiColumnTableRow<TSharedPtr<ModularTestRunnerUICore::FRunConfigSuiteRow>>
	{
	public:
		SLATE_BEGIN_ARGS(SSuiteBreakdownRow) {}
			SLATE_ARGUMENT(TSharedPtr<ModularTestRunnerUICore::FRunConfigSuiteRow>, SuiteRow)
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs, const TSharedRef<STableViewBase>& OwnerTable)
		{
			SuiteRow = InArgs._SuiteRow;

			SMultiColumnTableRow<TSharedPtr<ModularTestRunnerUICore::FRunConfigSuiteRow>>::Construct(FSuperRowType::FArguments().Padding(FMargin(0.f, 1.f, 0.f, 1.f)), OwnerTable);
		}

		virtual TSharedRef<SWidget> GenerateWidgetForColumn(const FName& ColumnName) override
		{
			const FSlateColor CellColor = SuiteRow->bWillSkip ? FSlateColor::UseSubduedForeground() : FSlateColor::UseForeground();

			if (ColumnName == TestsColumnId)
			{
				return SNew(SBox)
					.HAlign(HAlign_Right)
					.VAlign(VAlign_Center)
					.Padding(0.f, 0.f, 8.f, 0.f)
					[
						SNew(STextBlock)
						.Text(FText::AsNumber(SuiteRow->CheckedTests))
						.ColorAndOpacity(CellColor)
					];
			}

			if (ColumnName == NoteColumnId)
			{
				FText NoteText;
				if (SuiteRow->bWillSkip && SuiteRow->RequiredBackend.IsSet())
				{
					NoteText = FText::FormatOrdered(NSLOCTEXT("ModularTestRunConfigDialog", "SuiteBreakdownSkipNote", "requires {0}, will skip"), FText::FromString(LexToString(SuiteRow->RequiredBackend.GetValue())));
				}

				return SNew(STextBlock)
					.Text(NoteText)
					.ColorAndOpacity(CellColor);
			}

			return SNew(STextBlock)
				.Text(FText::FromString(SuiteRow->SuiteDisplayName))
				.ColorAndOpacity(CellColor);
		}

	private:
		TSharedPtr<ModularTestRunnerUICore::FRunConfigSuiteRow> SuiteRow;
	};
}

TSharedRef<SWidget> SModularTestRunConfigDialog::BuildSuiteBreakdown()
{
	RefreshSuiteRows();

	return SAssignNew(SuiteRowsListView, SListView<TSharedPtr<ModularTestRunnerUICore::FRunConfigSuiteRow>>)
		.ListItemsSource(&SuiteRows)
		.SelectionMode(ESelectionMode::None)
		.HeaderRow
		(
			SNew(SHeaderRow)

			+ SHeaderRow::Column(ModularTestRunConfigDialog::Private::SuiteColumnId)
			.DefaultLabel(LOCTEXT("SuiteBreakdownSuiteColumn", "Suite"))
			.FillWidth(1.f)
			.SortMode(this, &SModularTestRunConfigDialog::GetSuiteRowsSortMode, ModularTestRunConfigDialog::Private::SuiteColumnId)
			.OnSort(this, &SModularTestRunConfigDialog::OnSuiteRowsSortChanged)

			+ SHeaderRow::Column(ModularTestRunConfigDialog::Private::TestsColumnId)
			.DefaultLabel(LOCTEXT("SuiteBreakdownTestsColumn", "Tests"))
			.FixedWidth(64.f)
			.HAlignHeader(HAlign_Right)
			.SortMode(this, &SModularTestRunConfigDialog::GetSuiteRowsSortMode, ModularTestRunConfigDialog::Private::TestsColumnId)
			.OnSort(this, &SModularTestRunConfigDialog::OnSuiteRowsSortChanged)

			+ SHeaderRow::Column(ModularTestRunConfigDialog::Private::NoteColumnId)
			.DefaultLabel(FText::GetEmpty())
			.FillWidth(0.7f)
		)
		.OnGenerateRow_Lambda([](TSharedPtr<ModularTestRunnerUICore::FRunConfigSuiteRow> SuiteRow, const TSharedRef<STableViewBase>& OwnerTable)
		{
			return SNew(ModularTestRunConfigDialog::Private::SSuiteBreakdownRow, OwnerTable).SuiteRow(SuiteRow);
		});
}

// The tree beside a docked tab keeps changing the selection, so the rows follow the fold instead of freezing at open.
void SModularTestRunConfigDialog::RefreshSuiteRows()
{
	TArray<ModularTestRunnerUICore::FRunConfigSuiteRow> FreshRows;
	ComputeRunConfigCounts(&FreshRows);

	SuiteRows.Reset(FreshRows.Num());
	for (ModularTestRunnerUICore::FRunConfigSuiteRow& FreshRow : FreshRows)
	{
		SuiteRows.Add(MakeShared<ModularTestRunnerUICore::FRunConfigSuiteRow>(MoveTemp(FreshRow)));
	}

	SortSuiteRows();

	if (SuiteRowsListView.IsValid())
	{
		SuiteRowsListView->RequestListRefresh();
	}
}

// Skipping suites always sort ahead: they are the rows the user can act on before dispatch.
void SModularTestRunConfigDialog::SortSuiteRows()
{
	const FName SortColumn = SuiteRowsSortColumn;
	const bool bAscending = SuiteRowsSortMode == EColumnSortMode::Ascending;

	SuiteRows.StableSort([SortColumn, bAscending](const TSharedPtr<ModularTestRunnerUICore::FRunConfigSuiteRow>& Left, const TSharedPtr<ModularTestRunnerUICore::FRunConfigSuiteRow>& Right)
	{
		if (Left->bWillSkip != Right->bWillSkip)
		{
			return Left->bWillSkip;
		}

		if (SortColumn == ModularTestRunConfigDialog::Private::SuiteColumnId)
		{
			const int32 NameOrder = Left->SuiteDisplayName.Compare(Right->SuiteDisplayName, ESearchCase::IgnoreCase);

			return bAscending ? NameOrder < 0 : NameOrder > 0;
		}

		if (SortColumn == ModularTestRunConfigDialog::Private::TestsColumnId)
		{
			return bAscending ? Left->CheckedTests < Right->CheckedTests : Left->CheckedTests > Right->CheckedTests;
		}

		return false;
	});
}

void SModularTestRunConfigDialog::OnSuiteRowsSortChanged(EColumnSortPriority::Type SortPriority, const FName& ColumnId, EColumnSortMode::Type NewSortMode)
{
	SuiteRowsSortColumn = ColumnId;
	SuiteRowsSortMode = NewSortMode;

	RefreshSuiteRows();
}

EColumnSortMode::Type SModularTestRunConfigDialog::GetSuiteRowsSortMode(FName ColumnId) const
{
	return SuiteRowsSortColumn == ColumnId ? SuiteRowsSortMode : EColumnSortMode::None;
}

EActiveTimerReturnType SModularTestRunConfigDialog::RefreshSuiteRowsTick(double InCurrentTime, float InDeltaTime)
{
	// Re-minting rows on a quiet tick defeats the list view's item-keyed widget reuse, so an unmoved dirty serial skips the rebuild outright.
	const uint64 DirtySerial = ViewModel->GetRunConfigCountsDirtySerial();
	if (DirtySerial == LastRefreshedDirtySerial)
	{
		return EActiveTimerReturnType::Continue;
	}

	LastRefreshedDirtySerial = DirtySerial;

	RefreshSuiteRows();

	return EActiveTimerReturnType::Continue;
}

FText SModularTestRunConfigDialog::GetCheckedTestsSummary() const
{
	const ModularTestRunnerUICore::FRunConfigCounts Counts = ComputeRunConfigCounts();

	TArray<FText> Clauses;

	if (Counts.SkippedTests > 0)
	{
		Clauses.Add(FText::FormatOrdered(LOCTEXT("CheckedTestsSummaryWithSkips", "{0} {0}|plural(one=test,other=tests) checked - {1} will run - {2} {2}|plural(one=suite,other=suites) ({3} {3}|plural(one=test,other=tests)) will skip"), Counts.Checked, Counts.WillRun, Counts.SkippedSuites, Counts.SkippedTests));
	}
	else
	{
		Clauses.Add(FText::FormatOrdered(LOCTEXT("CheckedTestsSummary", "{0} {0}|plural(one=test,other=tests) checked"), Counts.Checked));
	}

	// Every non-default knob earns a clause on the always-visible line; the controls that set them can be collapsed out of sight.
	if (ViewModel->GetRunCount() != ModularTestRunnerUICore::MinRunCount)
	{
		Clauses.Add(FText::FormatOrdered(LOCTEXT("CheckedTestsSummaryWithPasses", "{0} {0}|plural(one=pass,other=passes)"), ViewModel->GetRunCount()));
	}

	if (ViewModel->GetTestDependencies())
	{
		Clauses.Add(LOCTEXT("CheckedTestsSummaryWithDeps", "dependencies first"));
	}

	if (ViewModel->GetSuspendTimeouts())
	{
		Clauses.Add(LOCTEXT("CheckedTestsSummaryNoTimeouts", "timeouts suspended"));
	}
	else if (ViewModel->GetTimeoutScaleOverride().IsSet())
	{
		Clauses.Add(FText::FormatOrdered(LOCTEXT("CheckedTestsSummaryTimeoutScale", "timeout scale {0}"), FText::AsNumber(ViewModel->GetTimeoutScaleOverride().GetValue())));
	}

	if (ViewModel->GetRecycleEnvOverride().IsSet())
	{
		Clauses.Add(ViewModel->GetRecycleEnvOverride().GetValue() ? LOCTEXT("CheckedTestsSummaryRecycleOn", "env recycle forced on") : LOCTEXT("CheckedTestsSummaryRecycleOff", "env recycle forced off"));
	}

	return FText::Join(LOCTEXT("CheckedTestsSummaryClauseSeparator", ", "), Clauses);
}

FText SModularTestRunConfigDialog::GetCheckedTestsSummaryToolTip() const
{
	constexpr int32 MaxNamedSkippedSuites = 5;

	TArray<ModularTestRunnerUICore::FRunConfigSuiteRow> FreshRows;
	const ModularTestRunnerUICore::FRunConfigCounts Counts = ComputeRunConfigCounts(&FreshRows);

	if (Counts.SkippedSuites == 0)
	{
		return FText::GetEmpty();
	}

	TArray<FText> SkippedSuiteLines;
	for (const ModularTestRunnerUICore::FRunConfigSuiteRow& SuiteRow : FreshRows)
	{
		if (!SuiteRow.bWillSkip || !SuiteRow.RequiredBackend.IsSet())
		{
			continue;
		}

		if (SkippedSuiteLines.Num() == MaxNamedSkippedSuites)
		{
			SkippedSuiteLines.Add(FText::FormatOrdered(LOCTEXT("SkippedSuitesOverflow", "and {0} more"), Counts.SkippedSuites - SkippedSuiteLines.Num()));
			break;
		}

		SkippedSuiteLines.Add(FText::FormatOrdered(LOCTEXT("SkippedSuiteLine", "{0} requires {1}"), FText::FromString(SuiteRow.SuiteDisplayName), FText::FromString(LexToString(SuiteRow.RequiredBackend.GetValue()))));
	}

	return FText::Join(FText::FromString(TEXT("\n")), SkippedSuiteLines);
}

EMTFBackend SModularTestRunConfigDialog::GetBackend() const
{
	return ViewModel->GetBackend();
}

void SModularTestRunConfigDialog::OnBackendChanged(EMTFBackend NewBackend)
{
	// The flip rebuilds and re-checks the run-by-default set, so the selection is handed over rather than reapplied here: the rebuild can land async.
	ViewModel->SetPendingCheckedTestKeys(ModularTestRunnerUICore::CaptureCheckedTestKeys(ViewModel->GetRootItems()));

	ViewModel->SetBackend(NewBackend);
}

int32 SModularTestRunConfigDialog::GetRunCount() const
{
	return ViewModel->GetRunCount();
}

void SModularTestRunConfigDialog::OnRunCountChanged(int32 NewRunCount)
{
	ViewModel->SetRunCount(NewRunCount);
}

// Committing rather than every drag step is what keeps a slider sweep from writing the config once per pixel.
void SModularTestRunConfigDialog::OnRunCountCommitted(int32 NewRunCount, ETextCommit::Type)
{
	ViewModel->SetRunCount(NewRunCount);
	ViewModel->PersistRunCount();
}

ECheckBoxState SModularTestRunConfigDialog::GetTestDependenciesCheckState() const
{
	return ViewModel->GetTestDependencies() ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
}

void SModularTestRunConfigDialog::OnTestDependenciesChanged(ECheckBoxState NewState)
{
	ViewModel->SetTestDependencies(NewState == ECheckBoxState::Checked);
	ViewModel->PersistAdvancedRunOptions();
}

ECheckBoxState SModularTestRunConfigDialog::GetSuspendTimeoutsCheckState() const
{
	return ViewModel->GetSuspendTimeouts() ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
}

void SModularTestRunConfigDialog::OnSuspendTimeoutsChanged(ECheckBoxState NewState)
{
	ViewModel->SetSuspendTimeouts(NewState == ECheckBoxState::Checked);
	ViewModel->PersistAdvancedRunOptions();
}

ECheckBoxState SModularTestRunConfigDialog::GetTimeoutScaleEnabledCheckState() const
{
	return ViewModel->GetTimeoutScaleOverride().IsSet() ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
}

void SModularTestRunConfigDialog::OnTimeoutScaleEnabledChanged(ECheckBoxState NewState)
{
	// Enabling arms the override at the spinbox's displayed value, so what the user sees is what dispatch reads.
	// Clamped by hand: an unset display shows the raw effective scale, and the spinbox bounds never touch a value delivered through the bound attribute.
	ViewModel->SetTimeoutScaleOverride(NewState == ECheckBoxState::Checked ? TOptional<double>(FMath::Clamp(GetTimeoutScaleValue(), ModularTestRunnerUICore::MinTimeoutScale, ModularTestRunnerUICore::MaxTimeoutScale)) : TOptional<double>());
	ViewModel->PersistAdvancedRunOptions();
}

double SModularTestRunConfigDialog::GetTimeoutScaleValue() const
{
	// Unset shows the value the run would actually use, so enabling the override starts from reality.
	return ViewModel->GetTimeoutScaleOverride().Get(UE::MTF::GetEffectiveTimeoutScale());
}

// A bound Value attribute never self-assigns, so the drag has to write through for the readout to track the slider.
void SModularTestRunConfigDialog::OnTimeoutScaleChanged(double NewScale)
{
	if (!ViewModel->GetTimeoutScaleOverride().IsSet())
	{
		return;
	}

	ViewModel->SetTimeoutScaleOverride(NewScale);
}

// Committing rather than every drag step is what keeps a slider sweep from writing the config once per pixel.
void SModularTestRunConfigDialog::OnTimeoutScaleCommitted(double NewScale, ETextCommit::Type)
{
	if (!ViewModel->GetTimeoutScaleOverride().IsSet())
	{
		return;
	}

	ViewModel->SetTimeoutScaleOverride(NewScale);
	ViewModel->PersistAdvancedRunOptions();
}

EMTFEnvRecycleChoice SModularTestRunConfigDialog::GetRecycleEnvChoice() const
{
	const TOptional<bool> Override = ViewModel->GetRecycleEnvOverride();

	if (!Override.IsSet())
	{
		return EMTFEnvRecycleChoice::SuiteDefault;
	}

	return Override.GetValue() ? EMTFEnvRecycleChoice::ForceOn : EMTFEnvRecycleChoice::ForceOff;
}

void SModularTestRunConfigDialog::OnRecycleEnvChanged(EMTFEnvRecycleChoice NewChoice)
{
	switch (NewChoice)
	{
	case EMTFEnvRecycleChoice::ForceOn:
		ViewModel->SetRecycleEnvOverride(true);
		break;
	case EMTFEnvRecycleChoice::ForceOff:
		ViewModel->SetRecycleEnvOverride(false);
		break;
	default:
		ViewModel->SetRecycleEnvOverride(TOptional<bool>());
		break;
	}

	ViewModel->PersistAdvancedRunOptions();
}

bool SModularTestRunConfigDialog::IsResetAdvancedEnabled() const
{
	const bool bAnyNonDefault = !ViewModel->AreAdvancedRunOptionsDefault() || ViewModel->GetRunCount() != ModularTestRunnerUICore::MinRunCount || ViewModel->GetBackend() != EMTFBackend::InProcess;

	return bAnyNonDefault && IsAdvancedControlEnabled();
}

FReply SModularTestRunConfigDialog::OnClickResetAdvanced()
{
	// The backend flip routes through the same handler as the segmented control so the checked selection survives the rebuild.
	if (ViewModel->GetBackend() != EMTFBackend::InProcess)
	{
		OnBackendChanged(EMTFBackend::InProcess);
	}

	ViewModel->SetRunCount(ModularTestRunnerUICore::MinRunCount);
	ViewModel->PersistRunCount();

	ViewModel->ResetAdvancedRunOptions();
	ViewModel->PersistAdvancedRunOptions();

	return FReply::Handled();
}

bool SModularTestRunConfigDialog::IsAdvancedControlEnabled() const
{
	return !GetTransientConfigDisabledReason().IsSet();
}

bool SModularTestRunConfigDialog::IsTimeoutScaleValueEnabled() const
{
	return IsAdvancedControlEnabled() && ViewModel->GetTimeoutScaleOverride().IsSet();
}

// The payload is by value: Slate's named-arg payload binding cannot deduce through a reference parameter.
FText SModularTestRunConfigDialog::GetAdvancedControlToolTip(FText EnabledToolTip) const
{
	return GetTransientConfigDisabledReason().Get(EnabledToolTip);
}

TOptional<FText> SModularTestRunConfigDialog::GetTransientConfigDisabledReason() const
{
	if (ViewModel->IsRunning())
	{
		return LOCTEXT("ControlDisabledRunning", "A run is in flight.");
	}

	if (ViewModel->IsMountInFlight())
	{
		return LOCTEXT("ControlDisabledMounting", "A mount is refreshing the test list.");
	}

	if (ViewModel->IsDispatchBusy())
	{
		return LOCTEXT("ControlDisabledDispatch", "A test dispatch is in progress.");
	}

	return TOptional<FText>();
}

TOptional<FText> SModularTestRunConfigDialog::GetBackendControlDisabledReason() const
{
	// The transient reasons clear on their own and leave this control greyed anyway, so the one that waits on the user is named first.
	const ModularTestRunnerUICore::FRunConfigCounts Counts = ComputeRunConfigCounts();
	if (Counts.Checked > 0 && !Counts.bAnyBackendConcept)
	{
		return LOCTEXT("BackendDisabledNoConcept", "No checked test declares a backend.");
	}

	return GetTransientConfigDisabledReason();
}

bool SModularTestRunConfigDialog::IsBackendControlEnabled() const
{
	return !GetBackendControlDisabledReason().IsSet();
}

FText SModularTestRunConfigDialog::GetBackendControlToolTip() const
{
	return GetBackendControlDisabledReason().Get(LOCTEXT("BackendToggleTooltip", "InProcess runs tests inside this editor. MultiProcess spawns worker editor processes; the first MultiProcess run is slower because the worker pool is not prewarmed."));
}

bool SModularTestRunConfigDialog::IsRunEnabled() const
{
	// Dispatch carries the whole checked set, so a selection this backend would skip end to end must not start either gate.
	if (ComputeRunConfigCounts().WillRun == 0)
	{
		return false;
	}

	// A live run routes the accept to the queue gate instead of the dispatch gate.
	if (ViewModel->IsRunning())
	{
		return ViewModel->CanQueueRun();
	}

	// IsMountInFlight is discovery, which IsDispatchBusy already covers, so testing it again would only restate the guard.
	return ViewModel->CanRun() && !ViewModel->IsDispatchBusy();
}

FText SModularTestRunConfigDialog::GetRunButtonText() const
{
	const ModularTestRunnerUICore::FRunConfigCounts Counts = ComputeRunConfigCounts();

	if (ViewModel->IsRunning())
	{
		return FText::FormatOrdered(LOCTEXT("QueueButton", "Queue {0} {0}|plural(one=test,other=tests)"), Counts.WillRun);
	}

	return FText::FormatOrdered(LOCTEXT("RunButton", "Run {0} {0}|plural(one=test,other=tests)"), Counts.WillRun);
}

FText SModularTestRunConfigDialog::GetRunButtonToolTip() const
{
	if (IsRunEnabled())
	{
		if (ViewModel->IsRunning())
		{
			return LOCTEXT("QueueButtonToolTip", "Queue the checked tests to run after the current run finishes");
		}

		return LOCTEXT("RunButtonToolTip", "Start the checked tests with this configuration");
	}

	const ModularTestRunnerUICore::FRunConfigCounts Counts = ComputeRunConfigCounts();

	if (Counts.Checked > 0 && Counts.WillRun == 0)
	{
		return LOCTEXT("RunButtonAllSkipToolTip", "Every checked test requires a different backend.");
	}

	// A live run only disables the queue gate when nothing is checked, so that reason must win while running.
	if (ViewModel->IsRunning() && Counts.Checked == 0)
	{
		return LOCTEXT("RunButtonNothingCheckedToolTip", "Check at least one test in the runner window first.");
	}

	if (ViewModel->IsMountInFlight())
	{
		return LOCTEXT("RunButtonMountingToolTip", "Test plugins are still mounting. This finishes on its own.");
	}

	if (ViewModel->IsDispatchBusy())
	{
		return LOCTEXT("RunButtonBusyToolTip", "Another test run is in progress. Wait for it to finish.");
	}

	return LOCTEXT("RunButtonNothingCheckedToolTip", "Check at least one test in the runner window first.");
}

FReply SModularTestRunConfigDialog::OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent)
{
	if (InKeyEvent.GetKey() == EKeys::Escape)
	{
		return OnClickCancel();
	}

	if (InKeyEvent.GetKey() == EKeys::Enter && IsRunEnabled())
	{
		return OnClickRun();
	}

	return SCompoundWidget::OnKeyDown(MyGeometry, InKeyEvent);
}

FReply SModularTestRunConfigDialog::OnClickRun()
{
	ViewModel->PersistRunCount();

	OnRunRequested.ExecuteIfBound();

	return FReply::Handled();
}

FReply SModularTestRunConfigDialog::OnClickCancel()
{
	OnCancelRequested.ExecuteIfBound();

	return FReply::Handled();
}

#undef LOCTEXT_NAMESPACE

#endif // WITH_MODULAR_TEST_RUNNER
