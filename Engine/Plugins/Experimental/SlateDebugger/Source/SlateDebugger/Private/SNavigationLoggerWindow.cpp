// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "SNavigationLoggerWindow.h"
#include "NavLogQuery.h"
#include "NavLogTypes.h"
#include "NavLogUI.h"
#include "SNavLogRow.h"
#include "SlateDebuggerSubsystem.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SSpinBox.h"
#include "Widgets/Layout/SSplitter.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Views/STableRow.h"
#include "Widgets/Views/SHeaderRow.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SSpacer.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Framework/Commands/UIAction.h"
#include "Styling/AppStyle.h"
#include "Textures/SlateIcon.h"
#include "Misc/ConfigCacheIni.h"
#include "Debugging/SlateDebugging.h"
#include "PropertyEditorModule.h"
#include "PropertyEditorDelegates.h"
#include "PropertyHandle.h"
#include "IDetailCustomization.h"
#include "DetailCategoryBuilder.h"
#include "DetailLayoutBuilder.h"
#include "IStructureDetailsView.h"
#include "DetailsViewArgs.h"
#include "Modules/ModuleManager.h"
#include "UObject/StructOnScope.h"
#include "NavLogWidgetRefCustomization.h"
#include "IDetailsView.h"
#include "UObject/UnrealType.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Widgets/Layout/SExpandableArea.h"
#include "Styling/CoreStyle.h"

#if WITH_SLATE_DEBUGGING
#include "SlateNavigationRecorder.h"
#include "NavLogSymbolication.h"
#endif

#define LOCTEXT_NAMESPACE "SNavigationLoggerWindow"

namespace NavLogWindowPrivate
{
	// Column choices persisted per project. Renamed with the SlateDebugger move because the column set changed.
	const TCHAR* ConfigSection = TEXT("SlateDebugger.NavigationLogger");

	// An empty string or name, an empty array or a widget ref naming no widget says nothing about this event.
	bool HasValue(const TSharedRef<IPropertyHandle>& Property)
	{
		const FProperty* Prop = Property->GetProperty();
		if (CastField<FStrProperty>(Prop)) { FString Value; Property->GetValue(Value); return !Value.IsEmpty(); }
		if (CastField<FNameProperty>(Prop)) { FName Value; Property->GetValue(Value); return !Value.IsNone(); }
		if (CastField<FArrayProperty>(Prop)) { uint32 Num = 0; Property->AsArray()->GetNumElements(Num); return Num > 0; }
		const FStructProperty* StructProp = CastField<FStructProperty>(Prop);
		if (StructProp && StructProp->Struct == FNavLogWidgetRef::StaticStruct())
		{
			FString ClassName, DebugName;
			Property->GetChildHandle(GET_MEMBER_NAME_CHECKED(FNavLogWidgetRef, ClassName))->GetValue(ClassName);
			Property->GetChildHandle(GET_MEMBER_NAME_CHECKED(FNavLogWidgetRef, DebugName))->GetValue(DebugName);
			return !ClassName.IsEmpty() || !DebugName.IsEmpty();
		}
		return true;
	}

	// Shows the selected record why-first, skipping fields that are empty for its event type.
	class FRecordDetailsCustomization : public IDetailCustomization
	{
	public:
		virtual void CustomizeDetails(IDetailLayoutBuilder& DetailBuilder) override
		{
			// The cause and the widgets focus moved between, then the navigation and input behind it,
			// then the envelope. NewWidgetPath and Callstack have their own sections below the grid, and
			// TimeSeconds is shown relative in the list's Time column, so those three are not listed.
			static const FName Order[] =
			{
				GET_MEMBER_NAME_CHECKED(FNavLogRecord, EventType),
				GET_MEMBER_NAME_CHECKED(FNavLogRecord, FocusCause),
				GET_MEMBER_NAME_CHECKED(FNavLogRecord, OldWidget),
				GET_MEMBER_NAME_CHECKED(FNavLogRecord, NewWidget),
				GET_MEMBER_NAME_CHECKED(FNavLogRecord, NavDirection),
				GET_MEMBER_NAME_CHECKED(FNavLogRecord, NavGenesis),
				GET_MEMBER_NAME_CHECKED(FNavLogRecord, NavMethod),
				GET_MEMBER_NAME_CHECKED(FNavLogRecord, SourceWidget),
				GET_MEMBER_NAME_CHECKED(FNavLogRecord, DestinationWidget),
				GET_MEMBER_NAME_CHECKED(FNavLogRecord, NavCandidates),
				GET_MEMBER_NAME_CHECKED(FNavLogRecord, KeyName),
				GET_MEMBER_NAME_CHECKED(FNavLogRecord, InputEventName),
				GET_MEMBER_NAME_CHECKED(FNavLogRecord, HandlerWidget),
				GET_MEMBER_NAME_CHECKED(FNavLogRecord, Context),
				GET_MEMBER_NAME_CHECKED(FNavLogRecord, Seq),
				GET_MEMBER_NAME_CHECKED(FNavLogRecord, FrameCounter),
				GET_MEMBER_NAME_CHECKED(FNavLogRecord, UserIndex),
			};

			IDetailCategoryBuilder& Category = DetailBuilder.EditCategory(TEXT("SlateNav"), LOCTEXT("DetailsCategory", "Event"));
			TArray<TSharedRef<IPropertyHandle>> Properties;
			Category.GetDefaultProperties(Properties);
			for (const TSharedRef<IPropertyHandle>& Property : Properties)
			{
				DetailBuilder.HideProperty(Property);
			}
			for (const FName Name : Order)
			{
				TSharedRef<IPropertyHandle> Property = DetailBuilder.GetProperty(Name, FNavLogRecord::StaticStruct());
				if (Property->IsValidHandle() && HasValue(Property))
				{
					Property->SetInstanceMetaData(TEXT("NoResetToDefault"), TEXT("true"));
					Category.AddProperty(Property);
				}
			}
		}
	};
}

