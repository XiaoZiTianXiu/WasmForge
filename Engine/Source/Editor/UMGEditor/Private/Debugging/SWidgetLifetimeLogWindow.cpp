// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Debugging/SWidgetLifetimeLogWindow.h"

#include "DetailCategoryBuilder.h"
#include "DetailLayoutBuilder.h"
#include "DetailsViewArgs.h"
#include "Framework/Commands/UIAction.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "IDetailCustomization.h"
#include "IDetailsView.h"
#include "IStructureDetailsView.h"
#include "Misc/ConfigCacheIni.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorDelegates.h"
#include "PropertyEditorModule.h"
#include "PropertyHandle.h"
#include "Debugging/SWidgetLifetimeLogRow.h"
#include "Styling/AppStyle.h"
#include "Styling/CoreStyle.h"
#include "Textures/SlateIcon.h"
#include "UObject/StructOnScope.h"
#include "Debugging/WidgetLifetimeLogUI.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Input/SSpinBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SExpandableArea.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/Layout/SSplitter.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "SWidgetLifetimeLogWindow"

namespace UE::UMGEditor::WidgetLifetimeLogPrivate
{
	/** Rows retained by the window, so a long session cannot grow unbounded as the buffer evicts. */
	static const int32 MaxWindowRows = 8192;

	static const TCHAR* ConfigSection = TEXT("WidgetLifetimeLogWindow");

	/** Frame and ObjectId start hidden; the detail panel covers them. */
	static TArray<FName> DefaultHiddenColumns()
	{
		return { WidgetLifetimeLogCol::Frame, WidgetLifetimeLogCol::ObjectId };
	}

	/** Presents a logged event as a plain "Details" panel without per-property reset arrows. */
	class FEventDetailsCustomization : public IDetailCustomization
	{
	public:
		virtual void CustomizeDetails(IDetailLayoutBuilder& DetailBuilder) override
		{
			IDetailCategoryBuilder& Category = DetailBuilder.EditCategory(
				TEXT("UMGToolSet"), LOCTEXT("DetailsCategory", "Details"));

			TArray<TSharedRef<IPropertyHandle>> Properties;
			Category.GetDefaultProperties(Properties);
			for (const TSharedRef<IPropertyHandle>& Property : Properties)
			{
				Property->SetInstanceMetaData(TEXT("NoResetToDefault"), TEXT("true"));
			}
		}
	};
}

