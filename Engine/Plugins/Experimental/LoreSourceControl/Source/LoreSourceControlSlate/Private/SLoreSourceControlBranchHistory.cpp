// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SLoreSourceControlBranchHistory.h"
#include "LoreSourceControlBranchHistory.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SHyperlink.h"
#include "Widgets/Input/SComboBox.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Images/SThrobber.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SSeparator.h"
#include "Widgets/Layout/SWidgetSwitcher.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/Views/SExpandableListView.h"
#include "Widgets/SCompoundWidget.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Styling/StyleColors.h"
#include "RevisionControlStyle/RevisionControlStyle.h"
#include "SSourceControlControls.h"
#include "ISourceControlModule.h"
#include "ISourceControlProvider.h"
#include "SourceControlProviders.h"
#include "LoreSourceControlStyle.h"
#include "LoreSourceControlModuleMenuBuilder.h"
#include "SLoreSourceControlBranchHistoryListRow.h"

#define LOCTEXT_NAMESPACE "SLoreSourceControlBranchHistory"

DEFINE_LOG_CATEGORY_STATIC(LogLoreBranchHistory, Log, All);

/** Widget: BranchHistory */
class SLoreSourceControlBranchHistoryWidget
	: public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SLoreSourceControlBranchHistoryWidget) { }

		SLATE_ARGUMENT(TSharedPtr<ILoreSourceControlBranchHistoryController>, Controller);

	SLATE_END_ARGS()

public:
	/**
	 * Constructs the Branch History View.
	 *
	 * @param InArgs - Construction arguments.
	 */
	void Construct(const FArguments& InArgs)
	{
		Controller = InArgs._Controller;
		BranchHistoryChangedDelegate = Controller->RegisterSourceControlBranchHistoryChanged(
			FLoreSourceControlBranchHistoryChanged::FDelegate::CreateSP(this, &SLoreSourceControlBranchHistoryWidget::OnSourceControlBranchHistoryChanged)
		);

		SourceControlControls = SNew(SSourceControlControls);

		HeaderColumnStyle = FAppStyle::Get().GetWidgetStyle<FTableColumnHeaderStyle>("TableView.Header.Column");
		HeaderColumnStyle.SetNormalBrush(FSlateColorBrush(FStyleColors::Panel));

		HeaderRowStyle = FAppStyle::Get().GetWidgetStyle<FHeaderRowStyle>("TableView.Header");
		HeaderRowStyle.SetBackgroundBrush(FSlateColorBrush(FStyleColors::Panel));
		HeaderRowStyle.SetColumnStyle(HeaderColumnStyle);
		HeaderRowStyle.SetLastColumnStyle(HeaderColumnStyle);

		ChildSlot
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.Padding(0.f)
			[
				MakeHistoryView()
			]
			+ SVerticalBox::Slot()
			.Padding(0.f)
			[
				MakeNoRevisionControlView()
			]
			+ SVerticalBox::Slot()
			.Padding(0.f)
			[
				MakeThrobberView()
			]
		];

		Controller->Refresh();
	}

	/** Destructor */
	virtual ~SLoreSourceControlBranchHistoryWidget()
	{
		if (!IsEngineExitRequested())
		{
			Controller->UnregisterSourceControlBranchHistoryChanged(BranchHistoryChangedDelegate);
			BranchHistoryChangedDelegate.Reset();
		}
	}

	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override
	{
		SCompoundWidget::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);
		// The scroll-driven FetchRevisions only fires when the list can scroll. When the tab is
		// taller than the loaded rows there is no scrollbar, so keep paging here until the list
		// becomes scrollable (a scrollbar appears) or the controller has nothing more to serve.
		// This also re-triggers if the tab is later dragged taller.
		if (bRevisionsRequestInFlight
			|| bReachedLastRevision
			|| Controller->IsBranchSnapshotsLoading()
			|| Items.Num() == 0)
		{
			return;
		}
		if (!ListView->IsScrollable())
		{
			const bool bStarted = Controller->RequestNextRevisionsPage();
			bRevisionsRequestInFlight = bStarted;
			// false => the whole (short) history is already shown; stop attempting each frame.
			bReachedLastRevision = !bStarted;
		}
	}