void SNavigationLoggerWindow::Construct(const FArguments& InArgs)
{
	EnabledTypes = NavLogTypes::DefaultEnabledEventTypes();

	// Load persisted sort + hidden-column config before building the header.
	LoadColumnConfig();

	// Build the multi-column header. CanSelectGeneratedColumn(true) enables the right-click
	// header menu to toggle columns; OnHiddenColumnsListChanged persists the user's choice.
	SAssignNew(HeaderRow, SHeaderRow)
		.CanSelectGeneratedColumn(true)
		.OnHiddenColumnsListChanged(FSimpleDelegate::CreateSP(this, &SNavigationLoggerWindow::OnHiddenColumnsChanged));

	HeaderRow->AddColumn(
		SHeaderRow::Column(NavLogCol::Seq)
		.DefaultLabel(LOCTEXT("ColSeq", "Seq"))
		.ManualWidth(50.0f)
		.SortMode(this, &SNavigationLoggerWindow::GetSortModeForColumn, NavLogCol::Seq)
		.OnSort(this, &SNavigationLoggerWindow::OnColumnSort));
	HeaderRow->AddColumn(
		SHeaderRow::Column(NavLogCol::Time)
		.DefaultLabel(LOCTEXT("ColTime", "Time"))
		.ManualWidth(60.0f)
		.SortMode(this, &SNavigationLoggerWindow::GetSortModeForColumn, NavLogCol::Time)
		.OnSort(this, &SNavigationLoggerWindow::OnColumnSort));
	HeaderRow->AddColumn(
		SHeaderRow::Column(NavLogCol::Type)
		.DefaultLabel(LOCTEXT("ColType", "Type"))
		.ManualWidth(115.0f)
		.SortMode(this, &SNavigationLoggerWindow::GetSortModeForColumn, NavLogCol::Type)
		.OnSort(this, &SNavigationLoggerWindow::OnColumnSort));
	// Cause, From and To share what is left, so they shrink together in a narrow tab and Cause gives way first.
	HeaderRow->AddColumn(
		SHeaderRow::Column(NavLogCol::Cause)
		.DefaultLabel(LOCTEXT("ColCause", "Cause"))
		.FillWidth(0.5f));
	HeaderRow->AddColumn(
		SHeaderRow::Column(NavLogCol::From)
		.DefaultLabel(LOCTEXT("ColFrom", "From"))
		.FillWidth(0.9f));
	HeaderRow->AddColumn(
		SHeaderRow::Column(NavLogCol::Target)
		.DefaultLabel(LOCTEXT("ColTarget", "To"))
		.FillWidth(1.2f));
	HeaderRow->AddColumn(
		SHeaderRow::Column(NavLogCol::Key)
		.DefaultLabel(LOCTEXT("ColKey", "Key"))
		.ManualWidth(80.0f));
	HeaderRow->AddColumn(
		SHeaderRow::Column(NavLogCol::User)
		.DefaultLabel(LOCTEXT("ColUser", "User"))
		.ManualWidth(45.0f)
		.SortMode(this, &SNavigationLoggerWindow::GetSortModeForColumn, NavLogCol::User)
		.OnSort(this, &SNavigationLoggerWindow::OnColumnSort));
	HeaderRow->AddColumn(
		SHeaderRow::Column(NavLogCol::Frame)
		.DefaultLabel(LOCTEXT("ColFrame", "Frame"))
		.ManualWidth(60.0f));
	HeaderRow->AddColumn(
		SHeaderRow::Column(NavLogCol::Context)
		.DefaultLabel(LOCTEXT("ColContext", "Context"))
		.ManualWidth(60.0f));

	// Apply the hidden-column set after the columns exist. LoadColumnConfig already seeds the
	// default {Key,User,Frame,Context} when NO config key exists; once the user has customized columns,
	// an empty set legitimately means "hide nothing" and must stay empty (don't re-default here).
	for (const FName& Id : HiddenColumnsCfg)
	{
		HeaderRow->SetShowGeneratedColumn(Id, false);
	}

	{
		FPropertyEditorModule& PE = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");
		FDetailsViewArgs DVArgs;
		DVArgs.bAllowSearch = false;
		DVArgs.bHideSelectionTip = true;
		DVArgs.NameAreaSettings = FDetailsViewArgs::HideNameArea;
		// FNavLogRecord's fields are UPROPERTY(BlueprintReadOnly) with no Edit/Visible specifier, so
		// they lack CPF_Edit and the property editor filters them all out by default (empty panel).
		// Force visibility so the reflected record actually renders. (Read-only in practice: the
		// FStructOnScope is a throwaway copy re-populated on every selection change.)
		DVArgs.bForceHiddenPropertyVisibility = true;
		FStructureDetailsViewArgs SVArgs;
		DetailsView = PE.CreateStructureDetailView(DVArgs, SVArgs, nullptr, LOCTEXT("EventStruct", "Event"));

		if (IDetailsView* DV = DetailsView->GetDetailsView())
		{
			DV->RegisterInstancedCustomPropertyTypeLayout(
				"NavLogWidgetRef",
				FOnGetPropertyTypeCustomizationInstance::CreateStatic(&FNavLogWidgetRefCustomization::MakeInstance));

			// The panel shows a copy of a recorded event; edits would be silently lost.
			DV->SetIsPropertyEditingEnabledDelegate(
				FIsPropertyEditingEnabled::CreateLambda([]() { return false; }));

			DV->SetGenericLayoutDetailsDelegate(FOnGetDetailCustomizationInstance::CreateLambda(
				[]() -> TSharedRef<IDetailCustomization>
				{
					return MakeShared<NavLogWindowPrivate::FRecordDetailsCustomization>();
				}));
		}
	}

	ChildSlot
	[
		SNew(SVerticalBox)

		// --- Toolbar: record, clear, options | search, filter | status ---
		+ SVerticalBox::Slot().AutoHeight().Padding(2)
		[ BuildToolbar() ]

		// --- Body: list | detail ---
		+ SVerticalBox::Slot().FillHeight(1.0f).Padding(4)
		[
			SNew(SSplitter)
			+ SSplitter::Slot().Value(0.62f)
			[
				SNew(SOverlay)
				+ SOverlay::Slot()
				[
					SAssignNew(ListView, SListView<FEntryPtr>)
					.ListItemsSource(&VisibleEntries)
					.OnGenerateRow(this, &SNavigationLoggerWindow::OnGenerateRow)
					.OnSelectionChanged(this, &SNavigationLoggerWindow::OnSelectionChanged)
					.SelectionMode(ESelectionMode::Single)
					.HeaderRow(HeaderRow.ToSharedRef())
				]
				+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center).Padding(16.0f)
				[
					SNew(STextBlock)
					.Visibility(this, &SNavigationLoggerWindow::GetEmptyListVisibility)
					.Text(this, &SNavigationLoggerWindow::GetEmptyListText)
					.ColorAndOpacity(FSlateColor::UseSubduedForeground())
				]
			]
			+ SSplitter::Slot().Value(0.38f)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(8.0f, 8.0f, 8.0f, 4.0f)
				[
					SNew(STextBlock)
					.AutoWrapText(true)
					.Font(FAppStyle::GetFontStyle("NormalFontBold"))
					.Text(this, &SNavigationLoggerWindow::GetSummaryText)
				]
				// The panel reads top-down by importance; in a short tab the callstack is what gets cut off.
				+ SVerticalBox::Slot().FillHeight(1.0f).MinHeight(160.0f)
				[
					SNew(SBox)
					.Visibility(this, &SNavigationLoggerWindow::GetSelectedVisibility)
					[
						DetailsView->GetWidget().ToSharedRef()
					]
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(2.0f)
				[
					SNew(SExpandableArea)
					.Visibility(this, &SNavigationLoggerWindow::GetSelectedVisibility)
					.InitiallyCollapsed(false)
					.AreaTitle(LOCTEXT("WidgetPathTitle", "Widget path (leaf first)"))
					.BodyContent()
					[
						SNew(SBox).MaxDesiredHeight(140.0f)
						[
							SNew(SMultiLineEditableTextBox)
							.IsReadOnly(true)
							.AllowMultiLine(true)
							.AutoWrapText(true)
							.Text(this, &SNavigationLoggerWindow::GetWidgetPathText)
						]
					]
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(2.0f)
				[
					SNew(SExpandableArea)
					.Visibility(this, &SNavigationLoggerWindow::GetSelectedVisibility)
					.InitiallyCollapsed(false)
					.AreaTitle(LOCTEXT("CallstackTitle", "Callstack"))
					.BodyContent()
					[
						SNew(SBox).MaxDesiredHeight(220.0f)
						[
							SNew(SMultiLineEditableTextBox)
							.IsReadOnly(true)
							.AllowMultiLine(true)
							.AutoWrapText(true)
							.Font(FCoreStyle::GetDefaultFontStyle("Mono", 9))
							.Text(this, &SNavigationLoggerWindow::GetCallstackText)
						]
					]
				]
			]
		]
	];

	// Live auto-refresh ~0.3s.
	RegisterActiveTimer(0.3f, FWidgetActiveTimerDelegate::CreateSP(this, &SNavigationLoggerWindow::TickRefresh));

#if WITH_SLATE_DEBUGGING
	USlateDebuggerSubsystem::Get()->GetNavigationRecorder().SetOwnWindowRoot(AsShared());
#endif
}