void SWidgetLifetimeLogWindow::Construct(const FArguments& InArgs)
{
	using namespace UE::UMGEditor;

	LoadViewConfig();

	// Invalidated rows exist only when capture is on, so the filter follows that option.
	EnabledTypes.Init(true, WidgetLifetimeLogUI::EventTypeCount);
	EnabledTypes[static_cast<int32>(EUMGWidgetLifetimeEventType::Invalidated)] = bCaptureInvalidations;

	SAssignNew(HeaderRow, SHeaderRow)
		.CanSelectGeneratedColumn(true)
		.OnHiddenColumnsListChanged(FSimpleDelegate::CreateSP(this, &SWidgetLifetimeLogWindow::OnHiddenColumnsChanged));

	HeaderRow->AddColumn(
		SHeaderRow::Column(WidgetLifetimeLogCol::Status)
		.DefaultLabel(FText::GetEmpty())
		.FixedWidth(18.0f));
	HeaderRow->AddColumn(
		SHeaderRow::Column(WidgetLifetimeLogCol::Seq)
		.DefaultLabel(LOCTEXT("ColSeq", "Seq"))
		.ManualWidth(60.0f)
		.SortMode(this, &SWidgetLifetimeLogWindow::GetSortModeForColumn, WidgetLifetimeLogCol::Seq)
		.OnSort(this, &SWidgetLifetimeLogWindow::OnColumnSort));
	HeaderRow->AddColumn(
		SHeaderRow::Column(WidgetLifetimeLogCol::Time)
		.DefaultLabel(LOCTEXT("ColTime", "Time"))
		.ManualWidth(70.0f)
		.SortMode(this, &SWidgetLifetimeLogWindow::GetSortModeForColumn, WidgetLifetimeLogCol::Time)
		.OnSort(this, &SWidgetLifetimeLogWindow::OnColumnSort));
	HeaderRow->AddColumn(
		SHeaderRow::Column(WidgetLifetimeLogCol::Type)
		.DefaultLabel(LOCTEXT("ColType", "Type"))
		.ManualWidth(100.0f)
		.SortMode(this, &SWidgetLifetimeLogWindow::GetSortModeForColumn, WidgetLifetimeLogCol::Type)
		.OnSort(this, &SWidgetLifetimeLogWindow::OnColumnSort));
	HeaderRow->AddColumn(
		SHeaderRow::Column(WidgetLifetimeLogCol::Player)
		.DefaultLabel(LOCTEXT("ColPlayer", "Player"))
		.ManualWidth(70.0f)
		.SortMode(this, &SWidgetLifetimeLogWindow::GetSortModeForColumn, WidgetLifetimeLogCol::Player)
		.OnSort(this, &SWidgetLifetimeLogWindow::OnColumnSort));
	HeaderRow->AddColumn(
		SHeaderRow::Column(WidgetLifetimeLogCol::Widget)
		.DefaultLabel(LOCTEXT("ColWidget", "Widget"))
		.FillWidth(1.0f)
		.SortMode(this, &SWidgetLifetimeLogWindow::GetSortModeForColumn, WidgetLifetimeLogCol::Widget)
		.OnSort(this, &SWidgetLifetimeLogWindow::OnColumnSort));
	HeaderRow->AddColumn(
		SHeaderRow::Column(WidgetLifetimeLogCol::Class)
		.DefaultLabel(LOCTEXT("ColClass", "Class"))
		.FillWidth(1.0f)
		.SortMode(this, &SWidgetLifetimeLogWindow::GetSortModeForColumn, WidgetLifetimeLogCol::Class)
		.OnSort(this, &SWidgetLifetimeLogWindow::OnColumnSort));
	HeaderRow->AddColumn(
		SHeaderRow::Column(WidgetLifetimeLogCol::Detail)
		.DefaultLabel(LOCTEXT("ColDetail", "Detail"))
		.FillWidth(1.0f));
	HeaderRow->AddColumn(
		SHeaderRow::Column(WidgetLifetimeLogCol::Path)
		.DefaultLabel(LOCTEXT("ColPath", "Path"))
		.FillWidth(2.0f));
	HeaderRow->AddColumn(
		SHeaderRow::Column(WidgetLifetimeLogCol::Frame)
		.DefaultLabel(LOCTEXT("ColFrame", "Frame"))
		.ManualWidth(70.0f));
	HeaderRow->AddColumn(
		SHeaderRow::Column(WidgetLifetimeLogCol::ObjectId)
		.DefaultLabel(LOCTEXT("ColObjectId", "Object Id"))
		.ManualWidth(130.0f));

	// Applied after the columns exist. An empty set from config means the user chose to hide nothing.
	for (const FName& ColumnId : HiddenColumnsCfg)
	{
		HeaderRow->SetShowGeneratedColumn(ColumnId, false);
	}

	{
		FPropertyEditorModule& PropertyEditor = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");
		FDetailsViewArgs DetailsArgs;
		DetailsArgs.bAllowSearch = false;
		DetailsArgs.bHideSelectionTip = true;
		DetailsArgs.NameAreaSettings = FDetailsViewArgs::HideNameArea;
		// The event's fields lack CPF_Edit (BlueprintReadOnly only), which the property editor would otherwise hide.
		DetailsArgs.bForceHiddenPropertyVisibility = true;
		FStructureDetailsViewArgs StructArgs;
		DetailsView = PropertyEditor.CreateStructureDetailView(DetailsArgs, StructArgs, nullptr, LOCTEXT("EventStruct", "Event"));

		if (IDetailsView* View = DetailsView->GetDetailsView())
		{
			// The panel shows a copy of a recorded event; edits would be silently lost.
			View->SetIsPropertyEditingEnabledDelegate(
				FIsPropertyEditingEnabled::CreateLambda([]() { return false; }));

			View->SetGenericLayoutDetailsDelegate(FOnGetDetailCustomizationInstance::CreateLambda(
				[]() -> TSharedRef<IDetailCustomization>
				{
					return MakeShared<WidgetLifetimeLogPrivate::FEventDetailsCustomization>();
				}));
		}
	}

	ChildSlot
	[
		SNew(SVerticalBox)

		+ SVerticalBox::Slot().AutoHeight().Padding(2.0f)
		[
			BuildToolbar()
		]

		+ SVerticalBox::Slot().FillHeight(1.0f).Padding(4.0f)
		[
			SNew(SSplitter)
			+ SSplitter::Slot().Value(0.65f)
			[
				SAssignNew(ListView, SListView<FEntryPtr>)
				.ListItemsSource(&VisibleEntries)
				.OnGenerateRow(this, &SWidgetLifetimeLogWindow::OnGenerateRow)
				.OnSelectionChanged(this, &SWidgetLifetimeLogWindow::OnSelectionChanged)
				.SelectionMode(ESelectionMode::Single)
				.HeaderRow(HeaderRow.ToSharedRef())
			]
			+ SSplitter::Slot().Value(0.35f)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(4.0f)
				[
					SNew(STextBlock)
					.AutoWrapText(true)
					.Text(this, &SWidgetLifetimeLogWindow::GetLifetimeText)
				]
				+ SVerticalBox::Slot().FillHeight(1.0f)
				[
					DetailsView->GetWidget().ToSharedRef()
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(2.0f)
				[
					SNew(SExpandableArea)
					.InitiallyCollapsed(false)
					.AreaTitle(LOCTEXT("ObjectPathTitle", "Object path (outer chain, root first)"))
					.BodyContent()
					[
						SNew(SBox).MaxDesiredHeight(220.0f)
						[
							SNew(SMultiLineEditableTextBox)
							.IsReadOnly(true)
							.AllowMultiLine(true)
							.AutoWrapText(true)
							.Font(FCoreStyle::GetDefaultFontStyle("Mono", 9))
							.Text(this, &SWidgetLifetimeLogWindow::GetObjectPathText)
						]
					]
				]
			]
		]
	];

	RegisterActiveTimer(0.3f, FWidgetActiveTimerDelegate::CreateSP(this, &SWidgetLifetimeLogWindow::TickRefresh));
}