private:
	/** Constructs the history view */
	TSharedRef<SWidget> MakeHistoryView()
	{
		return SNew(SVerticalBox)
		.Visibility(this, &SLoreSourceControlBranchHistoryWidget::GetHistoryViewVisibility)
		+ SVerticalBox::Slot()
		.AutoHeight()
		.HAlign(HAlign_Fill)
		.VAlign(VAlign_Center)
		.Padding(4.f, 0.f)
		[
			MakeHeaderBar()
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.HAlign(HAlign_Fill)
		.VAlign(VAlign_Center)
		.Padding(4.f, 0.f)
		[
			MakeInspectingBranchBanner()
		]
		+ SVerticalBox::Slot()
		.FillHeight(1.f)
		.HAlign(HAlign_Fill)
		.VAlign(VAlign_Top)
		.Padding(4.f, 0.f)
		[
			MakeContentPanel()
		]
		+SVerticalBox::Slot()
		.FillHeight(1.f)
		.HAlign(HAlign_Fill)
		.VAlign(VAlign_Top)
		.Padding(4.f, 0.f)
		[
			MakeNoSnapshotsPanel()
		];
	}

	/** Constructs the empty view, visible when there is no revision control */
	TSharedRef<SWidget> MakeNoRevisionControlView()
	{
		return SNew(SVerticalBox)
		.Visibility(this, &SLoreSourceControlBranchHistoryWidget::GetNoRevisionControlViewVisibility)
		+ SVerticalBox::Slot()
		.FillHeight(1.f)
		.HAlign(HAlign_Center)
		.VAlign(VAlign_Center)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.FillWidth(1.f)
			.HAlign(HAlign_Center)
			.VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("NoRevisionControl", "Connect to Lore."))
			]
		];
	}

	/** Constructs the throbber view, when an operation is busy */
	TSharedRef<SWidget> MakeThrobberView()
	{
		return SNew(SVerticalBox)
			.Visibility(this, &SLoreSourceControlBranchHistoryWidget::GetThrobberViewVisibility)
			+ SVerticalBox::Slot()
			.FillHeight(1.f)
			.HAlign(HAlign_Center)
			.VAlign(VAlign_Top)
			[
				SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.FillWidth(1.f)
					.HAlign(HAlign_Center)
					.VAlign(VAlign_Top)
					[
						SNew(SThrobber)
					]
			];
	}
	
	/** Constructs the header bar of the branch history view */
	TSharedRef<SWidget> MakeHeaderBar()
	{
		return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.HAlign(HAlign_Center)
		.Padding(4.f, 4.f, 4.f, 4.f)
		[
			// Project selection dropdown
			SNew(SComboButton)
			.Visibility(this, &SLoreSourceControlBranchHistoryWidget::GetModuleNameVisibility)
			.OnGetMenuContent(this, &SLoreSourceControlBranchHistoryWidget::GenerateModuleListDropdownMenu)
			.IsEnabled_Lambda([this]() { return !Controller->IsBranchSnapshotsLoading(); })
			.ButtonContent()
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.Padding(4.f, 0.f)
				[
					SNew(SImage)
					.Image_Lambda([this]() { return GetModuleInspectionStatusIcon(Controller->GetInspectingRepositoryRoot()).GetIcon(); })
				]
				+ SHorizontalBox::Slot()
				[
					SNew(STextBlock)
					.Text_Lambda([this]() { return FText::FromString(FPaths::GetCleanFilename(Controller->GetInspectingRepositoryRoot())); })
					.ToolTipText_Lambda([this]() { return FText::FromString(Controller->GetInspectingRepositoryRoot()); })
				]
			]
		]
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.HAlign(HAlign_Center)
		.Padding(4.f, 4.f, 4.f, 4.f)
		[
			// Branch selection dropdown
			SNew(SComboButton)
			.Visibility(this, &SLoreSourceControlBranchHistoryWidget::GetBranchNameVisibility)
			.OnGetMenuContent(this, &SLoreSourceControlBranchHistoryWidget::GenerateBranchListDropdownMenu)
			.IsEnabled_Lambda([this]() { return !Controller->IsBranchSnapshotsLoading(); })
			.ButtonContent()
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.Padding(4.f, 0.f)
				[
					SNew(SImage)
					.Image_Lambda([this]() { return GetBranchInspectionStatusIcon(Controller->GetInspectingBranchName()).GetIcon(); })
				]
				+ SHorizontalBox::Slot()
				[
					SNew(STextBlock)
					.Text_Lambda([this]() { return FText::FromString(Controller->GetInspectingBranchName()); })
				]
			]
		]
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.HAlign(HAlign_Right)
		.VAlign(VAlign_Center)
		[
			MakeFilterBar()
		];
	}

	/** Constructs the inspecting branch banner */
	TSharedRef<SWidget> MakeInspectingBranchBanner()
	{
		return SNew(SBorder)
			.BorderImage(FAppStyle::Get().GetBrush("WhiteBrush"))
			.BorderBackgroundColor(FStyleColors::AccentBlue)
			.VAlign(VAlign_Center)
			.Visibility_Lambda([this]()
				{
					return (IsInspectingBranch(Controller->GetLocalBranchName()) || Controller->IsBranchSnapshotsLoading())
						? EVisibility::Collapsed
						: EVisibility::Visible;
				}
			)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.HAlign(HAlign_Center)
				.VAlign(VAlign_Center)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.VAlign(VAlign_Center)
					.Padding(4.f, 1.f)
					[
						SNew(SImage)
						.Image(FRevisionControlStyleManager::Get().GetBrush("RevisionControl.Inspect"))
						.ColorAndOpacity(FStyleColors::Black)
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					[
						SNew(STextBlock)
						.Text_Lambda([this]() { return FText::Format(LOCTEXT("InspectingBranchLabel", "Viewing {0}"), FText::FromString(Controller->GetInspectingBranchName())); })
						.ColorAndOpacity(FStyleColors::Black)
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.Padding(4.f, 0.f)
					.VAlign(VAlign_Center)
					[
						SNew(SHyperlink)
						.Style(&FLoreSourceControlBranchHistoryStyle::Get().GetWidgetStyle<FHyperlinkStyle>("DarkHyperlink"))
						.OnNavigate_Lambda([this]() { Controller->SwitchBranch(Controller->GetInspectingBranchName()); })
						.Text(LOCTEXT("InspectingBranchSwitch", "Switch to Branch"))
						.Visibility_Lambda([this]()
							{
								return Controller->CanSwitchBranch(Controller->GetInspectingBranchName())
									? EVisibility::Visible
									: EVisibility::Collapsed;
							}
						)
					]
				]
				+ SHorizontalBox::Slot()
				.HAlign(HAlign_Right)
				.VAlign(VAlign_Center)
				.AutoWidth()
				[
					SNew(SButton)
					.ButtonStyle(&FAppStyle::Get().GetWidgetStyle<FButtonStyle>("InvisibleButton"))
					.ContentPadding(0.f)
					.OnClicked_Lambda([this]()
						{
							Controller->InspectBranch(Controller->GetLocalBranchName());
							return FReply::Handled();
						}
					)
					[
						SNew(SImage)
						.Image(FRevisionControlStyleManager::Get().GetBrush("RevisionControl.Cross"))
						.ColorAndOpacity(FStyleColors::Black)
					]
				]
			];
	}

	/** Constructs the filter bar of the branch history view */
	TSharedRef<SWidget> MakeFilterBar()
	{
		for (uint32 Index = 0; Index < Controller->GetNumDateFilters(); ++Index)
		{
			DateFilters.Emplace(MakeShared<FText>(Controller->GetDateFilterText(Index)));
		}

		ComboBox = 
			SNew(SComboBox<TSharedPtr<FText>>)
			.OptionsSource(&DateFilters)
			.ToolTipText(LOCTEXT("DateFilter_ComboBox", "Date Filter"))
			.IsEnabled_Lambda([this]() { return !Controller->IsBranchSnapshotsLoading(); })
			.OnGenerateWidget_Lambda(
				[](TSharedPtr<FText> DateFilter)
				{
					return SNew(STextBlock).Text(*DateFilter);
				}
			)
			.OnSelectionChanged(this, &SLoreSourceControlBranchHistoryWidget::OnDateFilterSelected)
			[
				SNew(STextBlock)
				.Text_Lambda(
					[this]()
					{
						const uint32 DateFilter = Controller->GetSelectedDateFilter();
						const uint32 DateFilterCount = StaticCast<uint32>(DateFilters.Num());
						if (DateFilter < DateFilterCount)
						{
							return *DateFilters[DateFilter];
						}
						else
						{
							return FText::GetEmpty();
						}
					}
				)
			];

		return
			SNew(SBox)
			.Visibility(this, &SLoreSourceControlBranchHistoryWidget::GetFilterBarVisibility)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot() // Icon
				.Padding(8.f, 2.f, 4.f, 2.f)
				.VAlign(VAlign_Center)
				.AutoWidth()
				[
					SNew(SImage)
					.Image(FAppStyle::Get().GetBrush("Icons.Calendar"))
					.ToolTipText(LOCTEXT("DateFilter_Calendar", "Date Filter"))
				]
				+ SHorizontalBox::Slot() // Date Filter
				.Padding(0.f, 2.f, 4.f, 2.f)
				.VAlign(VAlign_Center)
				.AutoWidth()
				[
					SNew(SBox)
					.MinDesiredWidth(125.f)
					[
						ComboBox.ToSharedRef()
					]
				]
				+ SHorizontalBox::Slot() // Clear Filter button
				.Padding(0.f, 2.f, 4.f, 2.f)
				.VAlign(VAlign_Center)
				.AutoWidth()
				[
					SNew(SButton)
						.IsEnabled_Lambda([this]() { return !Controller->IsBranchSnapshotsLoading(); })
						.Text(LOCTEXT("DateFilter_Clear", "Clear Filter"))
						.OnClicked(this, &SLoreSourceControlBranchHistoryWidget::ClearDateFilter)
				]
			];
	}

	/** Constructs the list view of the branch history view */
	TSharedRef<SWidget> MakeContentPanel()
	{
		TSharedPtr<SHeaderRow> ListViewHeaderRow;
		ListViewHeaderRow = SNew(SHeaderRow)
			.Style(&HeaderRowStyle);

		ListViewHeaderRow->AddColumn(
			SHeaderRow::Column(SLoreSourceControlBranchHistoryWidgetDefs::ColumnID_SequenceLabel)
			.DefaultLabel(LOCTEXT("ColumnLabel_Sequence", "No."))
			.FixedWidth(100.f)
			.HeaderContentPadding(FMargin(32.0f, 0.0f, 0.0f, 0.0f))
			.VAlignCell(VAlign_Top)
		);

		ListViewHeaderRow->AddColumn(
			SHeaderRow::Column(SLoreSourceControlBranchHistoryWidgetDefs::ColumnID_DetailsLabel)
			.DefaultLabel(LOCTEXT("ColumnLabel_Details", "Details"))
		);

		return SNew(SVerticalBox)
		.Visibility(this, &SLoreSourceControlBranchHistoryWidget::GetBranchHistoryViewVisibility)
		+ SVerticalBox::Slot()
		.FillHeight(1.f)
		.Padding(0.f)
		[
			SAssignNew(ListView, SExpandableListView<TSharedPtr<FLoreSourceControlBranchHistoryData>>)
			.ListItemsSource(&Items)
			.OnGenerateRow(this, &SLoreSourceControlBranchHistoryWidget::OnGenerateRowForList)
			.HeaderRow(ListViewHeaderRow)
			.SelectionMode(ESelectionMode::Single)
			.OnListViewScrolled(this, &SLoreSourceControlBranchHistoryWidget::FetchRevisions)
		];
	}

	/** Constructs the empty view, visible when there is no branch history available */
	TSharedRef<SWidget> MakeNoSnapshotsPanel()
	{
		return SNew(SVerticalBox)
		.Visibility(this, &SLoreSourceControlBranchHistoryWidget::GetNoSnapshotsViewVisibility)
		+ SVerticalBox::Slot()
		.Padding(10.f)
		.FillHeight(1.f)
		.HAlign(HAlign_Center)
		.VAlign(VAlign_Center)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.FillWidth(1.f)
			.HAlign(HAlign_Center)
			.VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("NoSnapshots", "No revisions available"))
			]
		];
	}