SNavigationLoggerWindow::~SNavigationLoggerWindow()
{
#if WITH_SLATE_DEBUGGING
	// Only relinquish the recorder's own-window root if we are still the registered owner.
	// A reopened tab may have already re-registered itself; clearing unconditionally would disable
	// the live window's self-event-filtering.
	// The subsystem is already gone if the editor shut down before this tab was destroyed.
	if (USlateDebuggerSubsystem* Subsystem = USlateDebuggerSubsystem::Get())
	{
		Subsystem->GetNavigationRecorder().ClearOwnWindowRootIf(this);
	}
#endif
}

EActiveTimerReturnType SNavigationLoggerWindow::TickRefresh(double, float)
{
	PullNewEntries();
	return EActiveTimerReturnType::Continue;
}

void SNavigationLoggerWindow::PullNewEntries()
{
#if WITH_SLATE_DEBUGGING
	// Cap on how many rows the window retains, so a long session can't grow unbounded even as
	// the recorder's ring buffer evicts. Oldest window rows are trimmed first.
	static const int32 MaxWindowRows = 8192;

	FSlateNavigationRecorder& Rec = USlateDebuggerSubsystem::Get()->GetNavigationRecorder();

	// Cheap O(1) probe: the next seq to be assigned. It climbs as events arrive and resets to 0
	// when recording is (re)started or the log is cleared — including from the MCP tools, not
	// just this window's buttons. That reset is what keeps the shared-recorder workflow honest.
	const int64 NextSeq = Rec.GetNextSeq();

	// Buffer was reset out from under us (NextSeq went backwards): drop our accumulation and
	// re-sync from scratch so the table doesn't freeze showing now-evicted rows.
	if (NextSeq < LastNextSeq)
	{
		AllEntries.Reset();
		VisibleEntries.Reset();
		bHasSelected = false;
		LastSeenSeq = -1;
		BaseTimeSeconds = 0.0;   // re-anchor the relative Time column to the next session's first event
		if (ListView.IsValid()) { ListView->RequestListRefresh(); }
	}

	// Nothing new since last tick — no-op (keeps idle/hidden ticks cheap: no full-buffer copy).
	if (NextSeq == LastNextSeq)
	{
		return;
	}
	LastNextSeq = NextSeq;

	TArray<FNavLogRecord> All;
	Rec.GetRecordsNewestFirst(All);
	TArray<FNavLogTimelineEntry> Timeline = NavLogQuery::BuildTimeline(All, TEXT(""), TEXT(""), -1, 0); // 0 = all (no type/cause filter)
	bool bAdded = false;
	for (const FNavLogTimelineEntry& E : Timeline)
	{
		if (E.Seq > LastSeenSeq)
		{
			AllEntries.Add(MakeShared<FNavLogTimelineEntry>(E));
			LastSeenSeq = E.Seq;
			bAdded = true;
		}
	}
	if (AllEntries.Num() > MaxWindowRows)
	{
		AllEntries.RemoveAt(0, AllEntries.Num() - MaxWindowRows);
	}
	// Anchor relative Time column to the first retained entry's timestamp.
	if (BaseTimeSeconds == 0.0 && AllEntries.Num() > 0 && AllEntries[0].IsValid())
	{
		BaseTimeSeconds = AllEntries[0]->TimeSeconds;
	}
	if (bAdded) { RebuildVisible(); }
#endif
}

