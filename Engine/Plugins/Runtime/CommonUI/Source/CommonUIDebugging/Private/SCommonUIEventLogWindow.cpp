// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "SCommonUIEventLogWindow.h"
#include "CommonUIEventLogger.h"
#include "CommonUIQuery.h"
#include "CommonUISymbolication.h"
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
#include "SCommonUIEventLogRow.h"
#include "Styling/AppStyle.h"
#include "Styling/CoreStyle.h"
#include "Textures/SlateIcon.h"
#include "UObject/StructOnScope.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Input/SSpinBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SExpandableArea.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/Layout/SSplitter.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "SCommonUIEventLogWindow"

namespace CommonUIEventLogPrivate
{
	/** Rows retained by the window, so a long session cannot grow unbounded as the buffer evicts. */
	static const int32 MaxWindowRows = 8192;

	static const TCHAR* ConfigSection = TEXT("CommonUIEventLogWindow");

	/**
	 * Columns hidden until the user asks for them.
	 *
	 * Frame and Player only disambiguate same-tick or split-screen cases, which is the minority of
	 * sessions; hiding them by default leaves room for the payload text that is usually the point.
	 */
	static TArray<FName> DefaultHiddenColumns()
	{
		return { CommonUIEventLogCol::Frame, CommonUIEventLogCol::Player };
	}

	/**
	 * Presents a logged event as a plain "Details" panel.
	 */
	class FEventDetailsCustomization : public IDetailCustomization
	{
	public:
		virtual void CustomizeDetails(IDetailLayoutBuilder& DetailBuilder) override
		{
			IDetailCategoryBuilder& Category = DetailBuilder.EditCategory(
				TEXT("CommonUIDebugging"), LOCTEXT("DetailsCategory", "Details"));

			TArray<TSharedRef<IPropertyHandle>> Properties;
			Category.GetDefaultProperties(Properties);
			for (const TSharedRef<IPropertyHandle>& Property : Properties)
			{
				Property->SetInstanceMetaData(TEXT("NoResetToDefault"), TEXT("true"));
			}
		}
	};

	void SortEntries(TArray<TSharedPtr<FCommonUIEvent>>& InOut, FName Column, bool bAscending)
	{
		static const FName SeqColumn(TEXT("Seq"));
		static const FName TimeColumn(TEXT("Time"));
		static const FName TypeColumn(TEXT("Type"));
		static const FName PlayerColumn(TEXT("Player"));

		if (Column != SeqColumn && Column != TimeColumn && Column != TypeColumn && Column != PlayerColumn)
		{
			return;
		}

		auto Compare = [&Column](const TSharedPtr<FCommonUIEvent>& A, const TSharedPtr<FCommonUIEvent>& B) -> bool
			{
				if (!A.IsValid() || !B.IsValid())
				{
					return false;
				}
				if (Column == TimeColumn)
				{
					return A->TimeSeconds < B->TimeSeconds;
				}
				if (Column == TypeColumn)
				{
					return (int32)A->EventType < (int32)B->EventType;
				}
				if (Column == PlayerColumn)
				{
					return A->PlayerId.PIEInstance != B->PlayerId.PIEInstance
						? A->PlayerId.PIEInstance < B->PlayerId.PIEInstance
						: A->PlayerId.PlatformUser.GetInternalId() < B->PlayerId.PlatformUser.GetInternalId();
				}
				return A->Seq < B->Seq;
			};

		Algo::StableSort(InOut, [&Compare, bAscending](const TSharedPtr<FCommonUIEvent>& A, const TSharedPtr<FCommonUIEvent>& B)
			{
				return bAscending ? Compare(A, B) : Compare(B, A);
			});
	}

	FString FormatCallstack(const TArray<FString>& Callstack)
	{
		if (Callstack.Num() == 0)
		{
			return TEXT("(no callstack captured)");
		}
		return FString::Join(Callstack, TEXT("\n"));
	}
}