private:
	/** Visibility */

	EVisibility GetHistoryViewVisibility() const
	{
		return IsAvailableLoreSourceControl()
			? EVisibility::Visible
			: EVisibility::Collapsed;
	}

	EVisibility GetBranchHistoryViewVisibility() const
	{
		const int32 NumSnapshots = GetNumSnapshots();
		return ((NumSnapshots > 0) && !Controller->IsBranchSnapshotsLoading())
			? EVisibility::Visible
			: EVisibility::Collapsed;
	}

	EVisibility GetNoSnapshotsViewVisibility() const
	{
		const int32 NumSnapshots = GetNumSnapshots();
		return ((NumSnapshots <= 0) && !Controller->IsBranchSnapshotsLoading())
			? EVisibility::Visible
			: EVisibility::Collapsed;
	}

	EVisibility GetNoRevisionControlViewVisibility() const
	{
		return IsAvailableLoreSourceControl()
			? EVisibility::Collapsed
			: EVisibility::Visible;
	}

	EVisibility GetThrobberViewVisibility() const
	{
		return Controller->IsBranchSnapshotsLoading()
			? EVisibility::Visible
			: EVisibility::Collapsed;
	}

	EVisibility GetModuleNameVisibility() const
	{
		const FString BranchName = Controller->GetLocalBranchName();
		return BranchName.IsEmpty() ? EVisibility::Hidden : EVisibility::Visible;
	}

	EVisibility GetBranchNameVisibility() const
	{
		const FString BranchName = Controller->GetLocalBranchName();
		return BranchName.IsEmpty() ? EVisibility::Hidden : EVisibility::Visible;
	}

	EVisibility GetFilterBarVisibility() const
	{
		const FString BranchName = Controller->GetLocalBranchName();
		return BranchName.IsEmpty() ? EVisibility::Hidden : EVisibility::Visible;
	}