bool SNavigationLoggerWindow::PassesFilter(const FNavLogTimelineEntry& E) const
{
	const int32 V = (int32)E.EventType;
	if (EnabledTypes.IsValidIndex(V) && !EnabledTypes[V]) { return false; }
	if (FilterUser >= 0 && E.UserIndex != FilterUser) { return false; }
	if (!SearchLower.IsEmpty())
	{
		if (!E.FromLeaf.ToLower().Contains(SearchLower) && !E.ToLeaf.ToLower().Contains(SearchLower))
		{ return false; }
	}
	return true;
}

void SNavigationLoggerWindow::RebuildVisible()
{
	VisibleEntries.Reset();
	for (const FEntryPtr& E : AllEntries)
	{
		if (E.IsValid() && PassesFilter(*E)) { VisibleEntries.Add(E); }
	}
	NavLogUI::SortEntries(VisibleEntries, SortColumn, bSortAscending);
	if (ListView.IsValid()) { ListView->RequestListRefresh(); }
}

TSharedRef<ITableRow> SNavigationLoggerWindow::OnGenerateRow(FEntryPtr Item, const TSharedRef<STableViewBase>& Owner)
{
	return SNew(SNavLogRow, Owner).Entry(Item).BaseTimeSeconds(BaseTimeSeconds);
}