EActiveTimerReturnType SWidgetLifetimeLogWindow::TickRefresh(double, float)
{
	PullNewEntries();
	return EActiveTimerReturnType::Continue;
}

void SWidgetLifetimeLogWindow::ResetAccumulation()
{
	AllEntries.Reset();
	VisibleEntries.Reset();
	LastSeenSeq = INDEX_NONE;
	LastNextSeq = INDEX_NONE;
	// Adopt the current epoch so the next tick does not reset again for a Start or Clear this window issued.
	LastEpoch = UUMGDebuggerSubsystem::Get()->GetWidgetLifetimeRecorder().GetEpoch();
	bHasSelected = false;
	BaseTimeSeconds = 0.0;
	if (DetailsView.IsValid())
	{
		DetailStruct.Reset();
		DetailsView->SetStructureData(nullptr);
	}
	if (ListView.IsValid())
	{
		ListView->RequestListRefresh();
	}
}

void SWidgetLifetimeLogWindow::PullNewEntries()
{
	using namespace UE::UMGEditor;

	FWidgetLifetimeRecorder& Recorder = UUMGDebuggerSubsystem::Get()->GetWidgetLifetimeRecorder();

	// Sequence numbers restart at 0 on Start and Clear, so only the epoch can detect a reset reliably.
	const int64 Epoch = Recorder.GetEpoch();
	if (Epoch != LastEpoch)
	{
		ResetAccumulation();
	}

	const int64 NextSeq = Recorder.GetNextSeq();
	if (NextSeq == LastNextSeq)
	{
		return;
	}
	LastNextSeq = NextSeq;

	// Only unseen events, capped at MaxWindowRows: older ones would be trimmed below anyway, and a cold
	// start against a million-event buffer must not copy them all.
	TArray<FUMGWidgetLifetimeEvent> NewEvents;
	const int64 OldestWantedSeq = NextSeq - 1 - WidgetLifetimeLogPrivate::MaxWindowRows;
	Recorder.GetEventsAfterSeq(FMath::Max(LastSeenSeq, OldestWantedSeq), NewEvents);
	if (NewEvents.Num() == 0)
	{
		return;
	}

	// Sampled before the new rows change the answer.
	const bool bWasAtEnd = !ListView.IsValid() || ListView->GetScrollDistanceRemaining().Y <= UE_KINDA_SMALL_NUMBER;

	for (const FUMGWidgetLifetimeEvent& Event : NewEvents)
	{
		AllEntries.Add(MakeShared<FUMGWidgetLifetimeEvent>(Event));
		LastSeenSeq = Event.Seq;
	}

	if (AllEntries.Num() > WidgetLifetimeLogPrivate::MaxWindowRows)
	{
		AllEntries.RemoveAt(0, AllEntries.Num() - WidgetLifetimeLogPrivate::MaxWindowRows);
	}

	if (BaseTimeSeconds == 0.0 && AllEntries.Num() > 0 && AllEntries[0].IsValid())
	{
		BaseTimeSeconds = AllEntries[0]->TimeSeconds;
	}

	RebuildVisible();

	// Tail only when already at the bottom, so reading history is not interrupted.
	if (bWasAtEnd && ListView.IsValid())
	{
		ListView->ScrollToBottom();
	}
}