private:
	/** Event handlers */

	void OnSourceControlBranchHistoryChanged(const TArray<TSharedPtr<FLoreSourceControlBranchHistoryData>>& InItems)
	{
		Items = InItems;

		bRevisionsRequestInFlight = false;
		bReachedLastRevision = false;   // new page/context arrived; re-evaluate whether to keep filling
		ListView->RequestListRefresh();

		const uint32 DateFilter = Controller->GetSelectedDateFilter();
		const uint32 DateFilterCount = StaticCast<uint32>(DateFilters.Num());
		if (DateFilter < DateFilterCount)
		{
			ComboBox->SetSelectedItem(DateFilters[DateFilter]);
		}
	}

	void OnDateFilterSelected(TSharedPtr<FText> InDateFilter, ESelectInfo::Type InSelection)
	{
		const int32 Index = DateFilters.Find(InDateFilter);
		if (Index != INDEX_NONE)
		{
			Controller->RequestDateFilterChange(Index);
		}
	}

private:
	/** Property Accessors */

	int32 GetNumSnapshots() const
	{
		return Items.Num();
	}

	FReply ClearDateFilter()
	{
		Controller->RequestDateFilterChange(0);
		return FReply::Handled();
	}

	TSharedRef<ITableRow> OnGenerateRowForList(TSharedPtr<FLoreSourceControlBranchHistoryData> InItem, const TSharedRef<STableViewBase>& OwnerTable)
	{
		TSharedRef<SLoreSourceControlBranchHistoryListRow> Row =
			SNew(SLoreSourceControlBranchHistoryListRow, OwnerTable)
			.Controller(Controller)
			.Item(InItem)
			.SourceControlControls(SourceControlControls);

		return Row;
	}

	void FetchRevisions(double InItemOffset) 
	{
		const FVector2D ScrollRemaining = ListView->GetScrollDistanceRemaining();

		if (ScrollRemaining.Y < PaginationThreshold && !bRevisionsRequestInFlight)
		{
			bRevisionsRequestInFlight = Controller->RequestNextRevisionsPage();
		}
	}

	bool IsInspectingBranch(const FString& InBranchName) const
	{
		return Controller->GetInspectingBranchName() == InBranchName;
	}