void SNavigationLoggerWindow::OnSelectionChanged(FEntryPtr Item, ESelectInfo::Type)
{
	bHasSelected = false;
#if WITH_SLATE_DEBUGGING
	if (Item.IsValid() && USlateDebuggerSubsystem::Get()->GetNavigationRecorder().TryGetRecordBySeq(Item->Seq, SelectedRecord))
	{
		NavLogSymbolication::SymbolicateInPlace(SelectedRecord);
		bHasSelected = true;
		if (SelectedRecord.EventType == ENavLogEventType::FocusReceived)
		{
			// Same correlation as GetFocusEventDetail: the input and navigation that caused this focus.
			TArray<FNavLogRecord> All;
			USlateDebuggerSubsystem::Get()->GetNavigationRecorder().GetRecordsNewestFirst(All);
			SelectedSummary = NavLogQuery::ReconstructBySeq(All, SelectedRecord.Seq).Summary;
		}
		else
		{
			SelectedSummary = NavLogUI::DescribeEvent(SelectedRecord);
		}
		DetailStruct = MakeShared<FStructOnScope>(FNavLogRecord::StaticStruct());
		FNavLogRecord::StaticStruct()->CopyScriptStruct(DetailStruct->GetStructMemory(), &SelectedRecord);
		if (DetailsView.IsValid()) { DetailsView->SetStructureData(DetailStruct); }
	}
	else if (DetailsView.IsValid())
	{
		DetailStruct.Reset();
		DetailsView->SetStructureData(nullptr);
	}
#else
	if (DetailsView.IsValid()) { DetailsView->SetStructureData(nullptr); }
#endif
}

FText SNavigationLoggerWindow::GetStatusText() const
{
#if WITH_SLATE_DEBUGGING
	const FNavLogStatus S = USlateDebuggerSubsystem::Get()->GetNavigationRecorder().GetStatus();
	FString Status = S.bRecording ? TEXT("Recording") : TEXT("Stopped");
	Status += VisibleEntries.Num() == S.RecordCount
		? FString::Printf(TEXT(" \u00B7 %d events"), S.RecordCount)
		: FString::Printf(TEXT(" \u00B7 %d of %d events shown"), VisibleEntries.Num(), S.RecordCount);
	if (S.DroppedCount > 0)
	{
		Status += FString::Printf(TEXT(" \u00B7 %d dropped"), S.DroppedCount);
	}
	return FText::FromString(Status);
#else
	return LOCTEXT("Unavailable", "SlateNav unavailable (WITH_SLATE_DEBUGGING off)");
#endif
}

FText SNavigationLoggerWindow::GetSummaryText() const
{
	if (!bHasSelected) { return LOCTEXT("NoSelSummary", "Select an event to see why focus moved."); }
	return FText::FromString(SelectedSummary);
}

