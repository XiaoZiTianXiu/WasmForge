// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SModularTestRunnerWindow.h"

#if WITH_MODULAR_TEST_RUNNER

#include "AutomationState.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Filters/GenericFilter.h"
#include "Filters/SBasicFilterBar.h"
#include "Filters/SFilterSearchBox.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Framework/Text/RichTextLayoutMarshaller.h"
#include "HAL/PlatformApplicationMisc.h"
#include "InputCoreTypes.h"
#include "Misc/ConfigCacheIni.h"
#include "ModularTestRunner.h"
#include "ModularTestRunnerStyle.h"
#include "ModularTestRunnerUICore.h"
#include "ModularTestViewModel.h"
#include "Modules/ModuleManager.h"
#include "ModularTestRunnerMenu.h"
#include "MTFTestContext.h"
#include "PropertyEditorModule.h"
#include "SModularTestRunConfigDialog.h"
#include "SModularTestRunTabs.h"
#include "Styling/StyleColors.h"
#include "TestItems.h"
#include "Widgets/Views/SExpanderArrow.h"
#include "Widgets/Views/SHeaderRow.h"
#include "Widgets/Views/STableRow.h"
#include "Widgets/Views/STreeView.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SComboBox.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Widgets/Layout/SScrollBar.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Images/SThrobber.h"
#include "Widgets/Notifications/SProgressBar.h"
#include "Widgets/SBoxPanel.h"

#define LOCTEXT_NAMESPACE "ModularTestRunnerWindow"

namespace ModularTestRunnerWindow::Private
{
	static const FName CheckedColumnId("Checked");
	static const FName NameColumnId("Name");

	static FText GetResolutionPreferenceDisplayText(EModularTestResolutionPreference Preference)
	{
		switch (Preference)
		{
		case EModularTestResolutionPreference::Local: return LOCTEXT("ResolutionPreferenceLocal", "Local");
		case EModularTestResolutionPreference::Remote: return LOCTEXT("ResolutionPreferenceRemote", "Remote");
		}
		return FText::GetEmpty();
	}

	class SModularTestRunnerRow : public SMultiColumnTableRow<FTestItemPtr>
	{
	public:
		SLATE_BEGIN_ARGS(SModularTestRunnerRow) {}
			SLATE_ARGUMENT(TSharedPtr<SWidget>, CheckboxContent)
			SLATE_ARGUMENT(TSharedPtr<SWidget>, NameContent)
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs, const TSharedRef<STableViewBase>& OwnerTable)
		{
			CheckboxContent = InArgs._CheckboxContent;
			NameContent = InArgs._NameContent;

			SMultiColumnTableRow<FTestItemPtr>::Construct(FSuperRowType::FArguments().Padding(FMargin(0.f, 1.f, 0.f, 1.f)), OwnerTable);
		}

		virtual TSharedRef<SWidget> GenerateWidgetForColumn(const FName& ColumnName) override
		{
			if (ColumnName == CheckedColumnId)
			{
				return CheckboxContent.ToSharedRef();
			}

			return SNew(SHorizontalBox)

			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				SNew(SExpanderArrow, SharedThis(this))
			]

			+ SHorizontalBox::Slot()
			.FillWidth(1.f)
			.VAlign(VAlign_Center)
			[
				NameContent.ToSharedRef()
			];
		}

	private:
		TSharedPtr<SWidget> CheckboxContent;
		TSharedPtr<SWidget> NameContent;
	};

	TSharedRef<FFilterBase<FTestItemPtr>> CreateContextFilter(EMTFTestContext Context, const FString& InName, const FText& InDisplayName)
	{
		static TSharedRef<FFilterCategory> Category = MakeShared<FFilterCategory>(
			LOCTEXT("ContextFiltersLabel", "Context"),
			LOCTEXT("ContextFiltersTooltip", "Filter tests by the runtime context they require"));

		const auto Filter = FGenericFilter<FTestItemPtr>::FOnItemFiltered::CreateLambda([Context](const FTestItemPtr& Item)
		{
			return EnumHasAnyFlags(Item->GetContext(), Context); 
		});

		return MakeShared<FGenericFilter<FTestItemPtr>>(Category, InName, InDisplayName, Filter);
	}

	TSharedRef<TTextFilter<FTestItemPtr>> CreateTextFilter()
	{
		const auto Filter = TTextFilter<FTestItemPtr>::FItemToStringArray::CreateLambda([](FTestItemPtr InItem, TArray<FString>& OutStrings)
		{
			if (InItem)
			{
				OutStrings.Add(InItem->GetDisplayName());
			}
		});

		return MakeShared<TTextFilter<FTestItemPtr>>(Filter);
	}

	TSharedRef<TTextFilter<FTestItemPtr>> CreateTagTokensTextFilter()
	{
		const TTextFilter<FTestItemPtr>::FItemToStringArray Filter = TTextFilter<FTestItemPtr>::FItemToStringArray::CreateLambda([](FTestItemPtr InItem, TArray<FString>& OutStrings)
		{
			if (InItem)
			{
				OutStrings.Append(InItem->GetTagTokens());
			}
		});

		return MakeShared<TTextFilter<FTestItemPtr>>(Filter);
	}

	TArray<TSharedRef<FFilterBase<FTestItemPtr>>> CreateContextFilters()
	{
		return TArray
		{
			CreateContextFilter(EMTFTestContext::Editor, "Editor", LOCTEXT("ModularTestRunnerContextEditor", "Editor")),
			CreateContextFilter(EMTFTestContext::Client, "Client", LOCTEXT("ModularTestRunnerContextClient", "Client")),
			CreateContextFilter(EMTFTestContext::Server, "Server", LOCTEXT("ModularTestRunnerContextServer", "Server")),
			CreateContextFilter(EMTFTestContext::Commandlet, "Commandlet", LOCTEXT("ModularTestRunnerContextCommandlet", "Commandlet"))
		};
	}

	constexpr FStringView ConfigName = TEXTVIEW("ModularTestRunnerWindow");
	constexpr FStringView ExpandedItemsConfig = TEXTVIEW("ExpandedItems");
	constexpr FStringView DetailsPanelVisibleConfig = TEXTVIEW("DetailsPanelVisible");
	constexpr FStringView RecentExternalRefsConfig = TEXTVIEW("RecentExternalRefs");
	constexpr int32 MaxRecentExternalRefs = 10;

	TArray<FString> LoadRecentExternalRefs()
	{
		TArray<FString> Refs;
		GConfig->GetArray(ConfigName.GetData(), RecentExternalRefsConfig.GetData(), Refs, GEditorPerProjectIni);

		return Refs;
	}

	// Most recent first; re-running a ref moves it to the front rather than duplicating it.
	void RememberExternalRef(const FString& Ref)
	{
		TArray<FString> Refs = LoadRecentExternalRefs();
		Refs.Remove(Ref);
		Refs.Insert(Ref, 0);
		if (Refs.Num() > MaxRecentExternalRefs)
		{
			Refs.SetNum(MaxRecentExternalRefs);
		}

		GConfig->SetArray(ConfigName.GetData(), RecentExternalRefsConfig.GetData(), Refs, GEditorPerProjectIni);
		GConfig->Flush(false, GEditorPerProjectIni);
	}

	bool LoadExpansionStateFromConfig(TSet<FName>& Keys)
	{
		TArray<FString> KeyArray;
		if (GConfig->GetArray(ConfigName.GetData(), ExpandedItemsConfig.GetData(), KeyArray, GEditorPerProjectIni))
		{
			Algo::Transform(KeyArray, Keys, [](const FString& Name) { return FName(Name); });
			return true;
		}
		return false;
	}

	void SaveExpansionStateToConfig(const TSet<FName>& Keys)
	{
		TArray<FString> ConfigKeys;
		Algo::Transform(Keys, ConfigKeys, [](const FName& Name)	{ return Name.ToString(); });

		GConfig->SetArray(ConfigName.GetData(), ExpandedItemsConfig.GetData(), ConfigKeys, GEditorPerProjectIni);
		GConfig->Flush(false, GEditorPerProjectIni);
	}

	bool LoadDetailsPanelVisibleFromConfig()
	{
		bool bVisible = false;
		GConfig->GetBool(ConfigName.GetData(), DetailsPanelVisibleConfig.GetData(), bVisible, GEditorPerProjectIni);

		return bVisible;
	}

	void SaveDetailsPanelVisibleToConfig(bool bVisible)
	{
		GConfig->SetBool(ConfigName.GetData(), DetailsPanelVisibleConfig.GetData(), bVisible, GEditorPerProjectIni);
		GConfig->Flush(false, GEditorPerProjectIni);
	}
}