private:
	/** Availability */

	bool IsAvailableLoreSourceControl() const
	{
	#if WITH_EDITOR
		return
			ISourceControlModule::Get().IsEnabled() &&
			ISourceControlModule::Get().GetProvider().IsAvailable() &&
			ISourceControlModule::Get().GetProvider().GetName() == SourceControlProviders::GetLoreProviderName();
	#else
		return true;
	#endif
	}

private:
	/** Content generation */

	TSharedRef<SWidget> GenerateModuleListDropdownMenu()
	{
		const TArray<FString> RepositoryRoots = Controller->GetRepositoryRoots();

		FLoreModuleMenuBuilder MenuBuilder(true, nullptr);
		for (const FString& RepositoryRoot : RepositoryRoots)
		{
			MenuBuilder.AddModuleEntry(
				RepositoryRoot,
				GetModuleInspectionStatusIcon(RepositoryRoot),
				FUIAction(FExecuteAction::CreateSPLambda(this, [this, RepositoryRoot]() { Controller->InspectRepository(RepositoryRoot); })),
				TAttribute<bool>::CreateSPLambda(this, [this, RepositoryRoot]() { return Controller->IsRepositoryModified(RepositoryRoot); }),
				TAttribute<bool>::CreateSPLambda(this, [this, RepositoryRoot]() { return Controller->IsRepositoryRewound(RepositoryRoot); })
			);
		}
		return MenuBuilder.MakeWidget();
	}

	TSharedRef<SWidget> GenerateBranchListDropdownMenu()
	{
		const TArray<FString> BranchNames = Controller->GetBranchNames();

		FMenuBuilder MenuBuilder(true, nullptr);
		for (const FString& BranchName : BranchNames)
		{
			MenuBuilder.AddMenuEntry(
				FText::FromString(BranchName),
				FText(),
				GetBranchInspectionStatusIcon(BranchName),
				FUIAction(FExecuteAction::CreateSPLambda(this, [this, BranchName]() { Controller->InspectBranch(BranchName); }))
			);
		}
		return MenuBuilder.MakeWidget();
	}

	FSlateIcon GetModuleInspectionStatusIcon(const FString& InRepositoryRoot)
	{
		if (InRepositoryRoot == Controller->GetLocalRepositoryRoot())
		{
			return FSlateIcon(FRevisionControlStyleManager::GetStyleSetName(), "RevisionControl.BranchHistory.Main");
		}
		
		return FSlateIcon(FAppStyle::GetAppStyleSetName(), "Level.EmptyIcon16x");
	}

	FSlateIcon GetBranchInspectionStatusIcon(const FString& InBranchName)
	{
		if (InBranchName == Controller->GetLocalBranchName())
		{
			return FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Check");
		}

		if (InBranchName == Controller->GetInspectingBranchName())
		{
			return FSlateIcon(FAppStyle::GetAppStyleSetName(), "Level.VisibleIcon16x");
		}

		return FSlateIcon(FAppStyle::GetAppStyleSetName(), "Level.EmptyIcon16x");
	}