FText SNavigationLoggerWindow::GetEmptyListText() const
{
	if (AllEntries.Num() > 0)
	{
		return FText::Format(LOCTEXT("AllFiltered", "{0} events are hidden by the filter or search."), AllEntries.Num());
	}
	return IsRecordingChecked()
		? LOCTEXT("RecordingEmpty", "Recording. Move focus or navigate to see events.")
		: LOCTEXT("StoppedEmpty", "Press Start, then move focus or navigate. Events appear here.");
}

EVisibility SNavigationLoggerWindow::GetEmptyListVisibility() const
{
	return VisibleEntries.Num() == 0 ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
}

EVisibility SNavigationLoggerWindow::GetSelectedVisibility() const
{
	return bHasSelected ? EVisibility::Visible : EVisibility::Collapsed;
}

FText SNavigationLoggerWindow::GetWidgetPathText() const
{
	return FText::FromString(NavLogUI::FormatWidgetPath(SelectedRecord.NewWidgetPath));
}

FText SNavigationLoggerWindow::GetCallstackText() const
{
	return FText::FromString(NavLogUI::FormatCallstack(SelectedRecord.Callstack));
}

FReply SNavigationLoggerWindow::OnStartClicked()
{
#if WITH_SLATE_DEBUGGING
	FNavLogRecorderConfig Cfg;
	Cfg.BufferSize = PendingBufferSize;
	Cfg.bCaptureCallstack = bCaptureCallstack;
	Cfg.bCaptureContext = true;
	Cfg.bIgnoreOwnEvents = bIgnoreOwnEvents;
	Cfg.bCaptureNavCandidates = bCaptureNavCandidates;
	USlateDebuggerSubsystem::Get()->GetNavigationRecorder().Start(Cfg);
	AllEntries.Reset();
	VisibleEntries.Reset();
	LastSeenSeq = -1;
	LastNextSeq = -1;
	BaseTimeSeconds = 0.0;   // re-anchor the relative Time column to this session's first event
	if (ListView.IsValid()) { ListView->RequestListRefresh(); }
#endif
	return FReply::Handled();
}

FReply SNavigationLoggerWindow::OnStopClicked()
{
#if WITH_SLATE_DEBUGGING
	USlateDebuggerSubsystem::Get()->GetNavigationRecorder().Stop();
#endif
	return FReply::Handled();
}

FReply SNavigationLoggerWindow::OnClearClicked()
{
#if WITH_SLATE_DEBUGGING
	USlateDebuggerSubsystem::Get()->GetNavigationRecorder().Clear();
#endif
	AllEntries.Reset();
	VisibleEntries.Reset();
	LastSeenSeq = -1;
	LastNextSeq = -1;
	bHasSelected = false;
	BaseTimeSeconds = 0.0;   // re-anchor the relative Time column after a Clear
	if (ListView.IsValid()) { ListView->RequestListRefresh(); }
	return FReply::Handled();
}

bool SNavigationLoggerWindow::IsRecordingChecked() const
{
#if WITH_SLATE_DEBUGGING
	return USlateDebuggerSubsystem::Get()->GetNavigationRecorder().IsRecording();
#else
	return false;
#endif
}
FText SNavigationLoggerWindow::GetRecordToggleLabel() const
{
	return IsRecordingChecked() ? LOCTEXT("Stop", "Stop") : LOCTEXT("Start", "Start");
}
FSlateIcon SNavigationLoggerWindow::GetRecordToggleIcon() const
{
	return IsRecordingChecked()
		? FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Toolbar.Stop")
		: FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Toolbar.Play");
}
void SNavigationLoggerWindow::OnToggleRecord()
{
	if (IsRecordingChecked()) { OnStopClicked(); }
	else                      { OnStartClicked(); }
}