void SModularTestRunnerWindow::Construct(const FArguments& InArgs)
{
	// The default selection blue clashes with the red error text, so the log gets a muted selection that keeps the text legible.
	LogTextBoxStyle = FAppStyle::GetWidgetStyle<FEditableTextBoxStyle>("NormalEditableTextBox");
	LogTextBoxStyle.TextStyle.SetSelectedBackgroundColor(FLinearColor(FColor(45, 65, 100)));

	const TArray<TSharedRef<FFilterBase<FTestItemPtr>>> ContextFilters = ModularTestRunnerWindow::Private::CreateContextFilters();

	TSharedPtr<SFilterSearchBox> SearchBox;
	SAssignNew(SearchBox, SFilterSearchBox)
		.HintText(LOCTEXT("FilterHint", "Filter tests..."))
		.OnTextChanged(this, &SModularTestRunnerWindow::OnFilterTextChanged);

	TextFilter = ModularTestRunnerWindow::Private::CreateTextFilter();
	TagsTextFilter = ModularTestRunnerWindow::Private::CreateTagTokensTextFilter();
	const auto CreateTextFilterLambda = SBasicFilterBar<FTestItemPtr>::FCreateTextFilter::CreateLambda([this]()
	{
		return MakeShared<FCustomTextFilter<FTestItemPtr>>(TextFilter);
	});

	const TSharedRef<SBasicFilterBar<FTestItemPtr>> FilterBar = SNew(SBasicFilterBar<FTestItemPtr>)
		.CustomFilters(ContextFilters)
		.FilterBarLayout(EFilterBarLayout::Horizontal)
		.bPinAllFrontendFilters(true)
		.FilterPillStyle(EFilterPillStyle::Basic)
		.UseSectionsForCategories(true)
		.FilterSearchBox(SearchBox)
		.CreateTextFilter(CreateTextFilterLambda)
		.OnFilterChanged(this, &SModularTestRunnerWindow::OnFilterChanged);

	const TSharedRef<SWidget> FilterButton = SBasicFilterBar<FTestItemPtr>::MakeAddFilterButton(FilterBar);
	FilterCollection = FilterBar->GetAllActiveFilters();

	// The test companion injects a fixture-populated viewmodel.
	const bool bHasInjectedViewModel = InArgs._InjectedViewModel.IsValid();

	if (bHasInjectedViewModel)
	{
		ViewModel = InArgs._InjectedViewModel;
	}
	else
	{
		ViewModel = MakeShared<FModularTestViewModel>();
		ViewModel->Initialize();
	}

	ViewModel->OnDataChanged.AddSP(this, &SModularTestRunnerWindow::OnDataChanged);
	ViewModel->OnRunStateChanged.AddSP(this, &SModularTestRunnerWindow::OnRunStateChanged);
	ViewModel->OnRunDispatched.AddSP(this, &SModularTestRunnerWindow::HandleRunDispatched);
	ViewModel->OnRunQueued.AddSP(this, &SModularTestRunnerWindow::HandleRunQueued);
	ViewModel->OnQueuedRunRefused.AddSP(this, &SModularTestRunnerWindow::HandleQueuedRunRefused);
	ViewModel->OnRunTestStateChanged.AddSP(this, &SModularTestRunnerWindow::HandleRunTestStateChanged);
	ViewModel->OnRunPhaseEvent.AddSP(this, &SModularTestRunnerWindow::HandleRunPhaseEvent);

	ViewModel->SetVisibilityFilter([this](const TSharedPtr<FTestItemBase>& Item) { return IsItemVisibleForScope(Item); });

	FPropertyEditorModule& PropertyModule = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");
	FDetailsViewArgs Args;
	Args.bHideSelectionTip = true;
	Args.bAllowSearch = false;
	Args.bShowOptions = false;
	DetailsView = PropertyModule.CreateDetailView(Args);

	bDetailsPanelVisible = ModularTestRunnerWindow::Private::LoadDetailsPanelVisibleFromConfig();

	SAssignNew(TreeHeaderRow, SHeaderRow)

	+ SHeaderRow::Column(ModularTestRunnerWindow::Private::CheckedColumnId)
	.FixedWidth(28.f)
	.HAlignHeader(HAlign_Center)
	.VAlignHeader(VAlign_Center)
	.HAlignCell(HAlign_Center)
	.VAlignCell(VAlign_Center)
	.DefaultLabel(FText::GetEmpty())
	[
		SNew(SCheckBox)
		.ToolTipText(LOCTEXT("AllItemsCheckboxTooltip", "Check all items passing the current filter. Unchecking clears every item, including filtered-out ones."))
		.IsEnabled_Lambda([this]() { return ComputeFilteredAllItemsCheckState().IsSet(); })
		.IsChecked(this, &SModularTestRunnerWindow::GetAllItemsCheckState)
		.OnCheckStateChanged(this, &SModularTestRunnerWindow::OnAllItemsCheckStateChanged)
	]

	+ SHeaderRow::Column(ModularTestRunnerWindow::Private::NameColumnId)
	.FillWidth(1.f)
	.DefaultLabel(LOCTEXT("NameColumnLabel", "Tests"));

	const TSharedRef<SWidget> TestsView = SNew(SVerticalBox)

		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(4.f, 4.f, 4.f, 0.f)
		[
			SNew(SHorizontalBox)

			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.f, 0.f, 2.f, 0.f)
			[
				BuildRunButton()
			]

			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.f, 0.f, 2.f, 0.f)
			[
				BuildRefreshButton()
			]

			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Fill)
			.Padding(0.f, 0.f, 2.f, 0.f)
			[
				BuildResolveButton()
			]

			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Fill)
			.Padding(0.f, 0.f, 2.f, 0.f)
			[
				BuildWorkersButton()
			]

			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Fill)
			.Padding(0.f, 0.f, 2.f, 0.f)
			[
				SNew(SButton)
				.VAlign(VAlign_Center)
				.Text(LOCTEXT("MountAllButton", "Mount All"))
				.ToolTipText(LOCTEXT("MountAllTooltip", "Mount every listed plugin's test companions and discover their tests"))
				.IsEnabled_Lambda([this]() { return !ViewModel->IsRunning() && !ViewModel->IsMountInFlight(); })
				.OnClicked_Lambda([this]()
				{
					ViewModel->MountAll();
					return FReply::Handled();
				})
			]

			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(8.f, 0.f, 4.f, 0.f)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("ResolutionPreferenceLabel", "Resolution Preference:"))
			]

			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Fill)
			.Padding(0.f, 0.f, 2.f, 0.f)
			[
				BuildResolutionPreferenceComboBox()
			]

			+ SHorizontalBox::Slot()
			.FillWidth(1.f)
			[
				SNew(SSpacer)
			]

			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.f, 0.f, 2.f, 0.f)
			[
				SAssignNew(DetailsToggleCheckbox, SCheckBox)
				.Style(FAppStyle::Get(), "ToggleButtonCheckbox")
				.ToolTipText(LOCTEXT("DetailsToggleTooltip", "Show or hide the details panel"))
				.IsChecked(this, &SModularTestRunnerWindow::GetDetailsToggleCheckState)
				.OnCheckStateChanged(this, &SModularTestRunnerWindow::OnDetailsToggleCheckStateChanged)
				[
					SNew(SImage)
					.Image(FAppStyle::GetBrush("Icons.Details"))
					.ColorAndOpacity(FSlateColor::UseForeground())
				]
			]
		]

		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(4.f, 2.f, 4.f, 0.f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(4.f, 0.f, 4.f, 0.f)
			[
				FilterButton
			]

			+ SHorizontalBox::Slot()
			.FillWidth(1.f)
			.VAlign(VAlign_Center)
			.Padding(0.f, 0.f, 4.f, 0.f)
			[
				SearchBox.ToSharedRef()
			]

			+ SHorizontalBox::Slot()
			.FillWidth(1.f)
			.VAlign(VAlign_Center)
			.Padding(0.f, 0.f, 2.f, 0.f)
			[
				SAssignNew(TagsSearchBox, SFilterSearchBox)
				.HintText(LOCTEXT("TagsFilterHint", "Filter by tag..."))
				.ToolTipText(LOCTEXT("TagsFilterTooltip", "Filter Test rows by a tag expression. Operators are uppercase AND, OR, NOT and parentheses; a space means AND. The insert dropdown appends a tag with AND, so type OR yourself for an OR. Copy the [Tokens] (not the whole expression) into -TagFilter= for CI."))
				.OnTextChanged(this, &SModularTestRunnerWindow::OnTagsFilterTextChanged)
			]

			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.f, 0.f, 4.f, 0.f)
			[
				BuildTagsInsertDropdown()
			]
		]

		// Filter pills row (below toolbar, shown when any pills are pinned)
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(4.f, 2.f, 4.f, 0.f)
		[
			FilterBar
		]

		+ SVerticalBox::Slot()
		.FillHeight(1.f)
		[
			SNew(SSplitter)
			.Orientation(Orient_Vertical)

			+ SSplitter::Slot()
			.Value(0.7f)
			[
				SNew(SSplitter)
				.Orientation(Orient_Horizontal)

				// Tree view
				+ SSplitter::Slot()
				.Value(0.65f)
				[
					SAssignNew(TreeView, STreeView<FTestItemPtr>)
					.HeaderRow(TreeHeaderRow)
					.TreeItemsSource(&FilteredRootItems)
					.OnGenerateRow(this, &SModularTestRunnerWindow::OnGenerateRow)
					.OnGetChildren(this, &SModularTestRunnerWindow::OnGetChildren)
					.OnMouseButtonDoubleClick(this, &SModularTestRunnerWindow::OnItemDoubleClicked)
					.SelectionMode(ESelectionMode::Multi)
					.OnSelectionChanged(this, &SModularTestRunnerWindow::OnSelectionChanged)
					.OnContextMenuOpening(this, &SModularTestRunnerWindow::OnContextMenuOpening)
				]

				// Details panel
				+ SSplitter::Slot()
				.Value(0.35f)
				[
					SNew(SBox)
					.Visibility(this, &SModularTestRunnerWindow::GetDetailsPanelVisibility)
					[
						DetailsView.ToSharedRef()
					]
				]
			]

			// Log panel: a collapsed bottom bar that expands upward on click.
			+ SSplitter::Slot()
			.SizeRule(TAttribute<SSplitter::ESizeRule>(this, &SModularTestRunnerWindow::GetLogPanelSizeRule))
			.Value(0.3f)
			[
				SNew(SVerticalBox)

				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SNew(SButton)
					.ButtonStyle(FAppStyle::Get(), "SimpleButton")
					.ContentPadding(FMargin(4.f, 2.f))
					.OnClicked(this, &SModularTestRunnerWindow::OnLogBarClicked)
					[
						SNew(SHorizontalBox)

						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						[
							SNew(SImage)
							.Image(this, &SModularTestRunnerWindow::GetLogBarArrowBrush)
						]

						+ SHorizontalBox::Slot()
						.FillWidth(1.f)
						.VAlign(VAlign_Center)
						.Padding(4.f, 0.f, 0.f, 0.f)
						[
							SNew(STextBlock)
							.Text(this, &SModularTestRunnerWindow::OnGetLogMessageTitle)
							.Font(FAppStyle::GetFontStyle("NormalFont"))
						]
					]
				]

				+ SVerticalBox::Slot()
				.FillHeight(1.f)
				[
					SNew(SBorder)
					.Visibility(this, &SModularTestRunnerWindow::GetLogContentVisibility)
					.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
					[
						SAssignNew(LogTextBox, SMultiLineEditableTextBox)
						.Style(&LogTextBoxStyle)
						.Marshaller(FRichTextLayoutMarshaller::Create({}, &FModularTestRunnerStyle::Get()))
						.IsReadOnly(true)
						.AutoWrapText(true)
						.AlwaysShowScrollbars(false)
						.VScrollBar(SAssignNew(LogScrollBar, SScrollBar))
					]
				]
			]
		];

	ChildSlot
	[
		SNew(SVerticalBox)

		+ SVerticalBox::Slot()
		.FillHeight(1.f)
		[
			SAssignNew(RunTabs, SModularTestRunTabs)
			.OwnerTab(InArgs._OwnerTab)
			.OnSpawnRunConfigContent(this, &SModularTestRunnerWindow::BuildRunConfigContent)
			.OnStopRunRequested(this, &SModularTestRunnerWindow::RequestCancelRun)
			.OnRerunRequested(this, &SModularTestRunnerWindow::HandleRerunRequested)
			.OnDequeueRequested(this, &SModularTestRunnerWindow::HandleDequeueRequested)
			.IsRerunEnabled(this, &SModularTestRunnerWindow::CanRerunNow)
			.TestsContent()
			[
				TestsView
			]
		]

		// The pinned status row stays outside the tabs so it reads on every tab, as the beacon for runs the visible tab does not own.
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(4.f, 2.f, 4.f, 4.f)
		[
			BuildLiveStatusRow()
		]
	];

	// The row has to surface runs this window never started, so the poll is unconditional rather than armed by the run button.
	LiveStatusPollHandle = RegisterActiveTimer(0.25f, FWidgetActiveTimerDelegate::CreateSP(this, &SModularTestRunnerWindow::RefreshLiveStatus));

	if (!bHasInjectedViewModel)
	{
		ViewModel->Refresh();
	}
}