bool SWidgetLifetimeLogWindow::PassesFilter(const FUMGWidgetLifetimeEvent& Entry) const
{
	const int32 TypeIndex = static_cast<int32>(Entry.EventType);
	if (EnabledTypes.IsValidIndex(TypeIndex) && !EnabledTypes[TypeIndex])
	{
		return false;
	}
	if (FilterPlayerIndex != INDEX_NONE && (Entry.PlayerIndex != FilterPlayerIndex || Entry.PIEInstance != FilterPIEInstance))
	{
		return false;
	}
	if (!SearchText.IsEmpty()
		&& !Entry.WidgetName.Contains(SearchText, ESearchCase::IgnoreCase)
		&& !Entry.ClassName.Contains(SearchText, ESearchCase::IgnoreCase)
		&& !Entry.PathName.Contains(SearchText, ESearchCase::IgnoreCase)
		&& !Entry.Detail.Contains(SearchText, ESearchCase::IgnoreCase))
	{
		return false;
	}
	return true;
}

void SWidgetLifetimeLogWindow::RebuildVisible()
{
	VisibleEntries.Reset();
	for (const FEntryPtr& Entry : AllEntries)
	{
		if (Entry.IsValid() && PassesFilter(*Entry))
		{
			VisibleEntries.Add(Entry);
		}
	}
	UE::UMGEditor::WidgetLifetimeLogUI::SortEntries(VisibleEntries, SortColumn, bSortAscending);
	if (ListView.IsValid())
	{
		ListView->RequestListRefresh();
	}
}

TSharedRef<ITableRow> SWidgetLifetimeLogWindow::OnGenerateRow(FEntryPtr Item, const TSharedRef<STableViewBase>& Owner)
{
	return SNew(SWidgetLifetimeLogRow, Owner).Entry(Item).BaseTimeSeconds(BaseTimeSeconds);
}

void SWidgetLifetimeLogWindow::OnSelectionChanged(FEntryPtr Item, ESelectInfo::Type)
{
	bHasSelected = false;
	if (Item.IsValid())
	{
		// The row already holds the event, so selection survives the recorder evicting it.
		SelectedEvent = *Item;
		bHasSelected = true;
		DetailStruct = MakeShared<FStructOnScope>(FUMGWidgetLifetimeEvent::StaticStruct());
		FUMGWidgetLifetimeEvent::StaticStruct()->CopyScriptStruct(DetailStruct->GetStructMemory(), &SelectedEvent);
		if (DetailsView.IsValid())
		{
			DetailsView->SetStructureData(DetailStruct);
		}
	}
	else if (DetailsView.IsValid())
	{
		DetailStruct.Reset();
		DetailsView->SetStructureData(nullptr);
	}
}