TSharedRef<SWidget> SNavigationLoggerWindow::MakeFilterMenu()
{
	FMenuBuilder Menu(/*bShouldCloseWindowAfterMenuSelection*/ false, nullptr);
	Menu.BeginSection(NAME_None, LOCTEXT("EventTypesHdr", "Event types"));
	if (const UEnum* E = StaticEnum<ENavLogEventType>())
	{
		for (int32 V = 0; V <= (int32)ENavLogEventType::FocusLost; ++V)
		{
			const FString Label = FString(NavLogTypes::EventTypeName((ENavLogEventType)V));
			Menu.AddMenuEntry(
				FText::FromString(Label), FText::GetEmpty(), FSlateIcon(),
				FUIAction(
					FExecuteAction::CreateLambda([this, V]()
					{
						if (EnabledTypes.IsValidIndex(V)) { EnabledTypes[V] = !EnabledTypes[V]; RebuildVisible(); }
					}),
					FCanExecuteAction(),
					FIsActionChecked::CreateLambda([this, V]() { return EnabledTypes.IsValidIndex(V) && EnabledTypes[V]; })),
				NAME_None, EUserInterfaceActionType::ToggleButton);
		}
	}
	Menu.EndSection();
	Menu.AddWidget(
		SNew(SBox).Padding(4).MinDesiredWidth(120.f)
		[
			SNew(SSpinBox<int32>).MinValue(-1).MaxValue(7).Value(FilterUser)
			.OnValueChanged_Lambda([this](int32 NewV){ FilterUser = NewV; RebuildVisible(); })
		],
		LOCTEXT("UserIdx", "User index"));
	return Menu.MakeWidget();
}

TSharedRef<SWidget> SNavigationLoggerWindow::MakeOptionsMenu()
{
	FMenuBuilder Menu(false, nullptr);
	Menu.BeginSection(NAME_None, LOCTEXT("CaptureHdr", "Capture (applies on next Start)"));
	auto ToggleEntry = [&Menu](const FText& Label, TFunction<bool()> Get, TFunction<void()> Flip)
	{
		Menu.AddMenuEntry(Label, FText::GetEmpty(), FSlateIcon(),
			FUIAction(FExecuteAction::CreateLambda(Flip), FCanExecuteAction(),
				FIsActionChecked::CreateLambda(Get)),
			NAME_None, EUserInterfaceActionType::ToggleButton);
	};
	ToggleEntry(LOCTEXT("CapCS", "Capture callstack"),
		[this](){ return bCaptureCallstack; }, [this](){ bCaptureCallstack = !bCaptureCallstack; });
	ToggleEntry(LOCTEXT("CapCand", "Capture nav candidates"),
		[this](){ return bCaptureNavCandidates; }, [this](){ bCaptureNavCandidates = !bCaptureNavCandidates; });
	ToggleEntry(LOCTEXT("IgnoreOwn", "Ignore Nav Logger's own events"),
		[this](){ return bIgnoreOwnEvents; }, [this](){ bIgnoreOwnEvents = !bIgnoreOwnEvents; });
	Menu.EndSection();
	Menu.AddWidget(
		SNew(SBox).Padding(4).MinDesiredWidth(120.f)
		[
			SNew(SSpinBox<int32>).MinValue(FNavLogRecorderConfig::MinBufferSize).MaxValue(FNavLogRecorderConfig::MaxBufferSize).Value(PendingBufferSize)
			.OnValueChanged_Lambda([this](int32 NewV){ PendingBufferSize = NewV; })
		],
		LOCTEXT("BufSize", "Buffer size"));
	return Menu.MakeWidget();
}