SModularTestRunnerWindow::~SModularTestRunnerWindow()
{
	ModularTestRunnerWindow::Private::SaveExpansionStateToConfig(GetExpansionKeys());

	if (ViewModel.IsValid())
	{
		// Detach first: the cancel path fires run events, and a half-destroyed window has no business handling them.
		// Every delegate the constructor bound belongs here; a queue event during teardown reaches a dying tab shell.
		ViewModel->OnDataChanged.RemoveAll(this);
		ViewModel->OnRunStateChanged.RemoveAll(this);
		ViewModel->OnRunDispatched.RemoveAll(this);
		ViewModel->OnRunQueued.RemoveAll(this);
		ViewModel->OnQueuedRunRefused.RemoveAll(this);
		ViewModel->OnRunTestStateChanged.RemoveAll(this);
		ViewModel->OnRunPhaseEvent.RemoveAll(this);

		ViewModel->CancelTests();
		ViewModel->SetVisibilityFilter({});
	}
}

TSharedRef<ITableRow> SModularTestRunnerWindow::OnGenerateRow(FTestItemPtr Item, const TSharedRef<STableViewBase>& OwnerTable)
{
	const FText Label = FText::FromString(Item->GetDisplayName());
	const FSlateFontInfo Font = Item->GetType() == FTestItemBase::EItemType::Plugin 
		? FModularTestRunnerStyle::Get().GetFontStyle("ModularTestRunner.PluginSection") 
		: FModularTestRunnerStyle::Get().GetFontStyle("ModularTestRunner.Section");

	const TArray<FString>& Tokens = Item->GetTagTokens();

	const bool bHasTagChips = Item->GetType() == FTestItemBase::EItemType::Test && Tokens.Num() > 0;

	const TSharedRef<SWidget> CheckboxWidget = SNew(SCheckBox)
		.IsEnabled_Lambda([Item]() { return ModularTestRunnerUICore::HasRunnableContent(Item); })
		.IsChecked(this, &SModularTestRunnerWindow::GetCheckState, Item)
		.OnCheckStateChanged(this, &SModularTestRunnerWindow::OnCheckStateChanged, Item);

	const TSharedRef<SHorizontalBox> NameBox = SNew(SHorizontalBox)

	//Status icon
	+ SHorizontalBox::Slot()
	.AutoWidth()
	.VAlign(VAlign_Center)
	.Padding(4.f, 0.f, 4.f, 0.f)
	[
		TSharedRef<SWidget>(SNew(SImage)
		.Image_Lambda([Item]() { return ModularTestRunnerUICore::GetTestStatusBrush(Item->GetStatus()); }))
	]

	// Label
	+ SHorizontalBox::Slot()
	.AutoWidth()
	.VAlign(VAlign_Center)
	.Padding(4.f, 0.f, 0.f, 0.f)
	[
		SNew(STextBlock)
		.Text(Label)
		.Font(Font)
		// Context-excluded rows read subdued like no-content rows, matching the row's IsValid-driven disable.
		.ColorAndOpacity_Lambda([Item]() { return ModularTestRunnerUICore::HasRunnableContent(Item) && Item->IsValid() ? FSlateColor::UseForeground() : FSlateColor::UseSubduedForeground(); })
		.HighlightText_Lambda([this]() { return TextFilter ? TextFilter->GetRawFilterText() : FText::GetEmpty(); })
	];

	// Tag chips
	if (bHasTagChips)
	{
		const TSharedRef<SHorizontalBox> ChipBox = SNew(SHorizontalBox);

		for (const FString& Token : Tokens)
		{
			ChipBox->AddSlot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(2.f, 0.f, 0.f, 0.f)
			[
				SNew(SBorder)
				.BorderImage(FModularTestRunnerStyle::Get().GetBrush("ModularTestRunner.TagChip"))
				.Padding(FMargin(4.f, 1.f, 4.f, 1.f))
				[
					SNew(STextBlock)
					.Text(FText::FromString(Token))
					.TextStyle(&FModularTestRunnerStyle::Get().GetWidgetStyle<FTextBlockStyle>("ModularTestRunner.TagChipText"))
				]
			];
		}

		NameBox->AddSlot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(4.f, 0.f, 0.f, 0.f)
		[
			ChipBox
		];
	}

	// Mount status suffix
	NameBox->AddSlot()
	.AutoWidth()
	.VAlign(VAlign_Center)
	.Padding(8.f, 0.f, 0.f, 0.f)
	[
		SNew(STextBlock)
		.Text_Lambda([Item]() { return ModularTestRunnerUICore::GetPluginStatusSuffix(Item); })
		.ColorAndOpacity(FSlateColor::UseSubduedForeground())
	];

	// Only test and suite rows carry an identity the live status names, so a plugin row never carries the live marker.
	TAttribute<EVisibility> LiveRowVisibility;
	if (Item->GetType() == FTestItemBase::EItemType::Test)
	{
		const FString RegisteredPath = ModularTestRunnerUICore::MakeRegisteredTestPath(Item);
		LiveRowVisibility = TAttribute<EVisibility>::CreateLambda([this, RegisteredPath]() { return GetLiveTestRowVisibility(RegisteredPath); });
	}
	else if (Item->GetType() == FTestItemBase::EItemType::Suite)
	{
		const FString SuiteDisplayName = Item->GetDisplayName();
		LiveRowVisibility = TAttribute<EVisibility>::CreateLambda([this, SuiteDisplayName]() { return GetLiveSuiteRowVisibility(SuiteDisplayName); });
	}

	if (LiveRowVisibility.IsBound())
	{
		NameBox->AddSlot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(8.f, 0.f, 0.f, 0.f)
		[
			SNew(SThrobber)
			.Visibility(LiveRowVisibility)
		];

		NameBox->AddSlot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(4.f, 0.f, 0.f, 0.f)
		[
			SNew(STextBlock)
			.Visibility(LiveRowVisibility)
			.Text(this, &SModularTestRunnerWindow::GetLiveRowElapsedText)
			.ColorAndOpacity(FSlateColor::UseSubduedForeground())
		];
	}

	return SNew(ModularTestRunnerWindow::Private::SModularTestRunnerRow, OwnerTable)
	.CheckboxContent(CheckboxWidget)
	.NameContent(NameBox)
	.ToolTipText_Lambda([Item]() { return ModularTestRunnerUICore::GetItemAvailabilityToolTip(Item); })
	.IsEnabled_Lambda([this, Item]() { return Item->IsValid() && !ViewModel->IsMountInFlight(); });
}