FText SWidgetLifetimeLogWindow::GetStatusText() const
{
	const FUMGWidgetLifetimeLogStatus Status = UUMGDebuggerSubsystem::Get()->GetWidgetLifetimeRecorder().GetStatus();
	return FText::FromString(FString::Printf(TEXT("Rec: %s%s   events: %d   dropped: %d"),
		Status.bRecording ? TEXT("ON") : TEXT("off"),
		Status.bCapturingInvalidations ? TEXT(" +invalidations") : TEXT(""),
		Status.RecordCount, Status.DroppedCount));
}

FText SWidgetLifetimeLogWindow::GetLifetimeText() const
{
	if (!bHasSelected)
	{
		return LOCTEXT("NoSelLifetime", "Select an event to see when its widget entered and left the hierarchy.");
	}
	return FText::FromString(UE::UMGEditor::WidgetLifetimeLogUI::DescribeLifetime(SelectedEvent, AllEntries));
}

FText SWidgetLifetimeLogWindow::GetObjectPathText() const
{
	if (!bHasSelected)
	{
		return LOCTEXT("NoSelPath", "(select an event)");
	}
	return FText::FromString(UE::UMGEditor::WidgetLifetimeLogUI::FormatObjectPath(SelectedEvent.PathName));
}

void SWidgetLifetimeLogWindow::OnStartRecording()
{
	UUMGDebuggerSubsystem::Get()->GetWidgetLifetimeRecorder().Start(PendingBufferSize, bCaptureInvalidations);
	ResetAccumulation();
}

void SWidgetLifetimeLogWindow::OnStopRecording()
{
	UUMGDebuggerSubsystem::Get()->GetWidgetLifetimeRecorder().Stop();
}

void SWidgetLifetimeLogWindow::OnClearLog()
{
	UUMGDebuggerSubsystem::Get()->GetWidgetLifetimeRecorder().Clear();
	ResetAccumulation();
}

bool SWidgetLifetimeLogWindow::IsRecordingChecked() const
{
	return UUMGDebuggerSubsystem::Get()->GetWidgetLifetimeRecorder().IsRecording();
}

FText SWidgetLifetimeLogWindow::GetRecordToggleLabel() const
{
	return IsRecordingChecked() ? LOCTEXT("Stop", "Stop") : LOCTEXT("Start", "Start");
}

FSlateIcon SWidgetLifetimeLogWindow::GetRecordToggleIcon() const
{
	return IsRecordingChecked()
		? FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Toolbar.Stop")
		: FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Toolbar.Play");
}

void SWidgetLifetimeLogWindow::OnToggleRecording()
{
	if (IsRecordingChecked())
	{
		OnStopRecording();
	}
	else
	{
		OnStartRecording();
	}
}