TSharedRef<SWidget> SNavigationLoggerWindow::BuildToolbar()
{
	FSlimHorizontalToolBarBuilder ToolbarBuilder(TSharedPtr<const FUICommandList>(), FMultiBoxCustomization::None);
	ToolbarBuilder.SetStyle(&FAppStyle::Get(), "SlimToolBar");

	// 1) Record start/stop toggle: dynamic label + icon, checked == recording.
	ToolbarBuilder.AddToolBarButton(
		FUIAction(
			FExecuteAction::CreateSP(this, &SNavigationLoggerWindow::OnToggleRecord),
			FCanExecuteAction(),
			FIsActionChecked::CreateSP(this, &SNavigationLoggerWindow::IsRecordingChecked)),
		NAME_None,
		MakeAttributeSP(this, &SNavigationLoggerWindow::GetRecordToggleLabel),
		TAttribute<FText>(),
		MakeAttributeSP(this, &SNavigationLoggerWindow::GetRecordToggleIcon),
		EUserInterfaceActionType::ToggleButton);

	// 2) Clear.
	ToolbarBuilder.AddToolBarButton(
		FUIAction(FExecuteAction::CreateLambda([this](){ OnClearClicked(); })),
		NAME_None,
		LOCTEXT("Clear", "Clear"),
		LOCTEXT("ClearTT", "Clear all recorded events"),
		FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Delete"),
		EUserInterfaceActionType::Button);

	// 3) Options combo (capture toggles + buffer size): settings for the next recording.
	ToolbarBuilder.AddComboButton(
		FUIAction(),
		FOnGetContent::CreateSP(this, &SNavigationLoggerWindow::MakeOptionsMenu),
		LOCTEXT("Options", "Options"),
		LOCTEXT("OptionsTT", "Capture options"),
		FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Toolbar.Settings"));

	ToolbarBuilder.AddSeparator();

	// 4) Live search box (filters on From/To leaf substrings).
	ToolbarBuilder.AddToolBarWidget(
		SNew(SBox).MinDesiredWidth(180.f)
		[
			SNew(SSearchBox)
			.HintText(LOCTEXT("SearchHint", "From or to widget"))
			.OnTextChanged_Lambda([this](const FText& T){ SearchLower = T.ToString().ToLower(); RebuildVisible(); })
		],
		FText::GetEmpty());

	// 5) Filter combo (event-type toggles + user index).
	ToolbarBuilder.AddComboButton(
		FUIAction(),
		FOnGetContent::CreateSP(this, &SNavigationLoggerWindow::MakeFilterMenu),
		LOCTEXT("Filter", "Filter"),
		LOCTEXT("FilterTT", "Filter which events are shown"),
		FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Filter"));

	// 6) Status readout, pushed to the right edge by a stretching spacer.
	FMenuEntryStyleParams StretchParams;
	StretchParams.SizeRule = FSizeParam::SizeRule_Stretch;
	ToolbarBuilder.AddWidget(SNew(SSpacer), StretchParams);

	FMenuEntryStyleParams StatusParams;
	StatusParams.VerticalAlignment = VAlign_Center;
	ToolbarBuilder.AddWidget(
		SNew(SBox).Padding(FMargin(8.0f, 0.0f))
		[
			SNew(STextBlock).Text(this, &SNavigationLoggerWindow::GetStatusText)
		],
		StatusParams);

	return ToolbarBuilder.MakeWidget();
}

EColumnSortMode::Type SNavigationLoggerWindow::GetSortModeForColumn(FName ColumnId) const
{
	if (ColumnId != SortColumn) { return EColumnSortMode::None; }
	return bSortAscending ? EColumnSortMode::Ascending : EColumnSortMode::Descending;
}

void SNavigationLoggerWindow::OnColumnSort(EColumnSortPriority::Type, const FName& ColumnId, EColumnSortMode::Type NewMode)
{
	SortColumn = ColumnId;
	bSortAscending = (NewMode != EColumnSortMode::Descending);
	SaveColumnConfig();
	RebuildVisible();
}

void SNavigationLoggerWindow::OnHiddenColumnsChanged() { SaveColumnConfig(); }

void SNavigationLoggerWindow::SaveColumnConfig() const
{
	if (!GConfig) { return; }
	const TCHAR* Section = NavLogWindowPrivate::ConfigSection;
	GConfig->SetString(Section, TEXT("SortColumn"), *SortColumn.ToString(), GEditorPerProjectIni);
	GConfig->SetBool(Section, TEXT("SortAscending"), bSortAscending, GEditorPerProjectIni);
	if (HeaderRow.IsValid())
	{
		TArray<FName> Hidden = HeaderRow->GetHiddenColumnIds();
		TArray<FString> AsStr; for (FName N : Hidden) { AsStr.Add(N.ToString()); }
		GConfig->SetString(Section, TEXT("HiddenColumns"), *FString::Join(AsStr, TEXT(",")), GEditorPerProjectIni);
	}
}

void SNavigationLoggerWindow::LoadColumnConfig()
{
	HiddenColumnsCfg.Reset();
	if (!GConfig)
	{
		HiddenColumnsCfg = { NavLogCol::Key, NavLogCol::User, NavLogCol::Frame, NavLogCol::Context };
		return;
	}
	const TCHAR* Section = NavLogWindowPrivate::ConfigSection;
	FString S;
	if (GConfig->GetString(Section, TEXT("SortColumn"), S, GEditorPerProjectIni) && !S.IsEmpty()) { SortColumn = FName(*S); }
	GConfig->GetBool(Section, TEXT("SortAscending"), bSortAscending, GEditorPerProjectIni);
	FString Hidden;
	if (GConfig->GetString(Section, TEXT("HiddenColumns"), Hidden, GEditorPerProjectIni))
	{
		TArray<FString> Parts; Hidden.ParseIntoArray(Parts, TEXT(","));
		for (const FString& P : Parts) { if (!P.IsEmpty()) { HiddenColumnsCfg.Add(FName(*P)); } }
	}
	else
	{
		HiddenColumnsCfg = { NavLogCol::Key, NavLogCol::User, NavLogCol::Frame, NavLogCol::Context };
	}
}

#undef LOCTEXT_NAMESPACE