TSharedRef<SWidget> SModularTestRunnerWindow::BuildRunButton()
{
	return SNew( SButton )
	.ToolTipText_Lambda([this]() { return IsInMountMode() ? LOCTEXT("MountSelectionTip", "Mount the selected plugins") : LOCTEXT("OpenRunConfigTip", "Configure and run the checked tests; a run already in flight queues this one. Stop lives on the run's own tab."); })
	.OnClicked(this, &SModularTestRunnerWindow::OnClickRunButton)
	.IsEnabled(this, &SModularTestRunnerWindow::IsRunButtonEnabled)
	[
		SNew(SHorizontalBox)

		// Play icon
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		[
			SNew(SImage)
			.Image(this, &SModularTestRunnerWindow::GetRunAutomationIcon)
			.ColorAndOpacity(this, &SModularTestRunnerWindow::GetRunAutomationIconColor)
		]

		// Test count
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(6.f, 0.f, 0.f, 0.f)
		[
			SNew(STextBlock)
			.Text(this, &SModularTestRunnerWindow::GetRunButtonLabel)
			.ColorAndOpacity(FSlateColor::UseForeground())
		]
	];
}

TSharedRef<SWidget> SModularTestRunnerWindow::BuildRefreshButton() const
{
	return SNew(SButton)
	.ToolTipText(LOCTEXT("RefreshTip", "Refresh tests list"))
	.OnClicked_Lambda([this]()
	{
		ViewModel->Refresh();
		return FReply::Handled();
	})
	.IsEnabled_Lambda([this]() { return !ViewModel->IsRunning() && !ViewModel->IsMountInFlight(); })
	[
		SNew(SHorizontalBox)

		// refresh icon
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		[
			SNew(SImage)
			.Image(FModularTestRunnerStyle::Get().GetBrush(TEXT("ModularTestRunner.RefreshTests")))
			.ColorAndOpacity(FSlateColor::UseForeground())
		]

		// label
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(6.f, 0.f, 0.f, 0.f)
		[
			SNew(STextBlock)
			.Text(LOCTEXT("RefreshTests", "Refresh"))
		]
	];
}

TSharedRef<SWidget> SModularTestRunnerWindow::BuildResolveButton()
{
	// The combo's default button style is the dark input look; the plain Button style matches the neighbouring buttons.
	return SAssignNew(ResolveComboButton, SComboButton)
		.ButtonStyle(&FAppStyle::Get().GetWidgetStyle<FButtonStyle>("Button"))
		.VAlign(VAlign_Center)
		.ToolTipText(LOCTEXT("ResolveTooltip", "Resolve and discover tests for a plugin that was not automatically found"))
		.IsEnabled_Lambda([this]() { return !ViewModel->IsDispatchBusy() && !ViewModel->IsMountInFlight(); })
		.OnGetMenuContent(this, &SModularTestRunnerWindow::BuildResolveMenuContent)
		.ButtonContent()
		[
			SNew(STextBlock)
			.Text(LOCTEXT("ResolveButton", "Resolve"))
		];
}

TSharedRef<SWidget> SModularTestRunnerWindow::BuildResolveMenuContent()
{
	const TSharedRef<SVerticalBox> Content = SNew(SVerticalBox)

		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(4.f)
		[
			SNew(SBox)
			.MinDesiredWidth(420.f)
			[
				SAssignNew(ResolveTextBox, SEditableTextBox)
				.HintText(LOCTEXT("ResolveHint", "Plugin to resolve, e.g. /example.com/Project"))
				.OnTextCommitted_Lambda([this](const FText& Text, ETextCommit::Type CommitType)
				{
					if (CommitType == ETextCommit::OnEnter)
					{
						ResolveExternal(Text.ToString());
					}
				})
			]
		];

	for (const FString& RecentRef : ModularTestRunnerWindow::Private::LoadRecentExternalRefs())
	{
		Content->AddSlot()
		.AutoHeight()
		[
			SNew(SButton)
			.ButtonStyle(FAppStyle::Get(), "SimpleButton")
			.HAlign(HAlign_Left)
			.ToolTipText(FText::FromString(RecentRef))
			.OnClicked_Lambda([this, RecentRef]()
			{
				ResolveExternal(RecentRef);
				return FReply::Handled();
			})
			[
				SNew(STextBlock)
				.Text(FText::FromString(RecentRef))
			]
		];
	}

	// The combo applies its own focus reply after opening, which would otherwise land on the content rather than the text box.
	// This runs while the menu is being built, before the combo reads its focus target.
	if (ResolveComboButton.IsValid())
	{
		ResolveComboButton->SetMenuContentWidgetToFocus(ResolveTextBox);
	}

	return Content;
}

void SModularTestRunnerWindow::ResolveExternal(const FString& UnresolvedRef)
{
	const FString TrimmedRef = UnresolvedRef.TrimStartAndEnd();
	if (TrimmedRef.IsEmpty())
	{
		return;
	}

	if (ResolveComboButton.IsValid())
	{
		ResolveComboButton->SetIsOpen(false);
	}

	// Only a ref that actually started discovery is remembered, so refused attempts don't push real entries out of the list.
	if (ViewModel->DiscoverExternal(TrimmedRef))
	{
		ModularTestRunnerWindow::Private::RememberExternalRef(TrimmedRef);
	}
}

TSharedRef<SWidget> SModularTestRunnerWindow::BuildWorkersButton() const
{
	return SNew(SButton)
		.VAlign(VAlign_Center)
		.ToolTipText(LOCTEXT("WorkersButtonTooltip", "Show live warm-pool workers: role, status, PID, and kill"))
		.OnClicked_Lambda([this]()
		{
			if (RunTabs.IsValid())
			{
				RunTabs->OpenWorkersTab();
			}

			return FReply::Handled();
		})
		[
			SNew(STextBlock)
			.Text(LOCTEXT("WorkersButton", "Workers"))
		];
}