TSharedRef<SWidget> SWidgetLifetimeLogWindow::MakeFilterMenu()
{
	using namespace UE::UMGEditor;

	FMenuBuilder Menu(/*bShouldCloseWindowAfterMenuSelection*/ false, nullptr);
	Menu.BeginSection(NAME_None, LOCTEXT("EventTypesHdr", "Event types"));
	for (int32 TypeIndex = 0; TypeIndex < WidgetLifetimeLogUI::EventTypeCount; ++TypeIndex)
	{
		const EUMGWidgetLifetimeEventType EventType = static_cast<EUMGWidgetLifetimeEventType>(TypeIndex);
		const bool bIsInvalidated = EventType == EUMGWidgetLifetimeEventType::Invalidated;
		Menu.AddMenuEntry(
			FText::FromString(WidgetLifetimeLogUI::EventTypeName(EventType)),
			bIsInvalidated ? LOCTEXT("InvalidatedFilterTT", "Available while Capture invalidations is on in Options.") : FText::GetEmpty(),
			FSlateIcon(),
			FUIAction(
				FExecuteAction::CreateLambda([this, TypeIndex]()
				{
					if (EnabledTypes.IsValidIndex(TypeIndex))
					{
						EnabledTypes[TypeIndex] = !EnabledTypes[TypeIndex];
						RebuildVisible();
					}
				}),
				// Invalidated rows only exist while capture is on, from this tab or from the AI tools.
				FCanExecuteAction::CreateLambda([this, bIsInvalidated]()
				{
					return !bIsInvalidated || bCaptureInvalidations || UUMGDebuggerSubsystem::Get()->GetWidgetLifetimeRecorder().IsCapturingInvalidations();
				}),
				FIsActionChecked::CreateLambda([this, TypeIndex]()
				{
					return EnabledTypes.IsValidIndex(TypeIndex) && EnabledTypes[TypeIndex];
				})),
			NAME_None, EUserInterfaceActionType::ToggleButton);
	}
	Menu.EndSection();

	// Radio entries rather than a number box: a menu closes before a typed value commits.
	Menu.BeginSection(NAME_None, LOCTEXT("PlayerHdr", "Player"));
	Menu.AddMenuEntry(
		LOCTEXT("AllPlayers", "All players"), FText::GetEmpty(), FSlateIcon(),
		FUIAction(
			FExecuteAction::CreateLambda([this]()
			{
				FilterPlayerIndex = INDEX_NONE;
				FilterPIEInstance = INDEX_NONE;
				RebuildVisible();
			}),
			FCanExecuteAction(),
			FIsActionChecked::CreateLambda([this]()
			{
				return FilterPlayerIndex == INDEX_NONE;
			})),
		NAME_None, EUserInterfaceActionType::RadioButton);

	TArray<TPair<int32, int32>> Players;
	GatherFilterablePlayers(Players);
	for (const TPair<int32, int32>& Player : Players)
	{
		const int32 PlayerIndex = Player.Key;
		const int32 PIEInstance = Player.Value;
		Menu.AddMenuEntry(
			FText::FromString(WidgetLifetimeLogUI::DescribePlayer(PlayerIndex, PIEInstance)), FText::GetEmpty(), FSlateIcon(),
			FUIAction(
				FExecuteAction::CreateLambda([this, PlayerIndex, PIEInstance]()
				{
					FilterPlayerIndex = PlayerIndex;
					FilterPIEInstance = PIEInstance;
					RebuildVisible();
				}),
				FCanExecuteAction(),
				FIsActionChecked::CreateLambda([this, PlayerIndex, PIEInstance]()
				{
					return FilterPlayerIndex == PlayerIndex && FilterPIEInstance == PIEInstance;
				})),
			NAME_None, EUserInterfaceActionType::RadioButton);
	}
	Menu.EndSection();
	return Menu.MakeWidget();
}

void SWidgetLifetimeLogWindow::GatherFilterablePlayers(TArray<TPair<int32, int32>>& OutPlayers) const
{
	for (const FEntryPtr& Entry : AllEntries)
	{
		if (Entry.IsValid() && Entry->PlayerIndex != INDEX_NONE)
		{
			OutPlayers.AddUnique(TPair<int32, int32>(Entry->PlayerIndex, Entry->PIEInstance));
		}
	}
	if (FilterPlayerIndex != INDEX_NONE)
	{
		OutPlayers.AddUnique(TPair<int32, int32>(FilterPlayerIndex, FilterPIEInstance));
	}
	OutPlayers.Sort([](const TPair<int32, int32>& Lhs, const TPair<int32, int32>& Rhs)
	{
		return Lhs.Value != Rhs.Value ? Lhs.Value < Rhs.Value : Lhs.Key < Rhs.Key;
	});
}