void SCommonUIEventLogWindow::Construct(const FArguments& InArgs)
{
	// Every event type on by default: unlike a focus log, the activation stream is the thing being
	// studied, so hiding any of it up front would misrepresent what the event logger captured.
	EnabledTypes.Init(true, (int32)ECommonUIDebuggingEventType::FocusRedirected + 1);

	LoadColumnConfig();

	SAssignNew(HeaderRow, SHeaderRow)
		.CanSelectGeneratedColumn(true)
		.OnHiddenColumnsListChanged(FSimpleDelegate::CreateSP(this, &SCommonUIEventLogWindow::OnHiddenColumnsChanged));

	HeaderRow->AddColumn(
		SHeaderRow::Column(CommonUIEventLogCol::Status)
		.DefaultLabel(FText::GetEmpty())
		.FixedWidth(18.0f));
	HeaderRow->AddColumn(
		SHeaderRow::Column(CommonUIEventLogCol::Seq)
		.DefaultLabel(LOCTEXT("ColSeq", "Seq"))
		.ManualWidth(60.0f)
		.SortMode(this, &SCommonUIEventLogWindow::GetSortModeForColumn, CommonUIEventLogCol::Seq)
		.OnSort(this, &SCommonUIEventLogWindow::OnColumnSort));
	HeaderRow->AddColumn(
		SHeaderRow::Column(CommonUIEventLogCol::Time)
		.DefaultLabel(LOCTEXT("ColTime", "Time"))
		.ManualWidth(70.0f)
		.SortMode(this, &SCommonUIEventLogWindow::GetSortModeForColumn, CommonUIEventLogCol::Time)
		.OnSort(this, &SCommonUIEventLogWindow::OnColumnSort));
	HeaderRow->AddColumn(
		SHeaderRow::Column(CommonUIEventLogCol::Type)
		.DefaultLabel(LOCTEXT("ColType", "Type"))
		.ManualWidth(180.0f)
		.SortMode(this, &SCommonUIEventLogWindow::GetSortModeForColumn, CommonUIEventLogCol::Type)
		.OnSort(this, &SCommonUIEventLogWindow::OnColumnSort));
	HeaderRow->AddColumn(
		SHeaderRow::Column(CommonUIEventLogCol::Widget)
		.DefaultLabel(LOCTEXT("ColWidget", "Widget"))
		.FillWidth(1.0f));
	HeaderRow->AddColumn(
		SHeaderRow::Column(CommonUIEventLogCol::Payload)
		.DefaultLabel(LOCTEXT("ColPayload", "Detail"))
		.FillWidth(1.0f));
	HeaderRow->AddColumn(
		SHeaderRow::Column(CommonUIEventLogCol::Player)
		.DefaultLabel(LOCTEXT("ColPlayer", "P"))
		.ManualWidth(40.0f)
		.SortMode(this, &SCommonUIEventLogWindow::GetSortModeForColumn, CommonUIEventLogCol::Player)
		.OnSort(this, &SCommonUIEventLogWindow::OnColumnSort));
	HeaderRow->AddColumn(
		SHeaderRow::Column(CommonUIEventLogCol::Frame)
		.DefaultLabel(LOCTEXT("ColFrame", "Frame"))
		.ManualWidth(70.0f));

	// Applied after the columns exist. LoadColumnConfig seeds the defaults only when no config key
	// exists; once the user has customized columns an empty set legitimately means "hide nothing".
	for (const FName& ColumnId : HiddenColumnsCfg)
	{
		HeaderRow->SetShowGeneratedColumn(ColumnId, false);
	}

	{
		FPropertyEditorModule& PropertyEditor = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");
		FDetailsViewArgs DetailsArgs;
		DetailsArgs.bAllowSearch = true;
		DetailsArgs.bHideSelectionTip = true;
		DetailsArgs.NameAreaSettings = FDetailsViewArgs::HideNameArea;
		// FCommonUIEvent's fields are UPROPERTY(BlueprintReadOnly) with no Edit/Visible
		// specifier, so they lack CPF_Edit and the property editor would filter them all out.
		DetailsArgs.bForceHiddenPropertyVisibility = true;
		FStructureDetailsViewArgs StructArgs;
		DetailsView = PropertyEditor.CreateStructureDetailView(DetailsArgs, StructArgs, nullptr, LOCTEXT("EventStruct", "Event"));

		if (IDetailsView* View = DetailsView->GetDetailsView())
		{
			// A logged event is history. The panel edits a throwaway copy, so a typed-in value would
			// silently disagree with what was captured and vanish on the next selection.
			View->SetIsPropertyEditingEnabledDelegate(
				FIsPropertyEditingEnabled::CreateLambda([]() { return false; }));

			View->SetGenericLayoutDetailsDelegate(FOnGetDetailCustomizationInstance::CreateLambda(
				[]() -> TSharedRef<IDetailCustomization>
				{
					return MakeShared<CommonUIEventLogPrivate::FEventDetailsCustomization>();
				}));

			// The callstack renders in its own monospaced section below, where it is readable.
			View->SetIsPropertyVisibleDelegate(FIsPropertyVisible::CreateLambda(
				[](const FPropertyAndParent& PropertyAndParent)
				{
					static const FName CallstackName(TEXT("Callstack"));
					if (PropertyAndParent.Property.GetFName() == CallstackName)
					{
						return false;
					}
					for (const FProperty* Parent : PropertyAndParent.ParentProperties)
					{
						if (Parent && Parent->GetFName() == CallstackName)
						{
							return false;
						}
					}
					return true;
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
			+ SSplitter::Slot().Value(0.62f)
			[
				SAssignNew(ListView, SListView<FEntryPtr>)
				.ListItemsSource(&VisibleEntries)
				.OnGenerateRow(this, &SCommonUIEventLogWindow::OnGenerateRow)
				.OnSelectionChanged(this, &SCommonUIEventLogWindow::OnSelectionChanged)
				.SelectionMode(ESelectionMode::Single)
				.HeaderRow(HeaderRow.ToSharedRef())
			]
			+ SSplitter::Slot().Value(0.38f)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().FillHeight(1.0f)
				[
					DetailsView->GetWidget().ToSharedRef()
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(2.0f)
				[
					SNew(SExpandableArea)
					.InitiallyCollapsed(false)
					.AreaTitle(LOCTEXT("CallstackTitle", "Callstack (who caused this event)"))
					.BodyContent()
					[
						SNew(SBox).MaxDesiredHeight(220.0f)
						[
							SNew(SMultiLineEditableTextBox)
							.IsReadOnly(true)
							.AllowMultiLine(true)
							.AutoWrapText(true)
							.Font(FCoreStyle::GetDefaultFontStyle("Mono", 9))
							.Text(this, &SCommonUIEventLogWindow::GetCallstackText)
						]
					]
				]
			]
		]
	];

	RegisterActiveTimer(0.3f, FWidgetActiveTimerDelegate::CreateSP(this, &SCommonUIEventLogWindow::TickRefresh));
}

EActiveTimerReturnType SCommonUIEventLogWindow::TickRefresh(double, float)
{
	PullNewEntries();
	return EActiveTimerReturnType::Continue;
}

void SCommonUIEventLogWindow::ResetAccumulation()
{
	AllEntries.Reset();
	VisibleEntries.Reset();
	LastSeenSeq = -1;
	LastNextSeq = -1;
	// Adopts the logger's epoch rather than clearing it, so the button paths - which reset after
	// having just started or cleared the log themselves - don't leave the next tick reconciling a
	// session change that has already been accounted for.
	LastEpoch = FCommonUIEventLogger::Get().GetEpoch();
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

void SCommonUIEventLogWindow::PullNewEntries()
{
	FCommonUIEventLogger& EventLogger = FCommonUIEventLogger::Get();

	// The epoch changes whenever logging is (re)started or the log is cleared.
	// Sequence numbers cannot stand in for it: they restart from 0, so a log cleared long
	// enough ago to have caught up is indistinguishable from one that never reset.
	const int64 Epoch = EventLogger.GetEpoch();
	if (Epoch != LastEpoch)
	{
		ResetAccumulation();
	}

	// Keeps idle and hidden ticks cheap: nothing to ask the logger for when nothing was logged.
	const int64 NextSeq = EventLogger.GetNextSeq();
	if (NextSeq == LastNextSeq)
	{
		return;
	}
	LastNextSeq = NextSeq;

	// Only the events this window has yet to see. The buffer retains up to a million events, each
	// carrying strings, so copying all of them every refresh to pick out the handful that are new
	// costs more the longer a session runs - precisely when the log is most worth watching.
	TArray<FCommonUIEvent> NewEvents;
	EventLogger.GetEventsAfterSeq(LastSeenSeq, NewEvents);
	if (NewEvents.Num() == 0)
	{
		return;
	}

	// Sampled before the list grows: the answer changes once the new rows are in.
	const bool bWasAtEnd = !ListView.IsValid() || ListView->GetScrollDistanceRemaining().Y <= UE_KINDA_SMALL_NUMBER;

	for (const FCommonUIEvent& Event : NewEvents)
	{
		AllEntries.Add(MakeShared<FCommonUIEvent>(Event));
		LastSeenSeq = Event.Seq;
	}

	if (AllEntries.Num() > CommonUIEventLogPrivate::MaxWindowRows)
	{
		AllEntries.RemoveAt(0, AllEntries.Num() - CommonUIEventLogPrivate::MaxWindowRows);
	}

	if (BaseTimeSeconds == 0.0 && AllEntries.Num() > 0 && AllEntries[0].IsValid())
	{
		BaseTimeSeconds = AllEntries[0]->TimeSeconds;
	}

	RebuildVisible();

	// Tail the newest events, but only from the bottom: a user who scrolled up to read history
	// is studying it, and yanking them back every quarter second would make that impossible.
	// Under the default chronological sort the bottom is where new rows land.
	if (bWasAtEnd && ListView.IsValid())
	{
		ListView->ScrollToBottom();
	}
}

bool SCommonUIEventLogWindow::PassesFilter(const FCommonUIEvent& Entry) const
{
	const int32 TypeIndex = (int32)Entry.EventType;
	if (EnabledTypes.IsValidIndex(TypeIndex) && !EnabledTypes[TypeIndex])
	{
		return false;
	}
	if (FilterPlayerId.IsValid() && Entry.PlayerId != FilterPlayerId)
	{
		return false;
	}
	if (!SearchLower.IsEmpty()
		&& !Entry.WidgetName.ToLower().Contains(SearchLower)
		&& !Entry.Payload.ToLower().Contains(SearchLower))
	{
		return false;
	}
	return true;
}

void SCommonUIEventLogWindow::RebuildVisible()
{
	VisibleEntries.Reset();
	for (const FEntryPtr& Entry : AllEntries)
	{
		if (Entry.IsValid() && PassesFilter(*Entry))
		{
			VisibleEntries.Add(Entry);
		}
	}
	CommonUIEventLogPrivate::SortEntries(VisibleEntries, SortColumn, bSortAscending);
	if (ListView.IsValid())
	{
		ListView->RequestListRefresh();
	}
}

TSharedRef<ITableRow> SCommonUIEventLogWindow::OnGenerateRow(FEntryPtr Item, const TSharedRef<STableViewBase>& Owner)
{
	return SNew(SCommonUIEventLogRow, Owner).Entry(Item).BaseTimeSeconds(BaseTimeSeconds);
}

void SCommonUIEventLogWindow::OnSelectionChanged(FEntryPtr Item, ESelectInfo::Type)
{
	bHasSelected = false;
	if (Item.IsValid() && FCommonUIEventLogger::Get().TryGetEventBySeq(Item->Seq, SelectedEvent))
	{
		CommonUISymbolication::SymbolicateInPlace(SelectedEvent);
		bHasSelected = true;
		DetailStruct = MakeShared<FStructOnScope>(FCommonUIEvent::StaticStruct());
		FCommonUIEvent::StaticStruct()->CopyScriptStruct(DetailStruct->GetStructMemory(), &SelectedEvent);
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

FText SCommonUIEventLogWindow::GetStatusText() const
{
	const FCommonUIEventLoggerStatus Status = FCommonUIEventLogger::Get().GetStatus();
	return FText::FromString(FString::Printf(TEXT("Rec: %s   events: %d   dropped: %d   players: %d"),
		Status.bLogging ? TEXT("ON") : TEXT("off"),
		Status.EventCount, Status.DroppedCount, Status.SubscribedPlayerCount));
}

FText SCommonUIEventLogWindow::GetCallstackText() const
{
	if (!bHasSelected)
	{
		return LOCTEXT("NoSelStack", "(select an event)");
	}
	return FText::FromString(CommonUIEventLogPrivate::FormatCallstack(SelectedEvent.Callstack));
}

void SCommonUIEventLogWindow::OnStartLogging()
{
	FCommonUIEventLoggerConfig Config;
	Config.BufferSize = PendingBufferSize;
	Config.bCaptureCallstacks = bCaptureCallstacks;
	FCommonUIEventLogger::Get().Start(Config);
	ResetAccumulation();
}

void SCommonUIEventLogWindow::OnStopLogging()
{
	FCommonUIEventLogger::Get().Stop();
}

void SCommonUIEventLogWindow::OnClearLog()
{
	FCommonUIEventLogger::Get().Clear();
	ResetAccumulation();
}

bool SCommonUIEventLogWindow::IsLoggingChecked() const
{
	return FCommonUIEventLogger::Get().IsLogging();
}

FText SCommonUIEventLogWindow::GetLogToggleLabel() const
{
	return IsLoggingChecked() ? LOCTEXT("Stop", "Stop") : LOCTEXT("Start", "Start");
}

FSlateIcon SCommonUIEventLogWindow::GetLogToggleIcon() const
{
	return IsLoggingChecked()
		? FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Toolbar.Stop")
		: FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Toolbar.Play");
}

void SCommonUIEventLogWindow::OnToggleLogging()
{
	if (IsLoggingChecked())
	{
		OnStopLogging();
	}
	else
	{
		OnStartLogging();
	}
}

TSharedRef<SWidget> SCommonUIEventLogWindow::MakeFilterMenu()
{
	FMenuBuilder Menu(/*bShouldCloseWindowAfterMenuSelection*/ false, nullptr);
	Menu.BeginSection(NAME_None, LOCTEXT("EventTypesHdr", "Event types"));
	for (int32 TypeIndex = 0; TypeIndex <= (int32)ECommonUIDebuggingEventType::FocusRedirected; ++TypeIndex)
	{
		const FString Label = CommonUIDebuggingTypes::EventTypeName((ECommonUIDebuggingEventType)TypeIndex);
		Menu.AddMenuEntry(
			FText::FromString(Label), FText::GetEmpty(), FSlateIcon(),
			FUIAction(
				FExecuteAction::CreateLambda([this, TypeIndex]()
				{
					if (EnabledTypes.IsValidIndex(TypeIndex))
					{
						EnabledTypes[TypeIndex] = !EnabledTypes[TypeIndex];
						RebuildVisible();
					}
				}),
				FCanExecuteAction(),
				FIsActionChecked::CreateLambda([this, TypeIndex]()
				{
					return EnabledTypes.IsValidIndex(TypeIndex) && EnabledTypes[TypeIndex];
				})),
			NAME_None, EUserInterfaceActionType::ToggleButton);
	}
	Menu.EndSection();

	/* Entries rather than a number box: a typed value only reaches the widget when the text field
	   loses focus, and clicking away from a menu tears the menu down before that focus change is
	   delivered, so anything typed here was silently dropped. Entries also spell out which players
	   there are, which a bare index cannot. */
	Menu.BeginSection(NAME_None, LOCTEXT("PlayerHdr", "Player"));
	Menu.AddMenuEntry(
		LOCTEXT("AllPlayers", "All players"), FText::GetEmpty(), FSlateIcon(),
		FUIAction(
			FExecuteAction::CreateLambda([this]()
			{
				FilterPlayerId = FCommonUIPlayerId();
				RebuildVisible();
			}),
			FCanExecuteAction(),
			FIsActionChecked::CreateLambda([this]()
			{
				return !FilterPlayerId.IsValid();
			})),
		NAME_None, EUserInterfaceActionType::RadioButton);

	TArray<FCommonUIPlayerId> Players;
	GatherFilterablePlayers(Players);
	for (const FCommonUIPlayerId& PlayerId : Players)
	{
		Menu.AddMenuEntry(
			CommonUIEventLogRowHelper::DescribePlayer(PlayerId), FText::GetEmpty(), FSlateIcon(),
			FUIAction(
				FExecuteAction::CreateLambda([this, PlayerId]()
				{
					FilterPlayerId = PlayerId;
					RebuildVisible();
				}),
				FCanExecuteAction(),
				FIsActionChecked::CreateLambda([this, PlayerId]()
				{
					return FilterPlayerId == PlayerId;
				})),
			NAME_None, EUserInterfaceActionType::RadioButton);
	}
	Menu.EndSection();
	return Menu.MakeWidget();
}

void SCommonUIEventLogWindow::GatherFilterablePlayers(TArray<FCommonUIPlayerId>& OutPlayers) const
{
	// Players seen in the log as well as those live now: a log outlives the session that
	// produced it, and a player that has not raised an event yet is still worth being able to select.
	for (const FEntryPtr& Entry : AllEntries)
	{
		if (Entry.IsValid() && Entry->PlayerId.IsValid())
		{
			OutPlayers.AddUnique(Entry->PlayerId);
		}
	}

	TArray<ULocalPlayer*> LocalPlayers;
	CommonUIQuery::GatherSessionLocalPlayers(LocalPlayers);
	for (const ULocalPlayer* LocalPlayer : LocalPlayers)
	{
		OutPlayers.AddUnique(CommonUIQuery::MakePlayerId(LocalPlayer));
	}

	// The active filter, so a selection made against an earlier session stays visible and revocable.
	if (FilterPlayerId.IsValid())
	{
		OutPlayers.AddUnique(FilterPlayerId);
	}

	OutPlayers.Sort([](const FCommonUIPlayerId& Lhs, const FCommonUIPlayerId& Rhs)
		{
			return Lhs.PIEInstance != Rhs.PIEInstance
				? Lhs.PIEInstance < Rhs.PIEInstance
				: Lhs.PlatformUser.GetInternalId() < Rhs.PlatformUser.GetInternalId();
		});
}

TSharedRef<SWidget> SCommonUIEventLogWindow::MakeOptionsMenu()
{
	FMenuBuilder Menu(false, nullptr);
	Menu.BeginSection(NAME_None, LOCTEXT("CaptureHdr", "Capture (applies on next Start)"));
	Menu.AddMenuEntry(
		LOCTEXT("CapCS", "Capture callstacks"),
		LOCTEXT("CapCSTT", "Capture a C++ callstack on each activation/deactivation, to find who activated a widget"),
		FSlateIcon(),
		FUIAction(
			FExecuteAction::CreateLambda([this](){ bCaptureCallstacks = !bCaptureCallstacks; }),
			FCanExecuteAction(),
			FIsActionChecked::CreateLambda([this](){ return bCaptureCallstacks; })),
		NAME_None, EUserInterfaceActionType::ToggleButton);
	Menu.EndSection();
	Menu.AddWidget(
		SNew(SBox).Padding(4.0f).MinDesiredWidth(120.0f)
		[
			SNew(SSpinBox<int32>).MinValue(64).MaxValue(CommonUIDebuggingTypes::MaxEventBufferSize).Value(PendingBufferSize)
			.OnValueChanged_Lambda([this](int32 NewValue){ PendingBufferSize = NewValue; })
		],
		LOCTEXT("BufSize", "Buffer size"));
	return Menu.MakeWidget();
}

TSharedRef<SWidget> SCommonUIEventLogWindow::BuildToolbar()
{
	FSlimHorizontalToolBarBuilder ToolbarBuilder(TSharedPtr<const FUICommandList>(), FMultiBoxCustomization::None);
	ToolbarBuilder.SetStyle(&FAppStyle::Get(), "SlimToolBar");

	ToolbarBuilder.AddToolBarButton(
		FUIAction(
			FExecuteAction::CreateSP(this, &SCommonUIEventLogWindow::OnToggleLogging),
			FCanExecuteAction(),
			FIsActionChecked::CreateSP(this, &SCommonUIEventLogWindow::IsLoggingChecked)),
		NAME_None,
		MakeAttributeSP(this, &SCommonUIEventLogWindow::GetLogToggleLabel),
		TAttribute<FText>(),
		MakeAttributeSP(this, &SCommonUIEventLogWindow::GetLogToggleIcon),
		EUserInterfaceActionType::ToggleButton);

	ToolbarBuilder.AddToolBarButton(
		FUIAction(FExecuteAction::CreateSP(this, &SCommonUIEventLogWindow::OnClearLog)),
		NAME_None,
		LOCTEXT("Clear", "Clear"),
		LOCTEXT("ClearTT", "Clear all logged events"),
		FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Delete"),
		EUserInterfaceActionType::Button);

	ToolbarBuilder.AddToolBarWidget(
		SNew(SBox).MinDesiredWidth(180.0f)
		[
			SNew(SSearchBox)
			.OnTextChanged_Lambda([this](const FText& Text){ SearchLower = Text.ToString().ToLower(); RebuildVisible(); })
		],
		LOCTEXT("SearchLbl", "Search"));

	ToolbarBuilder.AddComboButton(
		FUIAction(),
		FOnGetContent::CreateSP(this, &SCommonUIEventLogWindow::MakeFilterMenu),
		LOCTEXT("Filter", "Filter"),
		LOCTEXT("FilterTT", "Filter which events are shown"),
		FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Filter"));

	ToolbarBuilder.AddWidget(SNew(SSpacer), NAME_None, true, HAlign_Right);

	ToolbarBuilder.AddComboButton(
		FUIAction(),
		FOnGetContent::CreateSP(this, &SCommonUIEventLogWindow::MakeOptionsMenu),
		LOCTEXT("Options", "Options"),
		LOCTEXT("OptionsTT", "Capture options"),
		FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Toolbar.Settings"));

	ToolbarBuilder.AddWidget(
		SNew(STextBlock).Text(this, &SCommonUIEventLogWindow::GetStatusText),
		NAME_None, true);

	return ToolbarBuilder.MakeWidget();
}

EColumnSortMode::Type SCommonUIEventLogWindow::GetSortModeForColumn(FName ColumnId) const
{
	if (ColumnId != SortColumn)
	{
		return EColumnSortMode::None;
	}
	return bSortAscending ? EColumnSortMode::Ascending : EColumnSortMode::Descending;
}

void SCommonUIEventLogWindow::OnColumnSort(EColumnSortPriority::Type, const FName& ColumnId, EColumnSortMode::Type NewMode)
{
	SortColumn = ColumnId;
	bSortAscending = (NewMode != EColumnSortMode::Descending);
	SaveColumnConfig();
	RebuildVisible();
}

void SCommonUIEventLogWindow::OnHiddenColumnsChanged()
{
	SaveColumnConfig();
}

void SCommonUIEventLogWindow::SaveColumnConfig() const
{
	if (!GConfig)
	{
		return;
	}
	const TCHAR* Section = CommonUIEventLogPrivate::ConfigSection;
	GConfig->SetString(Section, TEXT("SortColumn"), *SortColumn.ToString(), GEditorPerProjectIni);
	GConfig->SetBool(Section, TEXT("SortAscending"), bSortAscending, GEditorPerProjectIni);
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

void SCommonUIEventLogWindow::LoadColumnConfig()
{
	HiddenColumnsCfg.Reset();
	if (!GConfig)
	{
		HiddenColumnsCfg = CommonUIEventLogPrivate::DefaultHiddenColumns();
		return;
	}

	const TCHAR* Section = CommonUIEventLogPrivate::ConfigSection;
	FString SavedSortColumn;
	if (GConfig->GetString(Section, TEXT("SortColumn"), SavedSortColumn, GEditorPerProjectIni) && !SavedSortColumn.IsEmpty())
	{
		SortColumn = FName(*SavedSortColumn);
	}
	GConfig->GetBool(Section, TEXT("SortAscending"), bSortAscending, GEditorPerProjectIni);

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
		HiddenColumnsCfg = CommonUIEventLogPrivate::DefaultHiddenColumns();
	}
}

#undef LOCTEXT_NAMESPACE