TSharedRef<SWidget> SModularTestRunnerWindow::BuildResolutionPreferenceComboBox()
{
	using namespace ModularTestRunnerWindow::Private;

	ResolutionPreferenceOptions.Reset();
	ResolutionPreferenceOptions.Add(MakeShared<EModularTestResolutionPreference>(EModularTestResolutionPreference::Local));
	ResolutionPreferenceOptions.Add(MakeShared<EModularTestResolutionPreference>(EModularTestResolutionPreference::Remote));

	return SNew(SComboBox<TSharedPtr<EModularTestResolutionPreference>>)
		.OptionsSource(&ResolutionPreferenceOptions)
		.ToolTipText(LOCTEXT("ResolutionPreferenceTooltip", "Whether to prefer resolving test data locally (eg, via source control) or remotely (eg, via CDN download)"))
		.IsEnabled_Lambda([this]() { return !ViewModel->IsRunning() && !ViewModel->IsDispatchBusy() && !ViewModel->IsMountInFlight(); })
		.OnGenerateWidget_Lambda([](TSharedPtr<EModularTestResolutionPreference> InPreference)
		{
			return SNew(STextBlock)
				.Text(GetResolutionPreferenceDisplayText(*InPreference));
		})
		.OnSelectionChanged_Lambda([this](TSharedPtr<EModularTestResolutionPreference> InPreference, ESelectInfo::Type)
		{
			if (InPreference.IsValid())
			{
				ViewModel->SetResolutionPreference(*InPreference);
			}
		})
		.Content()
		[
			SNew(STextBlock)
			.Text_Lambda([this]() { return GetResolutionPreferenceDisplayText(ViewModel->GetResolutionPreference()); })
		];
}

TSharedRef<SWidget> SModularTestRunnerWindow::BuildTagsInsertDropdown()
{
	return SNew(SComboButton)
		.ToolTipText(LOCTEXT("TagsInsertTooltip", "Insert a discovered tag into the tags filter (appended with AND)"))
		.OnGetMenuContent_Lambda([this]() -> TSharedRef<SWidget>
		{
			const TArray<FString> DistinctTags = ModularTestRunnerUICore::CollectDistinctTags(ViewModel->GetRootItems());

			FMenuBuilder MenuBuilder(/*bShouldCloseAfterMenuSelection*/ true, nullptr);

			MenuBuilder.BeginSection("ModularTestRunnerTagsInsert", LOCTEXT("TagsInsertHeading", "Discovered tags"));

			for (const FString& Tag : DistinctTags)
			{
				MenuBuilder.AddMenuEntry(
					FText::FromString(Tag),
					FText::GetEmpty(),
					FSlateIcon(),
					FUIAction(FExecuteAction::CreateLambda([this, Tag]()
					{
						if (!TagsSearchBox.IsValid())
						{
							return;
						}

						FString Expression = TagsSearchBox->GetText().ToString();
						if (!Expression.IsEmpty())
						{
							Expression += TEXT(" ");
						}

						Expression += Tag;

						const FText NewText = FText::FromString(Expression);
						TagsSearchBox->SetText(NewText);
						OnTagsFilterTextChanged(NewText);
					})));
			}

			MenuBuilder.EndSection();

			return MenuBuilder.MakeWidget();
		})
		.ButtonContent()
		[
			SNew(STextBlock)
			.Text(LOCTEXT("TagsInsertLabel", "Tags"))
		];
}

TSharedRef<SWidget> SModularTestRunnerWindow::BuildLiveStatusRow() const
{
	return SNew(SBorder)
	.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
	.Padding(FMargin(4.f, 2.f))
	.Visibility(this, &SModularTestRunnerWindow::GetLiveStatusRowVisibility)
	[
		SNew(SVerticalBox)

		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SNew(SHorizontalBox)

			+ SHorizontalBox::Slot()
			.FillWidth(1.f)
			.VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Text(this, &SModularTestRunnerWindow::GetLiveStatusHeadline)
			]

			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(8.f, 0.f, 0.f, 0.f)
			[
				SNew(SBox)
				.WidthOverride(160.f)
				.Visibility(this, &SModularTestRunnerWindow::GetLiveStatusBudgetVisibility)
				[
					SNew(SProgressBar)
					.Percent(this, &SModularTestRunnerWindow::GetLiveStatusBudgetFraction)
					.FillColorAndOpacity(this, &SModularTestRunnerWindow::GetLiveStatusBudgetColor)
				]
			]
		]

		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SNew(STextBlock)
			.Text(this, &SModularTestRunnerWindow::GetLiveStatusDetailText)
			.ColorAndOpacity(FSlateColor::UseSubduedForeground())
			.AutoWrapText(true)
			.Visibility(this, &SModularTestRunnerWindow::GetLiveStatusDetailVisibility)
		]
	];
}

EActiveTimerReturnType SModularTestRunnerWindow::RefreshLiveStatus(double InCurrentTime, float InDeltaTime)
{
	ApplyLiveStatusSnapshot(FModularTestRunner::GetLiveRunStatus());

	// Catches up a log refresh that was held back while the user had the log box focused.
	if (bLogTextStale && LogTextBox.IsValid() && !LogTextBox->HasKeyboardFocus())
	{
		UpdateMessageLogs();
	}

	return EActiveTimerReturnType::Continue;
}

void SModularTestRunnerWindow::ApplyLiveStatusSnapshot(const FModularTestLiveStatus& NewSnapshot)
{
	if (RunTabs.IsValid())
	{
		if (NewSnapshot.bRunning)
		{
			RunTabs->UpdateLiveProgress(NewSnapshot);
		}
		// While the viewmodel still reports a run, only an idle snapshot carrying the run clock freezes a tab that
		// saw its run: a clockless one is the executor having been dropped mid-run by a test re-registering the framework.
		// Once no viewmodel run is pending, even a tab still waiting on its dispatch freezes: a dispatch can lag the accept.
		else if (!ViewModel->IsRunning() || (RunTabs->HasLiveTabSeenRun() && NewSnapshot.RunStartSeconds > 0.0))
		{
			RunTabs->FreezeLiveTab();
		}
	}

	LiveStatusSnapshot = NewSnapshot;

	if (!LiveStatusSnapshot.bRunning)
	{
		bCancelRequested = false;
	}
}

FText SModularTestRunnerWindow::GetLiveStatusHeadline() const
{
	return FText::FromString(ModularTestRunnerUICore::BuildLiveStatusHeadline(LiveStatusSnapshot, FPlatformTime::Seconds(), bCancelRequested));
}

FText SModularTestRunnerWindow::GetLiveStatusDetailText() const
{
	return FText::FromString(LiveStatusSnapshot.DetailText);
}

EVisibility SModularTestRunnerWindow::GetLiveStatusRowVisibility() const
{
	if (!LiveStatusSnapshot.bRunning)
	{
		return EVisibility::Collapsed;
	}

	// The row carries command-line, Session Frontend, and off-tab runs; a run the active tab shows would render twice.
	return RunTabs.IsValid() && RunTabs->DoesActiveTabOwnLiveRun(LiveStatusSnapshot) ? EVisibility::Collapsed : EVisibility::Visible;
}

EVisibility SModularTestRunnerWindow::GetLiveStatusBudgetVisibility() const
{
	// The bar tracks the run count whenever it is not tracking a phase budget, so a live run always has a bar mode.
	return LiveStatusSnapshot.bRunning ? EVisibility::Visible : EVisibility::Collapsed;
}

EVisibility SModularTestRunnerWindow::GetLiveStatusDetailVisibility() const
{
	return LiveStatusSnapshot.DetailText.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible;
}

TOptional<float> SModularTestRunnerWindow::GetLiveStatusBudgetFraction() const
{
	const double NowSeconds = FPlatformTime::Seconds();

	if (ModularTestRunnerUICore::IsPhaseBudgetBarMode(LiveStatusSnapshot, NowSeconds))
	{
		return ModularTestRunnerUICore::ComputeBudgetFraction(LiveStatusSnapshot.PhaseStartSeconds, LiveStatusSnapshot.PhaseBudgetSeconds, NowSeconds);
	}

	return ModularTestRunnerUICore::ComputeRunFraction(LiveStatusSnapshot.CompletedTests, LiveStatusSnapshot.TotalTests);
}

FSlateColor SModularTestRunnerWindow::GetLiveStatusBudgetColor() const
{
	const double NowSeconds = FPlatformTime::Seconds();

	// Amber reads as "past a budget", so a bar tracking the run count must never borrow it.
	if (!ModularTestRunnerUICore::IsPhaseBudgetBarMode(LiveStatusSnapshot, NowSeconds))
	{
		return FStyleColors::Primary;
	}

	const bool bOverBudget = ModularTestRunnerUICore::IsOverBudget(LiveStatusSnapshot.PhaseStartSeconds, LiveStatusSnapshot.PhaseBudgetSeconds, NowSeconds);

	return bOverBudget ? FStyleColors::Warning : FStyleColors::Primary;
}