TSharedRef<SWidget> SWidgetLifetimeLogWindow::MakeOptionsMenu()
{
	FMenuBuilder Menu(false, nullptr);
	Menu.BeginSection(NAME_None, LOCTEXT("CaptureHdr", "Capture (applies on next Start)"));
	Menu.AddMenuEntry(
		LOCTEXT("CapInval", "Capture invalidations"),
		LOCTEXT("CapInvalTT", "Log an Invalidated event whenever a user widget's root Slate widget is invalidated. A HUD raises these every frame."),
		FSlateIcon(),
		FUIAction(
			FExecuteAction::CreateLambda([this]()
			{
				bCaptureInvalidations = !bCaptureInvalidations;
				// Turning capture on is a request to see the rows; turning it off leaves nothing to show.
				EnabledTypes[static_cast<int32>(EUMGWidgetLifetimeEventType::Invalidated)] = bCaptureInvalidations;
				SaveViewConfig();
				RebuildVisible();
			}),
			FCanExecuteAction(),
			FIsActionChecked::CreateLambda([this]() { return bCaptureInvalidations; })),
		NAME_None, EUserInterfaceActionType::ToggleButton);
	Menu.AddWidget(
		SNew(SBox).Padding(4.0f).MinDesiredWidth(120.0f)
		[
			SNew(SSpinBox<int32>)
			.MinValue(FWidgetLifetimeRecorder::MinBufferSize)
			.MaxValue(FWidgetLifetimeRecorder::MaxBufferSize)
			.Value(PendingBufferSize)
			.OnValueChanged_Lambda([this](int32 NewValue) { PendingBufferSize = NewValue; })
			.OnValueCommitted_Lambda([this](int32 NewValue, ETextCommit::Type) { PendingBufferSize = NewValue; SaveViewConfig(); })
		],
		LOCTEXT("BufSize", "Buffer size"));
	Menu.EndSection();
	return Menu.MakeWidget();
}