private:
	static constexpr float PaginationThreshold = 0.2f;

	/** The input/output controller */
	TSharedPtr<ILoreSourceControlBranchHistoryController> Controller;

	/** The objects to display in the List View */
	TArray<TSharedPtr<FLoreSourceControlBranchHistoryData>> Items;

	/** ListBox for displaying snapshots */
	TSharedPtr<SExpandableListView<TSharedPtr<FLoreSourceControlBranchHistoryData>>> ListView;

	/** Date picker */
	TSharedPtr<SComboBox<TSharedPtr<FText>>> ComboBox;

	/** Date filters */
	TArray<TSharedPtr<FText>> DateFilters;

	/** Source control controls */
	TSharedPtr<SSourceControlControls> SourceControlControls;

	/** Styles */
	FHeaderRowStyle HeaderRowStyle;
	FTableColumnHeaderStyle HeaderColumnStyle;

	/** Handles */
	FDelegateHandle BranchHistoryChangedDelegate;

	/** Flags */
	bool bRevisionsRequestInFlight = false;

	/** True once the controller reports no further revisions while the viewport is under-filled;
		prevents a per-frame no-op RequestNextRevisionsPage() call. Cleared on each data change. */
	bool bReachedLastRevision = false;

}; // class SLoreSourceControlBranchHistoryWidget


/** Factory method */
TSharedRef<SWidget> MakeLoreSourceControlBranchHistory(const TSharedPtr<ILoreSourceControlBranchHistoryController>& Controller)
{
	return SNew(SLoreSourceControlBranchHistoryWidget)
		.Controller(Controller);
}

#undef LOCTEXT_NAMESPACE