EVisibility SModularTestRunnerWindow::GetLiveTestRowVisibility(const FString& ItemRegisteredPath) const
{
	return ModularTestRunnerUICore::IsLiveTestRow(LiveStatusSnapshot, ItemRegisteredPath) ? EVisibility::Visible : EVisibility::Collapsed;
}

EVisibility SModularTestRunnerWindow::GetLiveSuiteRowVisibility(const FString& SuiteDisplayName) const
{
	return ModularTestRunnerUICore::IsLiveSuiteRow(LiveStatusSnapshot, SuiteDisplayName) ? EVisibility::Visible : EVisibility::Collapsed;
}

FText SModularTestRunnerWindow::GetLiveRowElapsedText() const
{
	return FText::FromString(ModularTestRunnerUICore::FormatLiveRowElapsed(LiveStatusSnapshot.PhaseDisplayName, LiveStatusSnapshot.PhaseStartSeconds, FPlatformTime::Seconds()));
}

FText SModularTestRunnerWindow::OnGetCheckedTestsCount() const
{
	return FText::AsNumber(ViewModel->GetCheckedTestItemsCount());
}

bool SModularTestRunnerWindow::IsInMountMode() const
{
	if (!TreeView.IsValid())
	{
		return false;
	}

	const ModularTestRunnerUICore::FRunButtonMode Mode = ModularTestRunnerUICore::ComputeRunButtonMode(TreeView->GetSelectedItems());

	return Mode.bMountMode;
}

FText SModularTestRunnerWindow::GetRunButtonLabel() const
{
	if (IsInMountMode())
	{
		return FText::Format(LOCTEXT("MountSelectionCount", "Mount ({0})"), FText::AsNumber(ModularTestRunnerUICore::ComputeRunButtonMode(TreeView->GetSelectedItems()).SelectedMountableCount));
	}

	if (ViewModel->IsRunning())
	{
		return LOCTEXT("QueueRunButton", "Queue...");
	}

	return OnGetCheckedTestsCount();
}

bool SModularTestRunnerWindow::IsRunButtonEnabled() const
{
	if (IsInMountMode())
	{
		return !ViewModel->IsMountInFlight();
	}

	return ViewModel->CanRun() || ViewModel->CanQueueRun();
}

FText SModularTestRunnerWindow::OnGetLogMessageTitle() const
{
	return SelectedItem.IsValid()
		?  FText::Format(LOCTEXT("MessageLogTitle", "Result: {0}"), FText::FromString(SelectedItem->GetDisplayName())) : LOCTEXT("MessageLogBarTitle", "Log");
}

void SModularTestRunnerWindow::SetCheckStateForAllItems(bool bCheckAllItems)
{
	if (ViewModel)
	{
		// Checking is scoped to the active filters so hidden tests never get armed; unchecking is a global reset.
		for (const TSharedPtr<FTestItemBase>& RootItem : ViewModel->GetRootItems())
		{
			SetCheckState(RootItem, bCheckAllItems, /*bIsCascade=*/false, /*bRespectFilters=*/bCheckAllItems);
		}
	}
}

TOptional<ECheckBoxState> SModularTestRunnerWindow::ComputeFilteredAllItemsCheckState() const
{
	const TFunction<bool(const TSharedPtr<FTestItemBase>&)> PassesFilter = [this](const TSharedPtr<FTestItemBase>& Item) { return IsItemVisibleForScope(Item); };

	return ModularTestRunnerUICore::ComputeAllItemsCheckState(ViewModel->GetRootItems(), PassesFilter);
}

ECheckBoxState SModularTestRunnerWindow::GetAllItemsCheckState() const
{
	return ComputeFilteredAllItemsCheckState().Get(ECheckBoxState::Unchecked);
}

void SModularTestRunnerWindow::OnAllItemsCheckStateChanged(ECheckBoxState)
{
	// Slate collapses a partial-state click to Unchecked; a partial scope must arm, not clear.
	SetCheckStateForAllItems(GetAllItemsCheckState() != ECheckBoxState::Checked);
}

EVisibility SModularTestRunnerWindow::GetDetailsPanelVisibility() const
{
	return bDetailsPanelVisible ? EVisibility::Visible : EVisibility::Collapsed;
}

FReply SModularTestRunnerWindow::OnLogBarClicked()
{
	bLogPanelExpanded = !bLogPanelExpanded;

	return FReply::Handled();
}

EVisibility SModularTestRunnerWindow::GetLogContentVisibility() const
{
	return bLogPanelExpanded ? EVisibility::Visible : EVisibility::Collapsed;
}

SSplitter::ESizeRule SModularTestRunnerWindow::GetLogPanelSizeRule() const
{
	return bLogPanelExpanded ? SSplitter::FractionOfParent : SSplitter::SizeToContent;
}

const FSlateBrush* SModularTestRunnerWindow::GetLogBarArrowBrush() const
{
	return FAppStyle::GetBrush(bLogPanelExpanded ? "TreeArrow_Expanded" : "TreeArrow_Collapsed");
}

ECheckBoxState SModularTestRunnerWindow::GetDetailsToggleCheckState() const
{
	return bDetailsPanelVisible ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
}

void SModularTestRunnerWindow::OnDetailsToggleCheckStateChanged(ECheckBoxState)
{
	ToggleDetailsPanel();
}

void SModularTestRunnerWindow::ToggleDetailsPanel()
{
	bDetailsPanelVisible = !bDetailsPanelVisible;

	ModularTestRunnerWindow::Private::SaveDetailsPanelVisibleToConfig(bDetailsPanelVisible);
}

void SModularTestRunnerWindow::UpdateMessageLogs(bool bIgnoreFocus)
{
	MessageLogs = SelectedItem.IsValid() ? SelectedItem->GetMessageLogs() : TArray<TSharedRef<FTestLogMessage>>();

	if (LogTextBox.IsValid())
	{
		// Setting text on a focused box clears the user's selection and jumps the caret to the end, so hold the refresh until focus leaves.
		// A new selection replaces the content outright, so it cannot wait: the focus is about to leave the box anyway.
		bLogTextStale = !bIgnoreFocus && LogTextBox->HasKeyboardFocus();
		if (bLogTextStale)
		{
			return;
		}

		// Each line is its own run: the rich text parser does not match a tag across a newline, and message text is escaped so tracebacks like "<module>" stay literal.
		FString LogMarkup;
		int32 LineIndex = 0;
		LastLogLine = FTextLocation(0, 0);
		for (const TSharedRef<FTestLogMessage>& Message : MessageLogs)
		{
			const FStringView StyleName = Message->Type == EAutomationEventType::Error ? TEXTVIEW("ModularTestRunner.LogError")
				: Message->Type == EAutomationEventType::Warning ? TEXTVIEW("ModularTestRunner.LogWarning") : FStringView();

			TArray<FString> Lines;
			Message->Text.ParseIntoArrayLines(Lines, /*bCullEmpty*/ false);
			for (FString& Line : Lines)
			{
				if (!LogMarkup.IsEmpty())
				{
					LogMarkup += LINE_TERMINATOR;
				}

				// Scrolling to the last line's end, not its start, brings the final wrapped row into view.
				LastLogLine = FTextLocation(LineIndex++, Line.Len());

				// The ampersand goes first so the entities added below are not escaped again.
				Line.ReplaceInline(TEXT("&"), TEXT("&amp;"));
				Line.ReplaceInline(TEXT("<"), TEXT("&lt;"));
				Line.ReplaceInline(TEXT(">"), TEXT("&gt;"));
				Line.ReplaceInline(TEXT("\""), TEXT("&quot;"));

				if (!StyleName.IsEmpty() && !Line.IsEmpty())
				{
					LogMarkup += TEXT("<");
					LogMarkup += StyleName;
					LogMarkup += TEXT(">");
					LogMarkup += Line;
					LogMarkup += TEXT("</>");
				}
				else
				{
					LogMarkup += Line;
				}
			}
		}

		// Re-setting identical text would reset the user's selection and caret on every data refresh.
		if (!LogTextBox->GetText().ToString().Equals(LogMarkup, ESearchCase::CaseSensitive))
		{
			LogTextBox->SetText(FText::FromString(MoveTemp(LogMarkup)));
		}

		// Held with the refresh, so a scroll requested while the box was focused still lands once the text catches up.
		if (bLogScrollToEndPending)
		{
			bLogScrollToEndPending = false;
			LogTextBox->ScrollTo(LastLogLine);
		}
	}
}