TSharedRef<SWidget> SWidgetLifetimeLogWindow::BuildToolbar()
{
	FSlimHorizontalToolBarBuilder ToolbarBuilder(TSharedPtr<const FUICommandList>(), FMultiBoxCustomization::None);
	ToolbarBuilder.SetStyle(&FAppStyle::Get(), "SlimToolBar");

	ToolbarBuilder.AddToolBarButton(
		FUIAction(
			FExecuteAction::CreateSP(this, &SWidgetLifetimeLogWindow::OnToggleRecording),
			FCanExecuteAction(),
			FIsActionChecked::CreateSP(this, &SWidgetLifetimeLogWindow::IsRecordingChecked)),
		NAME_None,
		MakeAttributeSP(this, &SWidgetLifetimeLogWindow::GetRecordToggleLabel),
		TAttribute<FText>(),
		MakeAttributeSP(this, &SWidgetLifetimeLogWindow::GetRecordToggleIcon),
		EUserInterfaceActionType::ToggleButton);

	ToolbarBuilder.AddToolBarButton(
		FUIAction(FExecuteAction::CreateSP(this, &SWidgetLifetimeLogWindow::OnClearLog)),
		NAME_None,
		LOCTEXT("Clear", "Clear"),
		LOCTEXT("ClearTT", "Clear all recorded events"),
		FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Delete"),
		EUserInterfaceActionType::Button);

	ToolbarBuilder.AddToolBarWidget(
		SNew(SBox).MinDesiredWidth(180.0f)
		[
			SNew(SSearchBox)
			.HintText(LOCTEXT("SearchHint", "Widget, class or path"))
			.OnTextChanged_Lambda([this](const FText& Text) { SearchText = Text.ToString(); RebuildVisible(); })
		],
		LOCTEXT("SearchLbl", "Search"));

	ToolbarBuilder.AddComboButton(
		FUIAction(),
		FOnGetContent::CreateSP(this, &SWidgetLifetimeLogWindow::MakeFilterMenu),
		LOCTEXT("Filter", "Filter"),
		LOCTEXT("FilterTT", "Filter which events are shown"),
		FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Filter"));

	ToolbarBuilder.AddWidget(SNew(SSpacer), NAME_None, true, HAlign_Right);

	ToolbarBuilder.AddComboButton(
		FUIAction(),
		FOnGetContent::CreateSP(this, &SWidgetLifetimeLogWindow::MakeOptionsMenu),
		LOCTEXT("Options", "Options"),
		LOCTEXT("OptionsTT", "Capture options"),
		FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Toolbar.Settings"));

	ToolbarBuilder.AddWidget(
		SNew(STextBlock).Text(this, &SWidgetLifetimeLogWindow::GetStatusText),
		NAME_None, true);

	return ToolbarBuilder.MakeWidget();
}

EColumnSortMode::Type SWidgetLifetimeLogWindow::GetSortModeForColumn(FName ColumnId) const
{
	if (ColumnId != SortColumn)
	{
		return EColumnSortMode::None;
	}
	return bSortAscending ? EColumnSortMode::Ascending : EColumnSortMode::Descending;
}

void SWidgetLifetimeLogWindow::OnColumnSort(EColumnSortPriority::Type, const FName& ColumnId, EColumnSortMode::Type NewMode)
{
	SortColumn = ColumnId;
	bSortAscending = (NewMode != EColumnSortMode::Descending);
	SaveViewConfig();
	RebuildVisible();
}

void SWidgetLifetimeLogWindow::OnHiddenColumnsChanged()
{
	SaveViewConfig();
}

void SWidgetLifetimeLogWindow::SaveViewConfig() const
{
	if (!GConfig)
	{
		return;
	}
	const TCHAR* Section = UE::UMGEditor::WidgetLifetimeLogPrivate::ConfigSection;
	GConfig->SetString(Section, TEXT("SortColumn"), *SortColumn.ToString(), GEditorPerProjectIni);
	GConfig->SetBool(Section, TEXT("SortAscending"), bSortAscending, GEditorPerProjectIni);
	GConfig->SetBool(Section, TEXT("CaptureInvalidations"), bCaptureInvalidations, GEditorPerProjectIni);
	GConfig->SetInt(Section, TEXT("BufferSize"), PendingBufferSize, GEditorPerProjectIni);
	if (HeaderRow.IsValid())
	{
		TArray<FString> AsStrings;
		for (const FName& ColumnId : HeaderRow->GetHiddenColumnIds())
		{
			AsStrings.Add(ColumnId.ToString());
		}
		GConfig->SetString(Section, TEXT("HiddenColumns"), *FString::Join(AsStrings, TEXT(",")), GEditorPerProjectIni);
	}
}

void SWidgetLifetimeLogWindow::LoadViewConfig()
{
	using namespace UE::UMGEditor;

	HiddenColumnsCfg.Reset();
	if (!GConfig)
	{
		HiddenColumnsCfg = WidgetLifetimeLogPrivate::DefaultHiddenColumns();
		return;
	}

	const TCHAR* Section = WidgetLifetimeLogPrivate::ConfigSection;
	FString SavedSortColumn;
	if (GConfig->GetString(Section, TEXT("SortColumn"), SavedSortColumn, GEditorPerProjectIni) && !SavedSortColumn.IsEmpty())
	{
		SortColumn = FName(*SavedSortColumn);
	}
	GConfig->GetBool(Section, TEXT("SortAscending"), bSortAscending, GEditorPerProjectIni);
	GConfig->GetBool(Section, TEXT("CaptureInvalidations"), bCaptureInvalidations, GEditorPerProjectIni);
	int32 SavedBufferSize = 0;
	if (GConfig->GetInt(Section, TEXT("BufferSize"), SavedBufferSize, GEditorPerProjectIni) && SavedBufferSize > 0)
	{
		PendingBufferSize = FMath::Clamp(SavedBufferSize, FWidgetLifetimeRecorder::MinBufferSize, FWidgetLifetimeRecorder::MaxBufferSize);
	}

	FString Hidden;
	if (GConfig->GetString(Section, TEXT("HiddenColumns"), Hidden, GEditorPerProjectIni))
	{
		TArray<FString> Parts;
		Hidden.ParseIntoArray(Parts, TEXT(","));
		for (const FString& Part : Parts)
		{
			if (!Part.IsEmpty())
			{
				HiddenColumnsCfg.Add(FName(*Part));
			}
		}
	}
	else
	{
		HiddenColumnsCfg = WidgetLifetimeLogPrivate::DefaultHiddenColumns();
	}
}

#undef LOCTEXT_NAMESPACE