bool SModularTestRunnerWindow::DoesItemPassesFilters(const FTestItemPtr& Item) const
{
	if (const bool* Found = FilteredItems.Find(Item))
	{
		return Found != nullptr ? *Found : false;
	}

	return false;
}

// An unbuilt filter map means show-all: nothing has been filtered yet, so every item is still in scope.
bool SModularTestRunnerWindow::IsItemVisibleForScope(const TSharedPtr<FTestItemBase>& Item) const
{
	return FilteredItems.IsEmpty() || DoesItemPassesFilters(Item);
}

void SModularTestRunnerWindow::OnGetChildren(FTestItemPtr Item, TArray<FTestItemPtr>& OutChildren)
{
	if (Item)
	{
		for (const FTestItemPtr& Child : Item->GetChildren())
		{
			if (DoesItemPassesFilters(Child))
			{
				OutChildren.Add(Child);
			}
		}
	}
}

void SModularTestRunnerWindow::OnSelectionChanged(FTestItemPtr Item, ESelectInfo::Type)
{
	SelectedItem = Item;

	// ReselectRebuiltItem swaps the selection under the same logical item; OnDataChanged refreshes the log itself, honouring focus and the tail position.
	if (bReselectingRebuiltItem)
	{
		return;
	}

	if (LogTextBox)
	{
		bLogScrollToEndPending = true;
		UpdateMessageLogs(/*bIgnoreFocus*/ true);

		// A new selection replaces what the panel is about, so its open state tracks this item's own content.
		bLogPanelExpanded = ModularTestRunnerUICore::ShouldAutoExpandLogPanel(MessageLogs);
	}
	if (Item && DetailsView)
	{
		DetailsView->SetObject(ViewModel->GetDetailsObject(Item));
	}
}

void SModularTestRunnerWindow::OnItemDoubleClicked(FTestItemPtr Item)
{
	if (!Item.IsValid())
	{
		return;
	}

	if (Item->GetType() == FTestItemBase::EItemType::Plugin && static_cast<FPluginItem&>(*Item).CanMount())
	{
		// A mount that cannot succeed in this process falls through to expansion; the row and details carry the reason.
		if (static_cast<FPluginItem&>(*Item).GetLoadability() == EPluginLoadability::MountNow)
		{
			ViewModel->MountPlugin(Item);
			return;
		}
	}

	// A bound double-click delegate marks every row handled and suppresses STableRow's default
	// ToggleExpansion, so expansion must be reproduced here for rows the handler does not consume.
	if (TreeView.IsValid())
	{
		TreeView->SetItemExpansion(Item, !TreeView->IsItemExpanded(Item));
	}
}

void SModularTestRunnerWindow::OnMountRequested(const TArray<FTestItemPtr>& Items) const
{
	ViewModel->MountPlugins(Items);
}

void SModularTestRunnerWindow::OnUnmountRequested(const TArray<FTestItemPtr>& Items) const
{
	ViewModel->UnmountPlugins(Items);
}

ECheckBoxState SModularTestRunnerWindow::GetCheckState(FTestItemPtr Item) const
{
	return Item ? Item->GetCheckState() : ECheckBoxState::Undetermined;
}

void SModularTestRunnerWindow::SetCheckState(const FTestItemPtr& Item, bool bChecked, bool bIsCascade, bool bRespectFilters) const
{
	ModularTestRunnerUICore::ApplyCheckCascade(Item, bChecked, bIsCascade, bRespectFilters, [this](const FTestItemPtr& CandidateItem) { return DoesItemPassesFilters(CandidateItem); });
}

void SModularTestRunnerWindow::OnCheckStateChanged(ECheckBoxState NewState, FTestItemPtr Item)
{
	if (Item)
	{
		const bool bWantChecked = Item->GetCheckState() != ECheckBoxState::Checked;

		SetCheckState(Item, bWantChecked);
		TreeView->RequestTreeRefresh();
	}
}

void SModularTestRunnerWindow::OnDataChanged()
{
	// Rebuilds replace every item, so expansion must be re-applied from the live state, not stale defaults.
	if (TreeView.IsValid() && bHasLoadedExpandedKeys)
	{
		ExpandedKeys = GetExpansionKeys();
	}

	if (TreeView.IsValid())
	{
		TreeView->RequestTreeRefresh();
	}

	ReselectRebuiltItem();

	if (LogTextBox.IsValid())
	{
		// Tail the log while the user is at the end; never yank them away from history they scrolled up to read.
		const bool bWasAtEnd = LogScrollBar->DistanceFromBottom() <= UE_KINDA_SMALL_NUMBER;

		bLogScrollToEndPending |= bWasAtEnd;
		UpdateMessageLogs();

		if (!bLogPanelExpanded && ModularTestRunnerUICore::ShouldAutoExpandLogPanel(MessageLogs))
		{
			bLogPanelExpanded = true;
		}
	}

	UpdateFilters();
}

void SModularTestRunnerWindow::ReselectRebuiltItem()
{
	if (!SelectedItem.IsValid())
	{
		return;
	}

	// Rebuilds replace every item, leaving the selection pointing at a discarded copy with pre-rebuild details.
	const FTestItemPtr Replacement = ModularTestRunnerUICore::FindItemByPathKey(ViewModel->GetRootItems(), SelectedItem->GetPathKey());
	if (Replacement == SelectedItem)
	{
		return;
	}

	if (!Replacement.IsValid())
	{
		SelectedItem.Reset();

		if (TreeView.IsValid())
		{
			TGuardValue<bool> ReselectGuard(bReselectingRebuiltItem, true);
			TreeView->ClearSelection();
		}

		if (DetailsView.IsValid())
		{
			DetailsView->SetObject(nullptr);
		}

		return;
	}

	// Selection callbacks fired by ClearSelection/SetItemSelection rewrite SelectedItem; assign after them.
	if (TreeView.IsValid())
	{
		TGuardValue<bool> ReselectGuard(bReselectingRebuiltItem, true);
		TreeView->ClearSelection();
		TreeView->SetItemSelection(Replacement, true, ESelectInfo::Direct);
	}

	SelectedItem = Replacement;

	if (DetailsView.IsValid())
	{
		DetailsView->SetObject(ViewModel->GetDetailsObject(SelectedItem));
	}
}

FReply SModularTestRunnerWindow::OnClickRunButton()
{
	if (IsInMountMode())
	{
		ViewModel->MountPlugins(TreeView->GetSelectedItems());
		return FReply::Handled();
	}

	// The button only ever plays; stopping lives on the run's own tab, and an accept while live queues.
	OpenRunConfigDialog();
	return FReply::Handled();
}

void SModularTestRunnerWindow::HandleRerunRequested(const ModularTestRunnerUICore::FRunManifest& Manifest, const FModularTestRunTabConfig& Config)
{
	if (ViewModel.IsValid())
	{
		// A re-dispatch inside the poll gap would otherwise inherit the cancelled run's flag for its whole duration.
		bCancelRequested = false;

		ViewModel->RerunManifest(Manifest, Config.RunCount);
	}
}

bool SModularTestRunnerWindow::CanRerunNow() const
{
	return ViewModel.IsValid() && !ViewModel->IsRunning() && !FModularTestRunner::IsDiscovering();
}

void SModularTestRunnerWindow::RequestCancelRun()
{
	// Covers any snapshot that still reports a run after the request, not a progress state this window gets to paint.
	bCancelRequested = true;
	ViewModel->CancelTests();
}

void SModularTestRunnerWindow::OpenRunConfigDialog()
{
	if (RunTabs.IsValid())
	{
		RunTabs->OpenRunConfigTab();
	}
}

TSharedRef<SWidget> SModularTestRunnerWindow::BuildRunConfigContent()
{
	return SNew(SModularTestRunConfigDialog)
		.ViewModel(ViewModel)
		.OnRunRequested(this, &SModularTestRunnerWindow::HandleRunConfigAccepted)
		.OnCancelRequested(this, &SModularTestRunnerWindow::CloseRunConfigDialog);
}

void SModularTestRunnerWindow::CloseRunConfigDialog()
{
	if (RunTabs.IsValid())
	{
		RunTabs->CloseRunConfigTab();
	}
}

void SModularTestRunnerWindow::HandleRunConfigAccepted()
{
	CloseRunConfigDialog();

	// An enqueue must leave a cancel in flight painted, so only a dispatch that actually starts clears the flag.
	const bool bWasRunning = ViewModel->IsRunning();

	// A refused accept broadcasts nothing, so neither a live nor a queued tab appears.
	ViewModel->RunCheckedTests();

	if (!bWasRunning && ViewModel->IsRunning())
	{
		bCancelRequested = false;
	}
}

FModularTestRunTabConfig SModularTestRunnerWindow::BuildTabConfigForManifest(const ModularTestRunnerUICore::FRunManifest& Manifest) const
{
	// Suite setups and teardowns count as tests: they dispatch, run, take time and can fail like any other.
	int32 DispatchedRowCount = 0;
	for (const ModularTestRunnerUICore::FRunManifestRow& Row : Manifest.Rows)
	{
		if (Row.Dispatch == ModularTestRunnerUICore::ERunManifestDispatch::Dispatched)
		{
			++DispatchedRowCount;
		}
	}

	FModularTestRunTabConfig TabConfig;
	TabConfig.CheckedTestCount = DispatchedRowCount;
	TabConfig.RunCount = Manifest.RunCount;
	TabConfig.Backend = ViewModel->GetBackend();

	return TabConfig;
}

void SModularTestRunnerWindow::HandleRunDispatched(const ModularTestRunnerUICore::FRunManifest& Manifest)
{
	if (!RunTabs.IsValid())
	{
		return;
	}

	RunTabs->AddRunTab(BuildTabConfigForManifest(Manifest), Manifest);
}

void SModularTestRunnerWindow::HandleRunQueued(const ModularTestRunnerUICore::FRunManifest& Manifest)
{
	if (!RunTabs.IsValid())
	{
		return;
	}

	RunTabs->AddQueuedTab(BuildTabConfigForManifest(Manifest), Manifest);
}

void SModularTestRunnerWindow::HandleDequeueRequested(int32 QueueId)
{
	if (ViewModel.IsValid())
	{
		ViewModel->DequeueRun(QueueId);
	}
}

void SModularTestRunnerWindow::HandleQueuedRunRefused(int32 QueueId)
{
	if (RunTabs.IsValid())
	{
		RunTabs->FreezeQueuedTabNeverStarted(QueueId);
	}
}

void SModularTestRunnerWindow::HandleRunTestStateChanged(const ModularTestRunnerUICore::FRunTestState& State)
{
	if (RunTabs.IsValid())
	{
		RunTabs->RouteTestState(State);
	}
}

void SModularTestRunnerWindow::HandleRunPhaseEvent(const FModularTestPhaseEvent& Event)
{
	if (RunTabs.IsValid())
	{
		RunTabs->RoutePhaseEvent(Event);
	}
}

void SModularTestRunnerWindow::OnRunStateChanged() const
{
	if (TreeView.IsValid())
	{
		TreeView->RequestTreeRefresh();
	}
}

void SModularTestRunnerWindow::OnFilterTextChanged(const FText& InText)
{
	if (TextFilter)
	{
		if (TextFilter->GetRawFilterText().IsEmpty() && !InText.IsEmpty())
		{
			ExpandedKeys = GetExpansionKeys();
		}
		TextFilter->SetRawFilterText(InText);
	}
	OnFilterChanged();
}

void SModularTestRunnerWindow::OnTagsFilterTextChanged(const FText& InText)
{
	if (TagsTextFilter)
	{
		if (TagsTextFilter->GetRawFilterText().IsEmpty() && !InText.IsEmpty())
		{
			ExpandedKeys = GetExpansionKeys();
		}
		TagsTextFilter->SetRawFilterText(InText);
	}

	OnFilterChanged();
}

void SModularTestRunnerWindow::UpdateFilters()
{
	ModularTestRunnerUICore::FFilteredItemsBuilder Builder(FilterCollection, TextFilter, TagsTextFilter);
	Builder.Build(ViewModel->GetRootItems());

	FilteredItems = Builder.FilteredItems;
	FilteredRootItems.Empty();

	// The counts cache reads visibility through a functor over this map, so the rebuild has to invalidate it by hand.
	ViewModel->InvalidateRunConfigCounts();
	
	for (const TSharedPtr<FTestItemBase>& Item : ViewModel->GetRootItems())
	{
		if (DoesItemPassesFilters(Item))
		{
			FilteredRootItems.Add(Item);
		}
	}

	if (TextFilter && TreeView)
	{
		if (!bHasLoadedExpandedKeys)
		{
			ModularTestRunnerWindow::Private::LoadExpansionStateFromConfig(ExpandedKeys);
			bHasLoadedExpandedKeys = true;
		}
		if ((TextFilter && !TextFilter->GetRawFilterText().IsEmpty()) || (TagsTextFilter && !TagsTextFilter->GetRawFilterText().IsEmpty()))
		{
			for (const TTuple<TSharedPtr<FTestItemBase>, bool>& Item : FilteredItems)
			{
				TreeView->SetItemExpansion(Item.Key, DoesItemPassesFilters(Item.Key));
			}
		}
		else
		{
			SetExpansionFromKeys(ViewModel->GetRootItems(), ExpandedKeys);
		}
	}
}

void SModularTestRunnerWindow::OnFilterChanged()
{
	if (TreeView)
	{
		TreeView->ClearExpandedItems();
		TreeView->RequestTreeRefresh();
	}

	UpdateFilters();
}

TSet<FName> SModularTestRunnerWindow::GetExpansionKeys() const
{
	if ((TextFilter && !TextFilter->GetRawFilterText().IsEmpty()) || (TagsTextFilter && !TagsTextFilter->GetRawFilterText().IsEmpty()))
	{
		return ExpandedKeys;
	}

	TSet<FName> Keys;
	if (TreeView)
	{
		TSet<FTestItemPtr> ExpandedItems;
		TreeView->GetExpandedItems(ExpandedItems);
		for (const FTestItemPtr& Item : ExpandedItems)
		{
			if (Item.IsValid())
			{
				Keys.Add(Item->GetPathKey());
			}
		}
	}
	return Keys;
}

void SModularTestRunnerWindow::SetExpansionFromKeys(const TArray<TSharedPtr<FTestItemBase>>& Items, const TSet<FName>& Keys)
{
	if (TreeView)
	{
		for (const FTestItemPtr& Item : Items)
		{
			if (Item.IsValid())
			{
				if (!Item->GetChildren().IsEmpty())
				{
					// Origin groups open by default so their plugins are never hidden behind a collapsed header.
					const bool bExpanded = Item->GetType() == FTestItemBase::Group || Keys.Contains(Item->GetPathKey());
					TreeView->SetItemExpansion(Item, bExpanded);
				}

				SetExpansionFromKeys(Item->GetChildren(), Keys);
			}
		}
	}
}

const FSlateBrush* SModularTestRunnerWindow::GetRunAutomationIcon() const
{
	if (!IsInMountMode() && ViewModel->IsRunning())
	{
		return FAppStyle::Get().GetBrush("Icons.Plus");
	}

	return FModularTestRunnerStyle::Get().GetBrush("ModularTestRunner.RunTests");
}

FSlateColor SModularTestRunnerWindow::GetRunAutomationIconColor() const
{
	// Mounting and queueing are not runs, so the icon stays untinted rather than promising a run the click will not start.
	if (IsInMountMode() || ViewModel->IsRunning())
	{
		return FSlateColor::UseForeground();
	}

	return FStyleColors::AccentGreen;
}

TSharedPtr<SWidget> SModularTestRunnerWindow::OnContextMenuOpening() const
{
	// An empty widget still opens as a menu; only an invalid pointer tells the view there is no menu to show.
	if (!TreeView.IsValid() || TreeView->GetNumItemsSelected() <= 0)
	{
		return nullptr;
	}

	TArray<FTestItemPtr> MountableSelection;
	for (const FTestItemPtr& Selected : TreeView->GetSelectedItems())
	{
		if (Selected.IsValid() && Selected->GetType() == FTestItemBase::Plugin && static_cast<FPluginItem&>(*Selected).CanMount()
			&& static_cast<FPluginItem&>(*Selected).GetLoadability() == EPluginLoadability::MountNow)
		{
			MountableSelection.Add(Selected);
		}
	}

	TArray<FTestItemPtr> UnmountableSelection;
	for (const FTestItemPtr& Selected : TreeView->GetSelectedItems())
	{
		if (Selected.IsValid() && Selected->GetType() == FTestItemBase::Plugin && static_cast<FPluginItem&>(*Selected).CanUnmount())
		{
			UnmountableSelection.Add(Selected);
		}
	}

	return FModularTestRunnerMenu::BuildMenuForItem(
		TreeView->GetSelectedItems()[0].ToSharedRef(),
		MountableSelection,
		FModularTestRunnerMenu::FOnMountPlugins::CreateSP(this, &SModularTestRunnerWindow::OnMountRequested),
		UnmountableSelection,
		FModularTestRunnerMenu::FOnUnmountPlugins::CreateSP(this, &SModularTestRunnerWindow::OnUnmountRequested));
}

#undef LOCTEXT_NAMESPACE

#endif // WITH_MODULAR_TEST_RUNNER
