// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LogCategoryVerbositySelector.h"

#include "Common/ProviderLock.h"
#include "Components/VerticalBox.h"
#include "Debug/DebugDrawShapeSink.h"
#include "DebugDrawCVarNames.h"
#include "Editor.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "HAL/IConsoleManager.h"
#include "ToolMenu.h"
#include "ToolMenus.h"
#include "ToolMenuSection.h"
#include "HAL/PlatformTime.h"
#include "IRewindDebugger.h"
#include "ISettingsModule.h"
#include "IVisualLoggerProvider.h"
#include "LevelEditorViewport.h"
#include "Modules/ModuleManager.h"
#include "RemoteSessionsManager.h"
#include "RewindDebuggerEngineEditorBridge.h"
#include "RewindDebuggerVLogRuntimeTypes.h"
#include "RewindDebuggerVLogSettings.h"
#include "SessionInfo.h"
#include "Styling/AppStyle.h"
#include "Styling/SlateStyleRegistry.h"
#include "Styling/ToolBarStyle.h"
#include "Templates/Function.h"
#include "Textures/SlateIcon.h"
#include "TraceServices/Model/AnalysisSession.h"
#include "Types/SlateEnums.h"
#include "VisualLogger/VisualLogger.h"
#include "VisualLogger/VisualLoggerCategoryFilter.h"
#include "VisualLogger/VisualLoggerSettings.h"
#include "VisualLogger/VisualLoggerUserSettings.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Images/SThrobber.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SComboBox.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Input/SSpinBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/Layout/SWidgetSwitcher.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/SHeaderRow.h"
#include "Widgets/Views/SListView.h"

#define LOCTEXT_NAMESPACE "RewindDebuggerVLog"

namespace UE::RewindDebugger
{

namespace LogCategoryFilterLayout
{
	// Recording / Display columns grew from their text-only sizes (155 / 179) to fit a verbosity
	// dropdown menu plus the bulk enable / disable buttons inline in the column header.
	constexpr float RecordingColumnWidth = 220.f;
	// Label columns are narrower now that the per-column [+]/[-] bulk pair has been replaced
	// by a single tri-state header toggle on the icon (SCheckBox using the TransparentCheckBox style,
	// with a tinted icon + colored underline bar driving the visual tri-state encoding).
	constexpr float RecordingLabelColumnWidth = 64.f;
	constexpr float DisplayColumnWidth = 220.f;
	constexpr float DisplayLabelColumnWidth = 64.f;

	constexpr float TriStateUnderlineHeight = 2.f;
	constexpr float TriStateUnderlineWidth = 18.f;
	constexpr float ScrollbarAllowance = 18.f;

	constexpr float HeaderIconSize = 16.f;
	constexpr float HeaderButtonSize = 22.f;
}

namespace ColumnIds
{
	static const FName Category("Category");
	static const FName Recording("Recording");
	static const FName RecordingLabel("RecordingLabel");
	static const FName Display("Display");
	static const FName DisplayLabel("DisplayLabel");
}

namespace LogCategoryFilterSettings
{
	// Apply a setting change synchronously: mutate the property, persist to the per-user .ini, and push
	// the new value into its backing CVar via ApplyCVars (when the settings type has one).
	// Templated on the owning settings class so the same helper drives both the RewindDebuggerVLog-owned
	// toggles (e.g. bSelectedObjectsOnly, no CVar mirror) and the DebugDraw-owned toggles which mirror
	// to UE.DebugDraw.* CVars and need ApplyCVars to push the new value.
	template <typename TSettings, typename TValue>
	void WriteSetting(TValue TSettings::* Member, TValue NewValue)
	{
		TNotNull<TSettings*> Settings = TSettings::Get();
		Settings->*Member = NewValue;
		Settings->SaveConfig();
		if constexpr (requires { Settings->ApplyCVars(); })
		{
			Settings->ApplyCVars();
		}
	}
}

FVLogExtensionSessionData* GetVLogExtensionData()
{
#if WITH_TRACE_BASED_DEBUGGERS
	using namespace UE::TraceBasedDebuggers;
	if (const IRewindDebugger* RewindDebugger = IRewindDebugger::Instance())
	{
		const TSharedPtr<FRemoteSessionsManager> RemoteSessionsManager = FRewindDebuggerEngineEditorBridge::Get().GetSessionsManager();
		const TSharedPtr<FSessionInfo> SessionInfo = RewindDebugger->GetSelectedDebugSessionInfo();
		if (SessionInfo && RemoteSessionsManager)
		{
			FVLogExtensionSessionData* DebuggerData = SessionInfo->GetDebuggerData<FVLogExtensionSessionData>();

			// Create if missing
			if (DebuggerData == nullptr)
			{
				SessionInfo->SetDebuggerData(FVLogExtensionSessionData{});
				DebuggerData = SessionInfo->GetDebuggerData<FVLogExtensionSessionData>();
			}
			return DebuggerData;
		}
	}
#endif // WITH_TRACE_BASED_DEBUGGERS

	return nullptr;
}

#if WITH_TRACE_BASED_DEBUGGERS
/**
 * Resolve the currently selected RewindDebugger remote session, if any.
 * Returns true and fills both arguments when a valid session is connected; returns false otherwise
 * (the caller should treat the operation as a no-op). Used by every method that fans out
 * FVisualLoggerPerCategoryFilterCommandMessage instances so the boilerplate lives in one place.
 */
bool GetActiveRemoteSession(
	TSharedPtr<TraceBasedDebuggers::FRemoteSessionsManager>& OutSessionsManager,
	TSharedPtr<TraceBasedDebuggers::FSessionInfo>& OutSessionInfo)
{
	OutSessionsManager.Reset();
	OutSessionInfo.Reset();

	const IRewindDebugger* RewindDebugger = IRewindDebugger::Instance();
	if (RewindDebugger == nullptr)
	{
		return false;
	}

	OutSessionsManager = FRewindDebuggerEngineEditorBridge::Get().GetSessionsManager();
	OutSessionInfo = RewindDebugger->GetSelectedDebugSessionInfo();
	return OutSessionInfo.IsValid() && OutSessionsManager.IsValid();
}

namespace Private
{
	/**
	 * Build a PackedState via Mutate, optionally project the same bit change into the cumulative local mirror, and ship one FVisualLoggerPerCategoryFilterCommandMessage at Manager/Address.
	 * Mutate is invoked twice when MirrorData is non-null (once on NewState, once on the mirror entry) so callers express the bit change once instead of duplicating it across NewState and Stored.
	 * Pass MirrorData=nullptr for server-authoritative paths (e.g. SetCategoryRecordingVerbosity) that must wait for the remote echo before reflecting the change locally.
	 */
	static void SendPerCategoryCommand(
		TraceBasedDebuggers::FRemoteSessionsManager& Manager,
		const FMessageAddress& Address,
		FVLogExtensionSessionData* MirrorData,
		const FName CategoryName,
		const uint16 FieldMask,
		TFunctionRef<void(VisualLogger::FCategoryFilterPackedState&)> Mutate)
	{
		VisualLogger::FCategoryFilterPackedState NewState(0);
		Mutate(NewState);

		if (MirrorData)
		{
			uint32& StoredWord = MirrorData->VisualLoggerCategoryFiltersByName.FindOrAdd(CategoryName);
			VisualLogger::FCategoryFilterPackedState Stored(StoredWord);
			Mutate(Stored);
			StoredWord = Stored.Word;
		}

		FVisualLoggerPerCategoryFilterCommandMessage Command;
		Command.Payload.CategoryName = CategoryName;
		Command.Payload.PackedState = NewState.Word;
		Command.FieldMask = FieldMask;
		Manager.SendCommand(Address, Command);
	}
} // namespace Private
#endif // WITH_TRACE_BASED_DEBUGGERS

namespace TriState
{
	/**
	 * Aggregate Predicate(Item->CategoryName) across the rows in InFilteredItems into a single ECategoryGroupState.
	 * An empty filtered list reports AllOff to avoid surfacing a Mixed state that the user cannot resolve.
	 */
	template <typename TPredicate>
	ECategoryGroupState Compute(const TArray<TSharedPtr<FLogCategoryFilterRow>>& InFilteredItems, TPredicate&& Predicate)
	{
		bool bAnyOn = false;
		bool bAnyOff = false;
		for (const TSharedPtr<FLogCategoryFilterRow>& Item : InFilteredItems)
		{
			if (!Item)
			{
				continue;
			}
			if (Predicate(Item->CategoryName))
			{
				bAnyOn = true;
			}
			else
			{
				bAnyOff = true;
			}
			if (bAnyOn && bAnyOff)
			{
				return ECategoryGroupState::Mixed;
			}
		}
		return bAnyOn ? ECategoryGroupState::AllOn : ECategoryGroupState::AllOff;
	}

	ECheckBoxState ToCheckBoxState(const ECategoryGroupState State)
	{
		switch (State)
		{
			case ECategoryGroupState::AllOn:  return ECheckBoxState::Checked;
			case ECategoryGroupState::AllOff: return ECheckBoxState::Unchecked;
			case ECategoryGroupState::Mixed:
			default:                          return ECheckBoxState::Undetermined;
		}
	}

	/** Underline-bar color: green / amber / dim-gray for All on / Mixed / All off. */
	FLinearColor GetUnderlineColor(const ECategoryGroupState State)
	{
		switch (State)
		{
			case ECategoryGroupState::AllOn:  return FLinearColor(0.20f, 0.85f, 0.20f, 1.0f);
			case ECategoryGroupState::Mixed:  return FLinearColor(1.00f, 0.70f, 0.00f, 1.0f);
			case ECategoryGroupState::AllOff:
			default:                          return FLinearColor(0.40f, 0.40f, 0.40f, 0.6f);
		}
	}

	/** Icon-tint opacity: full / 0.6 / 0.3 for All on / Mixed / All off. */
	float GetIconOpacity(const ECategoryGroupState State)
	{
		switch (State)
		{
			case ECategoryGroupState::AllOn:  return 1.0f;
			case ECategoryGroupState::Mixed:  return 0.6f;
			case ECategoryGroupState::AllOff:
			default:                          return 0.3f;
		}
	}
} // namespace TriState

FText GetVerbosityAsText(const ELogVerbosity::Type InVerbosity)
{
	if (InVerbosity == UnknownVerbosity)
	{
		return LOCTEXT("UnknownVerbosity", "(unknown)");
	}

	// We reuse NoLogging to mean "category off". The logging system itself never uses it as a verbosity.
	if (InVerbosity == ELogVerbosity::NoLogging)
	{
		return LOCTEXT("NoneVerbosity", "None");
	}

	return FText::FromString(ToString(InVerbosity));
}

FSlateFontInfo GetVerbosityFont(const ELogVerbosity::Type InVerbosity)
{
	if (InVerbosity == UnknownVerbosity)
	{
		return FAppStyle::GetFontStyle("NormalFontItalic");
	}

	return FAppStyle::GetFontStyle("BoldFont");
}

FSlateColor GetVerbosityColor(const ELogVerbosity::Type InVerbosity)
{
	// Using same colors as Unreal Insights (see FTimeMarkerTrackBuilder::GetColorByVerbosity)
	static FLinearColor Colors[] =
	{
		FLinearColor(0.0f, 0.0f, 0.0f, 1.0f), // NoLogging
		FLinearColor(1.0f, 0.0f, 0.0f, 1.0f), // Fatal
		FLinearColor(1.0f, 0.1f, 0.1f, 1.0f), // Error
		FLinearColor(0.7f, 0.5f, 0.0f, 1.0f), // Warning
		FLinearColor(0.0f, 0.7f, 0.0f, 1.0f), // Display
		FLinearColor(0.0f, 0.7f, 1.0f, 1.0f), // Log
		FLinearColor(0.7f, 0.7f, 0.7f, 1.0f), // Verbose
		FLinearColor(1.0f, 1.0f, 1.0f, 1.0f), // VeryVerbose
	};

	// Special case that represents verbosity levels waiting for the response message
	// or for categories that couldn't be found by the remote process
	static FLinearColor UnknownVerbosityColor(0.3f, 0.3f, 0.3f, 1.0f);
	if (InVerbosity == UnknownVerbosity)
	{
		return UnknownVerbosityColor;
	}

	static_assert(sizeof(Colors) / sizeof(FLinearColor) == static_cast<int>(ELogVerbosity::Type::NumVerbosity), "ELogVerbosity::Type has changed!?");
	return Colors[InVerbosity & ELogVerbosity::VerbosityMask];
}

void SLogCategoryFilter::Construct(const FArguments& InArgs)
{
	// Fatal is omitted from the user-facing combo (it is not a meaningful pick for a debug filter).
	// NoLogging is the internal "off" sentinel: the cell's IsChecked binding maps it to an unchecked
	// row, and the verbosity setter clears the ShouldRecord/ShouldRender bit when the new verbosity is NoLogging.
	VerbosityOptions =
	{
		MakeShared<ELogVerbosity::Type>(ELogVerbosity::Error),
		MakeShared<ELogVerbosity::Type>(ELogVerbosity::Warning),
		MakeShared<ELogVerbosity::Type>(ELogVerbosity::Display),
		MakeShared<ELogVerbosity::Type>(ELogVerbosity::Log),
		MakeShared<ELogVerbosity::Type>(ELogVerbosity::Verbose),
		MakeShared<ELogVerbosity::Type>(ELogVerbosity::VeryVerbose),
	};

	ChildSlot
	[
		BuildContent()
	];
}

void SLogCategoryFilter::OnSearchTextChanged(const FText& InText)
{
	SearchText = InText;
	FilteredCategories.Empty(AllCategories.Num());

	if (SearchText.IsEmpty())
	{
		FilteredCategories = AllCategories;
	}
	else
	{
		// Case-insensitive substring match: users expect typing "ainavigation" to find "LogAINavigation".
		const FString SearchString = SearchText.ToString();
		for (const TSharedPtr<FLogCategoryFilterRow>& Item : AllCategories)
		{
			if (Item->CategoryName.ToString().Contains(SearchString, ESearchCase::IgnoreCase))
			{
				FilteredCategories.Add(Item);
			}
		}
	}

	if (ListView)
	{
		ListView->RequestListRefresh();
	}
}

void SLogCategoryFilter::MeasureCategoryColumnWidth()
{
	constexpr float CategoryCellPadding = 40.f;
	constexpr float MinCategoryWidth = 120.f;

	const FSlateFontInfo NormalFont = FAppStyle::GetFontStyle("NormalFont");
	float MaxWidth = MinCategoryWidth;

	const TSharedRef<FSlateFontMeasure> FontMeasure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
	auto MeasureCategory = [&MaxWidth, &FontMeasure, &NormalFont](const FName& Category)
	{
		const FVector2D TextSize(FontMeasure->Measure(Category.ToString(), NormalFont));
		MaxWidth = FMath::Max(MaxWidth, static_cast<float>(TextSize.X));
	};

	// Settings-seeded categories: pre-configured rows that may not yet appear in the analysis
	// session (e.g. before recording starts, or for categories that fire only at specific in-game events).
	// Mirrors the seeding step in RefreshCategoryList so the column is sized for every name that may end
	// up in the list, not just the trace-discovered ones. All three settings maps are walked.
	const UVisualLoggerUserSettings* UserSettings = GetDefault<UVisualLoggerUserSettings>();
	const UVisualLoggerSettings* ProjectSettings = GetDefault<UVisualLoggerSettings>();
	for (const TPair<FName, FVisualLoggerCategoryDisplayState>& Pair : UserSettings->DisplayCategoryStates)
	{
		MeasureCategory(Pair.Key);
	}
	for (const TPair<FName, FVisualLoggerCategoryRecordingState>& Pair : UserSettings->RecordingCategoryStates)
	{
		MeasureCategory(Pair.Key);
	}
	if (ProjectSettings != nullptr)
	{
		for (const TPair<FName, FVisualLoggerCategoryRecordingState>& Pair : ProjectSettings->DefaultRecordingStates)
		{
			MeasureCategory(Pair.Key);
		}
	}

	// Trace-discovered categories.
	if (const IRewindDebugger* RewindDebugger = IRewindDebugger::Instance())
	{
		if (const TraceServices::IAnalysisSession* Session = RewindDebugger->GetAnalysisSession())
		{
			if (const IVisualLoggerProvider* VisualLoggerProvider = Session->ReadProvider<IVisualLoggerProvider>("VisualLoggerProvider"))
			{
				TraceServices::FProviderReadScopeLock ProviderReadScope(*VisualLoggerProvider);
				VisualLoggerProvider->EnumerateCategories(MeasureCategory);
			}
		}
	}

	// Never shrink.
	CategoryColumnWidth = FMath::Max(CategoryColumnWidth, MaxWidth + CategoryCellPadding);
}

FOptionalSize SLogCategoryFilter::GetTotalWidth() const
{
	using namespace LogCategoryFilterLayout;
	const float RecordingWidth = bUsingVerbosityFilterWhenRecording ? (RecordingColumnWidth + RecordingLabelColumnWidth) : 0.f;
	const float ColumnsWidth = CategoryColumnWidth + RecordingWidth + DisplayColumnWidth + DisplayLabelColumnWidth + ScrollbarAllowance;

	// Floor keeps the search box usable when no categories are present; the toolbar self-manages overflow.
	constexpr float SearchBoxMinimumWidth = 280.f;
	return FOptionalSize(FMath::Max(ColumnsWidth, SearchBoxMinimumWidth));
}

TSharedRef<SWidget> SLogCategoryFilter::BuildContent()
{
	MeasureCategoryColumnWidth();

	HeaderRowStyle = FAppStyle::Get().GetWidgetStyle<FHeaderRowStyle>("TableView.Header");
	HeaderRowStyle.BackgroundBrush = HeaderRowStyle.ColumnStyle.NormalBrush;
	HeaderRowStyle.SplitterHandleSize = 0.f;
	HeaderRowStyle.HorizontalSeparatorBrush = static_cast<FSlateBrush>(FSlateNoResource());
	HeaderRowStyle.HorizontalSeparatorThickness = 0.f;

	RowStyle = FAppStyle::Get().GetWidgetStyle<FTableRowStyle>("ComboBox.Row");
	RowStyle.SetEvenRowBackgroundBrush(HeaderRowStyle.ColumnStyle.NormalBrush);
	RowStyle.SetOddRowBackgroundBrush(HeaderRowStyle.ColumnStyle.NormalBrush);

	BuildHeaderRow();
	BuildSwitcher();

	RefreshCategoryList();
	HeaderRow->SetShowGeneratedColumn(ColumnIds::Recording, bUsingVerbosityFilterWhenRecording);
	HeaderRow->SetShowGeneratedColumn(ColumnIds::RecordingLabel, bUsingVerbosityFilterWhenRecording);

	return SNew(SBox)
	.WidthOverride(MakeAttributeSP(this, &SLogCategoryFilter::GetTotalWidth))
	[
		SNew(SVerticalBox)

		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SAssignNew(SearchBox, SSearchBox)
			.OnTextChanged(this, &SLogCategoryFilter::OnSearchTextChanged)
			.InitialText(SearchText)
		]

		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SNew(SImage).Image(FAppStyle::GetBrush("Menu.Separator"))
		]

		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			Switcher.ToSharedRef()
		]
	];
}

void SLogCategoryFilter::BuildHeaderRow()
{
	using namespace LogCategoryFilterLayout;

	const FSlateFontInfo BoldFont = FCoreStyle::GetDefaultFontStyle("Bold", 10);

	// Build a bulk-apply verbosity SComboButton: the dropdown menu lists every user-selectable verbosity (Error..VeryVerbose) and invokes OnPick(verb) on selection.
	// Used in the Recording and Display column headers to push a single verbosity into every filtered row.
	//
	// Menu close semantics: FMenuBuilder is constructed with bShouldCloseWindowAfterMenuSelection=false.
	// The default (true) calls FSlateApplication::DismissAllMenus() after an entry fires,
	// which walks the entire menu stack and would dismiss the parent ToolMenu (the Categories popup that owns this widget).
	// We instead close just the SComboButton's own popup via SetIsOpen(false) on a captured TWeakPtr, leaving the parent menu open so the user can keep adjusting filters.
	auto MakeBulkVerbosityMenuButton = [this, BoldFont](
		const FText& InTooltipText
		, TFunction<void(ELogVerbosity::Type)> OnPick
		, TAttribute<bool> bIsEnabled = TAttribute<bool>(true)) -> TSharedRef<SWidget>
		{
			// Use the same SComboBox<TSharedPtr<ELogVerbosity::Type>> widget as the per-row verbosity picker (see MakeVerbosityCell)
			// so the header dropdown and the row dropdowns render with identical padding, height, and SBorder envelope.
			// The chosen-item content stays "Apply..." regardless of which verbosity the user picked because this is an action-menu (we never display the previous selection here).
			// ButtonContent wrapped in SHorizontalBox+FillWidth so the combo expands to fill its column slot rather than auto-shrinking to the static "Apply..." text width
			// - keeps the header combo and the row combos visually the same size even though their inner text differs.
			// bIsEnabled: recording-side callers pass the session-ready predicate; display-side keeps the permissive default.
			return SNew(SComboBox<TSharedPtr<ELogVerbosity::Type>>)
				.IsEnabled(bIsEnabled)
				.ToolTipText(InTooltipText)
				.OptionsSource(&VerbosityOptions)
				.OnGenerateWidget_Lambda([](TSharedPtr<ELogVerbosity::Type> InOption)
					{
						return SNew(STextBlock)
							.Text(GetVerbosityAsText(*InOption))
							.ColorAndOpacity(GetVerbosityColor(*InOption))
							.Font(GetVerbosityFont(*InOption));
					})
				.OnSelectionChanged_Lambda([OnPick = MoveTemp(OnPick)](TSharedPtr<ELogVerbosity::Type> InNewValue, ESelectInfo::Type)
					{
						if (InNewValue)
						{
							OnPick(*InNewValue);
						}
					})
				[
					SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.FillWidth(1.f)
						.HAlign(HAlign_Fill)
						.VAlign(VAlign_Center)
						[
							SNew(STextBlock)
								.Text(LOCTEXT("BulkApplyVerbosityLabel", "Apply..."))
								.Font(BoldFont)
						]
				];
		};

	// Header toggle: stacked [icon] + [colored underline bar] inside an SCheckBox.
	// The icon's opacity and the underline's color follow the tri-state for redundant visual encoding
	// (color alone would be poor for color-blind users; opacity supplements it).
	auto MakeToggle = [this](
		const FSlateBrush* IconBrush,
		const FText& InTooltipText,
		TFunction<ECategoryGroupState()> StateGetter,
		TFunction<void(bool)> Setter,
		TAttribute<bool> bIsEnabled = TAttribute<bool>(true)) -> TSharedRef<SWidget>
		{
			// bIsEnabled: recording-side header toggles pass the session-ready predicate so the icon tracks the per-row IsCheckboxEnabled gate. Permissive default for display-side.
			return SNew(SCheckBox)
				.IsEnabled(bIsEnabled)
				.Style(FAppStyle::Get(), "TransparentCheckBox")
				.Padding(FMargin(2.f, 1.f))
				.ToolTipText(InTooltipText)
				.IsChecked_Lambda([StateGetter]()
					{
						return TriState::ToCheckBoxState(StateGetter());
					})
				.OnCheckStateChanged(FOnCheckStateChanged::CreateSPLambda(this, [StateGetter, Setter](ECheckBoxState)
					{
						Setter(StateGetter() != ECategoryGroupState::AllOn);
					}))
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot()
					.AutoHeight()
					.HAlign(HAlign_Center)
					[
						SNew(SBox)
						.WidthOverride(HeaderIconSize)
						.HeightOverride(HeaderIconSize)
						[
							SNew(SImage)
							.Image(IconBrush)
							.ColorAndOpacity_Lambda([StateGetter]()
								{
									return FSlateColor(FLinearColor(1.f, 1.f, 1.f, TriState::GetIconOpacity(StateGetter())));
								})
						]
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.HAlign(HAlign_Center)
					.Padding(FMargin(0.f, 1.f, 0.f, 0.f))
					[
						SNew(SBox)
						.WidthOverride(TriStateUnderlineWidth)
						.HeightOverride(TriStateUnderlineHeight)
						[
							SNew(SImage)
							.Image(FAppStyle::GetBrush("WhiteBrush"))
							.ColorAndOpacity_Lambda([StateGetter]()
								{
									return FSlateColor(TriState::GetUnderlineColor(StateGetter()));
								})
						]
					]
				];
		};

	SAssignNew(HeaderRow, SHeaderRow)
	.Style(&HeaderRowStyle)

	+ SHeaderRow::Column(ColumnIds::Category)
	// ManualWidth + SizeMode::Manual is the only column-width path SHeaderRow exposes that accepts a TAttribute<float> rather than a raw TOptional<float>;
	// the attribute is re-read on every ArrangeChildren pass.
	// MeasureCategoryColumnWidth bumps CategoryColumnWidth as new categories are discovered;
	// an Invalidate(EInvalidateWidgetReason::Layout) on the header row triggers the relayout that picks up the new value.
	// Manual size mode normally lets the user drag a splitter handle to resize the column - we set HeaderRowStyle.SplitterHandleSize = 0.f earlier
	// so the handle has no hit area; the column is effectively non-resizable from the user's perspective.
	.ManualWidth(TAttribute<float>::CreateLambda([this]() { return CategoryColumnWidth; }))
	// Padding aligned with the row outer Padding(5, 2) declared on SMultiColumnTableRow below; matches the +5 px x-offset of row text
	// so the header "Category" word lines up with each row's category name.
	.HeaderContentPadding(FMargin(5.f, 5.f))
	[
		SNew(STextBlock)
		.Text(LOCTEXT("CategoryColumnLabel", "Category"))
		.Font(BoldFont)
	]

	// Recording column - in the icon slot, plus the bulk verbosity dropdown next to it.
	// Padding intentionally zero on both inner slots: the row cell's content uses the same MakeVerbosityCell layout
	// (toggle in a 22-wide centered SBox + FillWidth combo with no inter-slot gap), so matching slot padding keeps the header icon and the row checkbox
	// column-centered on the same x and the bulk-apply combo flush with the row's verbosity combo.
	+ SHeaderRow::Column(ColumnIds::Recording)
	.FixedWidth(RecordingColumnWidth)
	.HeaderContentPadding(FMargin(6.f, 3.f, 6.f, 3.f))
	[
		SNew(SHorizontalBox)
		.ToolTipText(LOCTEXT("RecordingColumnTooltip"
			, "Recording: per-category record gate and verbosity cap. Click the icon to toggle the recording state of every filtered category."))
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		[
			// Wrap MakeToggle in the same fixed-width centered SBox the row checkbox uses (see MakeVerbosityCell).
			// MakeToggle's content (icon + underline bar) and the row checkbox's checkmark brush have slightly different intrinsic centering padding;
			// sharing the wrapper guarantees both columns put their checkbox at the same column-relative x.
			SNew(SBox)
			.WidthOverride(HeaderButtonSize)
			.HAlign(HAlign_Center)
			.VAlign(VAlign_Center)
			[
				MakeToggle(
					FSlateStyleRegistry::FindSlateStyle("RewindDebuggerStyle")->GetBrush("RewindDebugger.Filter.Recording"),
					LOCTEXT("RecordingToggleTooltip", "Toggle recording for every filtered category."),
					[this]()
						{
							return ComputeFilteredRecordingTriState();
						},
					[this](const bool bEnable)
						{
							SetAllFilteredShouldRecord(bEnable);
						},
					// Session-ready gate; without it a click with no session would persist settings without propagating to the remote or the optimistic mirror.
					TAttribute<bool>::CreateLambda([this]()
						{
							return CanChangeCategoryVerbosity(NAME_None);
						}))
			]
		]
		+ SHorizontalBox::Slot()
		.FillWidth(1.f)
		.VAlign(VAlign_Center)
		[
			MakeBulkVerbosityMenuButton(
				LOCTEXT("BulkRecordingVerbosityTooltip", "Apply a recording verbosity to every filtered category."),
				[this](const ELogVerbosity::Type InVerbosity)
					{
						ApplyBulkRecordingVerbosity(InVerbosity);
					},
				TAttribute<bool>::CreateLambda([this]()
					{
						return CanChangeCategoryVerbosity(NAME_None);
					}))
		]
	]

	// Recording-label column - stacked icon + colored underline bar.
	+ SHeaderRow::Column(ColumnIds::RecordingLabel)
	.FixedWidth(RecordingLabelColumnWidth)
	.HeaderContentPadding(FMargin(6.f, 3.f))
	.HAlignHeader(HAlign_Center)
	.HAlignCell(HAlign_Center)
	[
		MakeToggle(
			FAppStyle::GetBrush("Icons.TextEditor"),
			LOCTEXT("RecordingLabelColumnTooltip", "Recording: per-category formatted-label capture gate. Click to toggle for every filtered category."),
			[this]()
				{
					return ComputeFilteredRecordLabelTriState();
				},
			[this](const bool bEnable)
				{
					SetAllFilteredShouldRecordLabel(bEnable);
				},
			TAttribute<bool>::CreateLambda([this]()
				{
					return CanChangeCategoryVerbosity(NAME_None);
				}))
	]

	// Display column - same layout symmetry as Recording above; see comment there.
	+ SHeaderRow::Column(ColumnIds::Display)
	.FixedWidth(DisplayColumnWidth)
	.HeaderContentPadding(FMargin(6.f, 3.f, 6.f, 3.f))
	[
		SNew(SHorizontalBox)
		.ToolTipText(LOCTEXT("DisplayColumnTooltip"
			, "Display: per-category render gate and verbosity cap. Click the icon to toggle the display state of every filtered category."))
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		[
			// Same 22 px centered wrapper as the Recording header column above; see comment there.
			SNew(SBox)
			.WidthOverride(HeaderButtonSize)
			.HAlign(HAlign_Center)
			.VAlign(VAlign_Center)
			[
				MakeToggle(
					FAppStyle::GetBrush("Icons.Visible"),
					LOCTEXT("DisplayToggleTooltip", "Toggle display for every filtered category."),
					[this]()
						{
							return ComputeFilteredDisplayTriState();
						},
					[this](const bool bEnable)
						{
							SetAllFilteredShouldRender(bEnable);
						})
			]
		]
		+ SHorizontalBox::Slot()
		.FillWidth(1.f)
		.VAlign(VAlign_Center)
		[
			MakeBulkVerbosityMenuButton(
				LOCTEXT("BulkDisplayVerbosityTooltip", "Apply a display verbosity to every filtered category."),
				[this](const ELogVerbosity::Type InVerbosity)
					{
						ApplyBulkRenderingVerbosity(InVerbosity);
					})
		]
	]

	// Display-label column - mirrors the RecordingLabel header layout (stacked icon + colored underline bar).
	+ SHeaderRow::Column(ColumnIds::DisplayLabel)
	.FixedWidth(DisplayLabelColumnWidth)
	.HeaderContentPadding(FMargin(6.f, 3.f))
	.HAlignHeader(HAlign_Center)
	.HAlignCell(HAlign_Center)
	[
		MakeToggle(
			FAppStyle::GetBrush("Icons.TextEditor"),
			LOCTEXT("DisplayLabelColumnTooltip", "Display: per-category formatted-label render gate. Click to toggle for every filtered category."),
			[this]()
				{
					return ComputeFilteredDisplayLabelTriState();
				},
			[this](const bool bEnable)
				{
					SetAllFilteredShouldRenderLabel(bEnable);
				})
	];
}

TSharedRef<SWidget> SLogCategoryFilter::BuildToolbarRow()
{
	// HeightOverride forces the row max so SClippingHorizontalBox's Y=0 geometry override fills the row instead of anchoring smaller content to the top.
	// Derived from the toolbar style so a style change automatically propagates.
	const FToolBarStyle& SlimToolBarStyle = FAppStyle::Get().GetWidgetStyle<FToolBarStyle>("SlimToolBar");
	const float ToolbarItemHeight = SlimToolBarStyle.IconSize.Y + SlimToolBarStyle.ButtonStyle.NormalPadding.Top + SlimToolBarStyle.ButtonStyle.NormalPadding.Bottom;
	auto MakeLabeledCheckboxItem = [ToolbarItemHeight](
		const FText& Label,
		const FText& Tooltip,
		TFunction<bool()> IsChecked,
		TFunction<void(bool)> OnChanged) -> TSharedRef<SWidget>
	{
		return SNew(SBox)
		.HeightOverride(ToolbarItemHeight)
		.VAlign(VAlign_Center)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(FMargin(2.f, 0.f))
			[
				SNew(SCheckBox)
				.ToolTipText(Tooltip)
				.IsChecked_Lambda([IsChecked]()
				{
					return IsChecked() ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
				})
				.OnCheckStateChanged_Lambda([OnChanged](const ECheckBoxState InCheckBoxState)
				{
					OnChanged(InCheckBoxState == ECheckBoxState::Checked);
				})
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(FMargin(2.f, 0.f, 8.f, 0.f))
			[
				SNew(STextBlock)
				.Text(Label)
				.ToolTipText(Tooltip)
			]
		];
	};

	// Slim toolbar with auto-overflow: lower ClippingPriority spills first into the wrap-button popup.
	// Use recording filters is pinned (AllowClipping=false) as the primary mode gate.
	FSlimHorizontalToolBarBuilder ToolBarBuilder(TSharedPtr<const FUICommandList>(), FMultiBoxCustomization::None);
	ToolBarBuilder.SetAllowWrapButton(true);
	ToolBarBuilder.SetLabelVisibility(EVisibility::Collapsed);

	const FMenuEntryStyleParams StyleParams;

	auto AddCheckboxItem = [&](
		const FText& Label,
		const FText& Tooltip,
		TFunction<bool()> IsChecked,
		TFunction<void(bool)> OnChanged,
		const FMenuEntryResizeParams& ResizeParams)
	{
		ToolBarBuilder.AddWidget(
			MakeLabeledCheckboxItem(Label, Tooltip, MoveTemp(IsChecked), MoveTemp(OnChanged)),
			StyleParams,
			NAME_None,
			/*bSearchable*/ false,
			FNewMenuDelegate(),
			TAttribute<EVisibility>(),
			ResizeParams);
	};

	// Primary mode gate: pinned so it never spills into the overflow popup.
	{
		FMenuEntryResizeParams ResizeParams;
		ResizeParams.AllowClipping = false;
		AddCheckboxItem(
			LOCTEXT("FilteringEnabled", "Use recording filters"),
			LOCTEXT("VerbosityFilteringTooltip", "Whether logging functions based on LogCategories should record an entry based on the category active verbosity level."),
			[this]()
				{
					return bUsingVerbosityFilterWhenRecording;
				},
			[this](const bool bChecked)
				{
					SetUseVerbosityLevelFiltering(bChecked);
				},
			ResizeParams);
	}

#if UE_DEBUG_RENDERING_ENABLED
	// Local mirror of the recording-filter primary: gates the immediate-render path's per-category cap.
	{
		FMenuEntryResizeParams ResizeParams;
		ResizeParams.ClippingPriority = 30; // Last to spill.
		AddCheckboxItem(
			LOCTEXT("UseDisplayFilters", "Use display filters"),
			LOCTEXT("UseDisplayFiltersTooltip", "Whether the immediate-render path in this editor process honors the per-category Display verbosity cap.\n"
				"When off, every VLog shape is drawn regardless of the Display column.\n"
				"Local toggle - does not affect the remote recording session."),
			[]()
				{
					return FVisualLogger::IsUsingVerbosityFilterWhenRendering();
				},
			[](const bool bChecked)
				{
					GetMutableDefault<UVisualLoggerUserSettings>()->SetUseVerbosityFilterWhenRendering(bChecked);
				},
			ResizeParams);
	}

	// Gates FRewindDebuggerVLog::AddLogEntries on track-tree selection (UE_DEBUG_RENDERING_ENABLED, not UE_DEBUG_RECORDING_ENABLED).
	{
		FMenuEntryResizeParams ResizeParams;
		ResizeParams.ClippingPriority = 20;
		AddCheckboxItem(
			LOCTEXT("SelectedObjectsOnly", "Selected Objects Only"),
			LOCTEXT("SelectedObjectsOnlyTooltip", "When on (default), only VLog entries whose owner is selected in the RewindDebugger track tree are rendered.\n"
				"Disable to render every VLog entry regardless of selection.\n"
				"Persists across editor sessions."),
			[]()
				{
					return URewindDebuggerVLogSettings::Get()->bSelectedObjectsOnly;
				},
			[](const bool bChecked)
				{
					LogCategoryFilterSettings::WriteSetting(&URewindDebuggerVLogSettings::bSelectedObjectsOnly, bChecked);
				},
			ResizeParams);
	}

	// HUD log-line toggle: gates the top-left FVisualLogLine text block in both trace-replay and live PIE echo paths.
	{
		FMenuEntryResizeParams ResizeParams;
		ResizeParams.ClippingPriority = 10; // First of the checkbox group to spill.
		AddCheckboxItem(
			LOCTEXT("ShowHUDLogLines", "Show HUD Log Lines"),
			LOCTEXT("ShowHUDLogLinesTooltip", "Draw VLog log line entries (UE_VLOG / UE_VLOG_UELOG) as a top-left HUD text block.\n"
				"World-space shape primitives and per-shape descriptions are not affected.\n"
				"Persists across editor sessions."),
			[]()
				{
					return URewindDebuggerVLogSettings::Get()->bDrawLogEntriesOnHUD;
				},
			[](const bool bChecked)
				{
					LogCategoryFilterSettings::WriteSetting(&URewindDebuggerVLogSettings::bDrawLogEntriesOnHUD, bChecked);
				},
			ResizeParams);
	}
#endif // UE_DEBUG_RENDERING_ENABLED

	// Stretch spacer: absorbs leftover width so the scalability button stays glued to the right edge when the toolbar is wider than its content.
	{
		FMenuEntryStyleParams SpacerStyleParams;
		SpacerStyleParams.bNoIndent = true;
		SpacerStyleParams.SizeRule = FSizeParam::SizeRule_Stretch;
		SpacerStyleParams.FillSize = 1.0f;

		FMenuEntryResizeParams ResizeParams;
		ResizeParams.AllowClipping = false;
		ResizeParams.VisibleInOverflow = false;

		ToolBarBuilder.AddWidget(
			SNew(SSpacer),
			SpacerStyleParams,
			NAME_None,
			/*bSearchable*/ false,
			FNewMenuDelegate(),
			TAttribute<EVisibility>(),
			ResizeParams);
	}

	// Scalability submenu: first to spill into the overflow popup.
	// AddComboButton (not AddWidget) so the entry renders as an inline submenu in the overflow menu, matching CreatePerformanceAndScalabilitySubmenu's behavior in the level viewport.
	// bSimpleComboBox MUST be false here: SToolBarComboButtonBlock skips both icon and label construction when true (see SToolBarComboButtonBlock.cpp:105), rendering the button as empty.
	{
		FMenuEntryResizeParams ResizeParams;
		ResizeParams.ClippingPriority = 0;
		ToolBarBuilder.AddComboButton(
			FUIAction(),
			FOnGetContent::CreateSP(this, &SLogCategoryFilter::BuildScalabilityMenu),
			LOCTEXT("ScalabilityMenuLabel", "Scalability"),
			LOCTEXT("ScalabilityMenuTooltip", "Visual log debug-shape scalability options."),
			FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Scalability"),
			/*bInSimpleComboBox*/ false,
			NAME_None,
			TAttribute<EVisibility>(),
			TAttribute<FText>(),
			TAttribute<EMenuPlacement>(),
			EUserInterfaceActionType::Button,
			ResizeParams);
	}

	// Settings submenu (gear icon): adjacent to Scalability, opens the related-settings menu.
	// Icon mirrors the level-viewport Settings submenu (LevelEditorSubmenus::CreateSettingsSubmenu) so the affordance reads as the standard "settings" gear users already know.
	// Both combo buttons render icon-only via the builder-level SetLabelVisibility(Collapsed) earlier in this function; the canonical "Settings" label is kept for the wrap-button overflow popup and the multibox search-element registration.
	// ClippingPriority = -1 puts Settings before Scalability in the spill order -- Settings is a one-shot navigation that can fold first without impeding workflows, while Scalability hosts live CVars users adjust repeatedly.
	{
		FMenuEntryResizeParams ResizeParams;
		ResizeParams.ClippingPriority = -1;
		ToolBarBuilder.AddComboButton(
			FUIAction(),
			FOnGetContent::CreateSP(this, &SLogCategoryFilter::BuildSettingsMenu),
			LOCTEXT("SettingsMenuLabel", "Settings"),
			LOCTEXT("SettingsMenuTooltip", "Open related Visual Logger / Rewind Debugger settings panels."),
			FSlateIcon(FAppStyle::GetAppStyleSetName(), "LevelEditor.GameSettings"),
			/*bInSimpleComboBox*/ false,
			NAME_None,
			TAttribute<EVisibility>(),
			/*InToolbarLabelOverride*/ TAttribute<FText>(),
			TAttribute<EMenuPlacement>(),
			EUserInterfaceActionType::Button,
			ResizeParams);
	}

	return ToolBarBuilder.MakeWidget();
}

void SLogCategoryFilter::BuildSwitcher()
{
	// Create switcher widget first since RefreshCategoryList will set the active slot
	SAssignNew(Switcher, SWidgetSwitcher)

	// Slot 0 - Waiting state: throbber while fetching verbosity levels from the remote process.
	+ SWidgetSwitcher::Slot()
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.FillWidth(1.0f)
		.HAlign(HAlign_Center)
		.VAlign(VAlign_Center)
		[
			SNew(SCircularThrobber)
		]
	]

	// Slot 1 - Ready state: recording filter checkbox + category list.
	+ SWidgetSwitcher::Slot()
	[
		SNew(SVerticalBox)

		// Timeout banner: shown only when the snapshot watchdog (TickSnapshotTimeout) fired without a response.
		// Visibility is bound to the per-session bSnapshotTimedOut flag so the banner disappears automatically
		// if a delayed-but-not-lost response eventually lands (the response handler clears the flag).
		// Clicking Retry re-runs SyncVerbosityLevels which re-stamps SnapshotRequestTimeSeconds and re-arms the watchdog.
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(FMargin(4.f, 3.f, 4.f, 0.f))
		[
			SNew(SHorizontalBox)
			.Visibility_Lambda([this]()
				{
					const FVLogExtensionSessionData* DebuggerData = GetVLogExtensionData();
					return (DebuggerData != nullptr && DebuggerData->bSnapshotTimedOut)
						? EVisibility::Visible
						: EVisibility::Collapsed;
				})
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			.VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.ColorAndOpacity(FSlateColor(FLinearColor(0.85f, 0.55f, 0.15f, 1.0f)))
				.Text(LOCTEXT("RemoteFilterTimedOut"
					, "Remote did not respond to the VLog filter request. The remote process may have been built without UE_DEBUG_RECORDING_ENABLED. Display-side filters still work."))
				.AutoWrapText(true)
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(FMargin(8.f, 0.f, 0.f, 0.f))
			[
				SNew(SButton)
				.Text(LOCTEXT("RemoteFilterRetry", "Retry"))
				.ToolTipText(LOCTEXT("RemoteFilterRetryTooltip", "Re-send the snapshot request to the remote process."))
				.OnClicked_Lambda([this]()
					{
						SyncVerbosityLevels();
						return FReply::Handled();
					})
			]
		]

		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(FMargin(4.f, 3.f))
		[
			BuildToolbarRow()
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SNew(SBox)
			.MaxDesiredHeight(250.f)
			[
				SAssignNew(ListView, SListView<TSharedPtr<FLogCategoryFilterRow>>)
				.ListItemsSource(&FilteredCategories)
				.HeaderRow(HeaderRow.ToSharedRef())
				.OnGenerateRow(this, &SLogCategoryFilter::OnGenerateRow)
				.ScrollbarVisibility(EVisibility::Visible)
				.SelectionMode(ESelectionMode::None)
			]
		]
	]

	// Slot 2 - No-connection state: shown when no remote session is established.
	+ SWidgetSwitcher::Slot()
	[
		SNew(SBox)
		.HAlign(HAlign_Center)
		.VAlign(VAlign_Center)
		.Padding(FMargin(10.0f))
		[
			SNew(STextBlock)
			.Text(LOCTEXT("NoRemoteSessionConnected", "No remote session connected.\nConnect to a remote session to manage verbosity filters."))
			.AutoWrapText(true)
			.ColorAndOpacity(FSlateColor::UseSubduedForeground())
		]
	];
}

static TSharedRef<SWidget> MakeVerbosityCell(
	const TArray<TSharedPtr<ELogVerbosity::Type>>& VerbosityOptions,
	const TFunction<ELogVerbosity::Type()>& GetVerbosity,
	const TFunction<void(ELogVerbosity::Type)>& SetVerbosity,
	const TFunction<bool()>& GetIsEnabled,
	const TFunction<void(bool)>& SetIsEnabled,
	const TFunction<bool()>& IsComboEnabled,
	const TFunction<bool()>& IsCheckboxEnabled)
{
	using namespace LogCategoryFilterLayout;
	// Outer SBox.Padding aligns the per-row checkbox + combo with the column header content (HeaderContentPadding(6, 3) on the Recording/Display columns;
	// the header's leftmost element starts 6 px from the column edge).
	// Baking the padding into the helper avoids repeating the wrapper at every row call site.
	return SNew(SBox)
	.Padding(FMargin(6.f, 0.f, 6.f, 0.f))
	[
		SNew(SHorizontalBox)
		.Clipping(EWidgetClipping::ClipToBounds)

		// Enable/Disable checkbox.
		// Wrapped in a fixed-width centered SBox so the checkbox shares the same on-screen envelope (HeaderButtonSize) as the column header's icon-button MakeToggle.
		// Without this, the checkbox renders at its natural ~16px width while the header icon button is 22px,
		// leaving the column-leading visual element about 3 px out of alignment between header and rows.
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		[
			SNew(SBox)
			.WidthOverride(HeaderButtonSize)
			.HAlign(HAlign_Center)
			.VAlign(VAlign_Center)
			[
				SNew(SCheckBox)
				.IsEnabled(IsCheckboxEnabled)
				.IsChecked_Lambda([GetIsEnabled]()
				{
					return GetIsEnabled() ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
				})
				.OnCheckStateChanged_Lambda([GetVerbosity, SetVerbosity, SetIsEnabled](const ECheckBoxState InState)
				{
					// Toggle flips the enable bit only; preserves the stored verbosity across off/on cycles.
					// Fallback to All when stored verbosity is unusable (never picked, or NoLogging carried over from the pre-fix code).
					if (InState == ECheckBoxState::Checked)
					{
						const ELogVerbosity::Type Current = GetVerbosity();
						if (Current == ELogVerbosity::NoLogging || Current == UnknownVerbosity)
						{
							SetVerbosity(ELogVerbosity::All);
						}
						SetIsEnabled(true);
					}
					else
					{
						SetIsEnabled(false);
					}
				})
			]
		]

		// Category log picker
		+ SHorizontalBox::Slot()
		.FillWidth(1.f)
		[
			SNew(SComboBox<TSharedPtr<ELogVerbosity::Type>>)
			.IsEnabled(IsComboEnabled)
			.OptionsSource(&VerbosityOptions)
			.OnGenerateWidget_Lambda([](TSharedPtr<ELogVerbosity::Type> InOption)
				{
					return SNew(STextBlock)
					.Text(GetVerbosityAsText(*InOption))
					.ColorAndOpacity(GetVerbosityColor(*InOption))
					.Font(GetVerbosityFont(*InOption));
				}
			)
			.OnSelectionChanged_Lambda([SetVerbosity, GetVerbosity](TSharedPtr<ELogVerbosity::Type> InNewValue, ESelectInfo::Type)
				{
					if (InNewValue && GetVerbosity() != ELogVerbosity::NoLogging)
					{
						SetVerbosity(*InNewValue);
					}
				}
			)
			[
				// FillWidth wrapper so the combo button takes the full slot width regardless of the current text length;
				// keeps row combos sized identically to the header bulk-apply combo even when categories sit at short verbosities like "Log".
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.FillWidth(1.f)
				.HAlign(HAlign_Fill)
				.VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.Text_Lambda([GetVerbosity]()
						{
							const ELogVerbosity::Type Verbosity = GetVerbosity();
							return Verbosity == ELogVerbosity::NoLogging ? LOCTEXT("NoneVerbositySelected", "None") : GetVerbosityAsText(Verbosity);
						}
					)
					.ColorAndOpacity_Lambda([GetVerbosity]()
						{
							const ELogVerbosity::Type Verbosity = GetVerbosity();
							return Verbosity == ELogVerbosity::NoLogging ? FSlateColor(FLinearColor(0.3f, 0.3f, 0.3f, 1.f)) : GetVerbosityColor(Verbosity);
						}
					)
					.Font_Lambda([GetVerbosity]()
						{
							const ELogVerbosity::Type Verbosity = GetVerbosity();
							return Verbosity == ELogVerbosity::NoLogging ? FAppStyle::GetFontStyle("NormalFont") : GetVerbosityFont(Verbosity);
						}
					)
				]
			]
		]
	];
}

/**
 * Build the per-row label-toggle cell shared by the RecordingLabel and DisplayLabel columns: a single SCheckBox wrapped in a centered SBox.
 * RecordingLabel passes a real IsEnabled (gates on bSnapshotApplied + CanChange); DisplayLabel passes an empty TFunction to mean "always enabled" (local-authoritative path needs no gating).
 */
static TSharedRef<SWidget> MakeLabelCheckboxCell(
	const FName CategoryName,
	const TFunction<bool()>& IsEnabled,
	const TFunction<bool(FName)>& Get,
	const TFunction<void(FName, bool)>& Set)
{
	return SNew(SBox)
	.HAlign(HAlign_Center)
	[
		SNew(SCheckBox)
		.IsEnabled_Lambda([IsEnabled]()
		{
			return !IsEnabled || IsEnabled();
		})
		.IsChecked_Lambda([CategoryName, Get]()
		{
			return (Get && Get(CategoryName)) ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
		})
		.OnCheckStateChanged_Lambda([CategoryName, Set](const ECheckBoxState InState)
		{
			if (Set)
			{
				Set(CategoryName, InState == ECheckBoxState::Checked);
			}
		})
	];
}

class SLogCategoryFilterRow : public SMultiColumnTableRow<TSharedPtr<FLogCategoryFilterRow>>
{
public:
	SLATE_BEGIN_ARGS(SLogCategoryFilterRow) {}
		SLATE_ARGUMENT(TSharedPtr<FLogCategoryFilterRow>, Item)
		SLATE_ARGUMENT(TArray<TSharedPtr<ELogVerbosity::Type>>, VerbosityOptions)
		SLATE_ARGUMENT(TFunction<void(FName, ELogVerbosity::Type)>, OnSetRecordingVerbosity)
		// Decoupled from OnSetRecordingVerbosity so off/on cycles preserve the stored verbosity.
		SLATE_ARGUMENT(TFunction<void(FName, bool)>, OnSetShouldRecord)
		// Recording label column callbacks: remote-authoritative path, parallel to the verbosity callback above.
		SLATE_ARGUMENT(TFunction<void(FName, bool)>, OnSetRecordingLabel)
		SLATE_ARGUMENT(TFunction<bool(FName)>, GetRecordingLabel)
		// Display label column callbacks: local-authoritative (UVisualLoggerUserSettings), parallel to the recording-label callbacks above.
		SLATE_ARGUMENT(TFunction<void(FName, bool)>, OnSetDisplayLabel)
		SLATE_ARGUMENT(TFunction<bool(FName)>, GetDisplayLabel)
		// Race-prevention predicate: returns false when the session is mid-round-trip waiting on a remote response (FVLogExtensionSessionData::bPendingRefresh).
		// The recording cells AND this predicate into their IsEnabled gates so clicks during pending refresh don't queue contradictory commands.
		SLATE_ARGUMENT(TFunction<bool()>, CanChangeCategoryVerbosity)
		SLATE_STYLE_ARGUMENT(FTableRowStyle, RowStyle)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, const TSharedRef<STableViewBase>& InOwnerTable)
	{
		Item = InArgs._Item;
		VerbosityOptions = InArgs._VerbosityOptions;
		OnSetRecordingVerbosity = InArgs._OnSetRecordingVerbosity;
		OnSetShouldRecord = InArgs._OnSetShouldRecord;
		OnSetRecordingLabel = InArgs._OnSetRecordingLabel;
		GetRecordingLabel = InArgs._GetRecordingLabel;
		OnSetDisplayLabel = InArgs._OnSetDisplayLabel;
		GetDisplayLabel = InArgs._GetDisplayLabel;
		CanChangeCategoryVerbosity = InArgs._CanChangeCategoryVerbosity;

		SMultiColumnTableRow::Construct(
			SMultiColumnTableRow::FArguments()
			.Padding(FMargin(5, 2))
			.Style(InArgs._RowStyle),
			InOwnerTable);
	}

	virtual TSharedRef<SWidget> GenerateWidgetForColumn(const FName& InColumnId) override
	{
		const FName CategoryName = Item->CategoryName;

		if (InColumnId == ColumnIds::Category)
		{
			// No SBox padding wrapper: the row's outer Padding(5, 2) already provides the +5 px left indent that aligns row text with the header's HeaderContentPadding(5, 5).
			return SNew(STextBlock)
				.Text(FText::FromName(CategoryName))
				.ToolTipText(FText::FromName(CategoryName))
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
				.Font(FAppStyle::GetFontStyle("NormalFont"));
		}

		if (InColumnId == ColumnIds::Recording)
		{
			// Reads uncollapsed verbosity so the checkbox's on-toggle preserves the user's stored value.
			auto GetRecordingVerbosity = [Item = Item]()
			{
				return Item->GetStoredRecordingVerbosity();
			};

			auto SetRecordingVerbosity = [Item = Item, OnSet = OnSetRecordingVerbosity](const ELogVerbosity::Type InVerbosity)
			{
				// No optimistic local write - the row's verbosity is only updated once the server response arrives (via the Sync callback).
				if (OnSet)
				{
					OnSet(Item->CategoryName, InVerbosity);
				}
			};

			auto GetRecordingEnabled = [Item = Item]()
			{
				return Item->IsRecording();
			};

			auto SetRecordingEnabled = [Item = Item, OnSet = OnSetShouldRecord](const bool bShouldRecord)
			{
				if (OnSet)
				{
					OnSet(Item->CategoryName, bShouldRecord);
				}
			};

			// Combo enabled if the category is recording AND we are not mid-round-trip on a previous command.
			// The CanChange predicate gates against bPendingRefresh so a pending response cannot be raced by a fresh per-row click.
			auto CategoryRecordingEnabled = [Item = Item, CanChange = CanChangeCategoryVerbosity]()
			{
				return Item->IsRecording() && Item->bSnapshotApplied && (!CanChange || CanChange());
			};

			auto IsCheckboxEnabled = [Item = Item, CanChange = CanChangeCategoryVerbosity]()
			{
				return Item->bSnapshotApplied && (!CanChange || CanChange());
			};

			return MakeVerbosityCell(VerbosityOptions
				, GetRecordingVerbosity
				, SetRecordingVerbosity
				, GetRecordingEnabled
				, SetRecordingEnabled
				, CategoryRecordingEnabled
				, IsCheckboxEnabled);
		}

		if (InColumnId == ColumnIds::RecordingLabel)
		{
			// IsEnabled gates on category state being known AND not mid-pending-refresh; mirrors the recording-verbosity cell's enable rule.
			// HAlignCell(HAlign_Center) on the column slot already centers the cell; MakeLabelCheckboxCell adds no extra padding to preserve that.
			return MakeLabelCheckboxCell(
				CategoryName,
				[Item = Item, CanChange = CanChangeCategoryVerbosity]() { return Item->bSnapshotApplied && (!CanChange || CanChange()); },
				GetRecordingLabel,
				OnSetRecordingLabel);
		}

		if (InColumnId == ColumnIds::Display)
		{
			// Uncollapsed verbosity. UnknownVerbosity when no entry exists; on-toggle then assigns All.
			auto GetDisplayVerbosity = [CategoryName]()
			{
				if (const FVisualLoggerCategoryDisplayState* State = GetDefault<UVisualLoggerUserSettings>()->FindCategoryDisplayState(CategoryName))
				{
					return State->GetRenderingMaxVerbosity();
				}
				return UnknownVerbosity;
			};

			auto SetDisplayVerbosity = [CategoryName](const ELogVerbosity::Type InVerbosity)
			{
				GetMutableDefault<UVisualLoggerUserSettings>()->SetCategoryRenderingVerbosity(CategoryName, InVerbosity);
			};

			auto GetDisplayEnabled = [CategoryName]()
			{
				const FVisualLoggerCategoryDisplayState* State = GetDefault<UVisualLoggerUserSettings>()->FindCategoryDisplayState(CategoryName);
				return State != nullptr && State->bShouldRender;
			};

			auto SetDisplayEnabled = [CategoryName](const bool bShouldRender)
			{
				GetMutableDefault<UVisualLoggerUserSettings>()->SetCategoryShouldRender(CategoryName, bShouldRender);
			};

			auto CategoryDisplayEnabled = [CategoryName]()
			{
				const FVisualLoggerCategoryDisplayState* State = GetDefault<UVisualLoggerUserSettings>()->FindCategoryDisplayState(CategoryName);
				return State != nullptr && State->bShouldRender;
			};

			auto IsDisplayCheckboxEnabled = []()
			{
				return true;
			};

			return MakeVerbosityCell(VerbosityOptions
				, GetDisplayVerbosity
				, SetDisplayVerbosity
				, GetDisplayEnabled
				, SetDisplayEnabled
				, CategoryDisplayEnabled
				, IsDisplayCheckboxEnabled);
		}

		if (InColumnId == ColumnIds::DisplayLabel)
		{
			// Local-authoritative path (no remote round-trip), so the enable predicate is permissive (empty TFunction means always enabled)
			// - distinct from the recording-label cell which gates on session readiness.
			return MakeLabelCheckboxCell(CategoryName, /*IsEnabled=*/{}, GetDisplayLabel, OnSetDisplayLabel);
		}

		// Unknown column: return an empty placeholder so the table layout stays well-formed if a new column is added to the header but not yet wired here.
		return SNullWidget::NullWidget;
	}

private:
	TSharedPtr<FLogCategoryFilterRow> Item;
	TArray<TSharedPtr<ELogVerbosity::Type>> VerbosityOptions;
	TFunction<void(FName, ELogVerbosity::Type)> OnSetRecordingVerbosity;
	TFunction<void(FName, bool)> OnSetShouldRecord;
	TFunction<void(FName, bool)> OnSetRecordingLabel;
	TFunction<bool(FName)> GetRecordingLabel;
	TFunction<void(FName, bool)> OnSetDisplayLabel;
	TFunction<bool(FName)> GetDisplayLabel;
	TFunction<bool()> CanChangeCategoryVerbosity;
};

TSharedRef<ITableRow> SLogCategoryFilter::OnGenerateRow(TSharedPtr<FLogCategoryFilterRow> InItem, const TSharedRef<STableViewBase>& InTable)
{
	return SNew(SLogCategoryFilterRow, InTable)
		.Item(InItem)
		.VerbosityOptions(VerbosityOptions)
		.RowStyle(&RowStyle)
		.OnSetRecordingVerbosity([this](const FName InName, const ELogVerbosity::Type InVerbosity)
		{
			SetCategoryRecordingVerbosity(InName, InVerbosity);
		})
		.OnSetShouldRecord([this](const FName InName, const bool bShouldRecord)
		{
			SetCategoryShouldRecord(InName, bShouldRecord);
		})
		.OnSetRecordingLabel([this](const FName InName, const bool bRecordLabel)
		{
			SetCategoryShouldRecordLabel(InName, bRecordLabel);
		})
		.GetRecordingLabel([this](const FName InName)
		{
			return GetCategoryShouldRecordLabel(InName);
		})
		.OnSetDisplayLabel([](const FName InName, const bool bRenderLabel)
		{
			GetMutableDefault<UVisualLoggerUserSettings>()->SetCategoryShouldRenderLabel(InName, bRenderLabel);
		})
		.GetDisplayLabel([](const FName InName)
		{
			const FVisualLoggerCategoryDisplayState* State = GetDefault<UVisualLoggerUserSettings>()->FindCategoryDisplayState(InName);
			return State != nullptr && State->bRenderLabel;
		})
		.CanChangeCategoryVerbosity([this]()
		{
			return CanChangeCategoryVerbosity(NAME_None);
		});
}

void SLogCategoryFilter::RefreshCategoryList()
{
	AllCategories.Empty();

	auto InsertFunc = [&AllCategories = AllCategories](const FName& LogCategory)
		{
			int32 InsertIndex = 0;
			for (InsertIndex = AllCategories.Num() - 1; InsertIndex >= 0; --InsertIndex)
			{
				TSharedPtr<FLogCategoryFilterRow> CheckCategory = AllCategories[InsertIndex];
				// No duplicates
				if (!CheckCategory.IsValid() || CheckCategory->CategoryName == LogCategory)
				{
					return;
				}

				if (CheckCategory->CategoryName.Compare(LogCategory) < 0)
				{
					break;
				}
			}
			// PackedState defaults to FCategoryFilterPackedState::DefaultWord; bSnapshotApplied stays false until ApplyDebuggerDataToRows lands a remote response.
			// Column callbacks gate on Item->bSnapshotApplied to avoid acting on the not-yet-hydrated default.
			AllCategories.Insert(MakeShareable(new FLogCategoryFilterRow{ .CategoryName = LogCategory }), InsertIndex + 1);
		};

	// Seed from settings first so categories the user previously configured appear in the list even when
	// the analysis session has not yet observed them this run - e.g. before recording starts, or for
	// categories that only fire at specific in-game events.
	// The analysis session pass below adds any additional categories discovered in the trace, deduplicated by InsertFunc.
	// All three settings maps are walked so a category configured on ANY tier (project recording defaults, user recording override, or user display state) shows up in the list.
	const UVisualLoggerUserSettings* UserSettings = GetDefault<UVisualLoggerUserSettings>();
	const UVisualLoggerSettings* ProjectSettings = GetDefault<UVisualLoggerSettings>();
	for (const TPair<FName, FVisualLoggerCategoryDisplayState>& Pair : UserSettings->DisplayCategoryStates)
	{
		InsertFunc(Pair.Key);
	}
	for (const TPair<FName, FVisualLoggerCategoryRecordingState>& Pair : UserSettings->RecordingCategoryStates)
	{
		InsertFunc(Pair.Key);
	}
	if (ProjectSettings != nullptr)
	{
		for (const TPair<FName, FVisualLoggerCategoryRecordingState>& Pair : ProjectSettings->DefaultRecordingStates)
		{
			InsertFunc(Pair.Key);
		}
	}

	const IRewindDebugger* RewindDebugger = IRewindDebugger::Instance();
	if (const TraceServices::IAnalysisSession* Session = RewindDebugger ? RewindDebugger->GetAnalysisSession() : nullptr)
	{
		if (const IVisualLoggerProvider* VisualLoggerProvider = Session->ReadProvider<IVisualLoggerProvider>("VisualLoggerProvider"))
		{
			TraceServices::FProviderReadScopeLock ProviderReadScope(*VisualLoggerProvider);
			VisualLoggerProvider->EnumerateCategories([InsertFunc](const FName& Category)
				{
					InsertFunc(Category);
				});
		}
	}

	// Re-measure in case newly discovered categories are wider than the initial build-time measurement.
	// The column reads CategoryColumnWidth through a TAttribute<float> delegate on each ArrangeChildren pass,
	// so updating the member is enough; we just need to ask the header row to relayout.
	// SetColumnWidth is intentionally NOT used here - it overwrites the attribute binding with a static float,
	// which would freeze the column at the next-discovered-category-name's width and never grow again.
	const float PreviousWidth = CategoryColumnWidth;
	MeasureCategoryColumnWidth();
	if (HeaderRow && CategoryColumnWidth != PreviousWidth)
	{
		HeaderRow->Invalidate(EInvalidateWidgetReason::Layout);
	}

	// Fetch verbosity levels from the remote process
	SyncVerbosityLevels();

	// Reapply the current search text
	OnSearchTextChanged(SearchText);
}

void SLogCategoryFilter::SyncVerbosityLevels()
{
#if WITH_TRACE_BASED_DEBUGGERS

	// Default to NoConnection so any early return without an explicit assignment (no live session, empty category list, missing DebuggerData)
	// lands on the right slot rather than flashing a blank Ready widget.
	int32 SwitcherStateIndex = SwitcherSlotIndexForNoConnectionState;
	ON_SCOPE_EXIT
	{
		if (Switcher)
		{
			Switcher->SetActiveWidgetIndex(SwitcherStateIndex);
		}
	};

	const IRewindDebugger* RewindDebugger = IRewindDebugger::Instance();

	using namespace UE::TraceBasedDebuggers;
	const TSharedPtr<FRemoteSessionsManager> RemoteSessionsManager = FRewindDebuggerEngineEditorBridge::Get().GetSessionsManager();
	const TSharedPtr<FSessionInfo> SessionInfo = RewindDebugger ? RewindDebugger->GetSelectedDebugSessionInfo() : nullptr;

	if (!SessionInfo.IsValid() || !RemoteSessionsManager.IsValid())
	{
		// No live session: recording verbosity controls are unavailable, but display verbosity still works.
		// Show the category rows as long as there's analysis data to display; fall back to the no-connection placeholder only when there is truly nothing to show.
		const bool bHasDisplayableCategories = RewindDebugger && (RewindDebugger->GetAnalysisSession() != nullptr) && !AllCategories.IsEmpty();
		SetRecordingColumnVisibility(false);
		SwitcherStateIndex = bHasDisplayableCategories ? SwitcherSlotIndexForReadyState : SwitcherSlotIndexForNoConnectionState;
		return;
	}

	// Nothing to sync if the list of known categories is empty
	if (AllCategories.IsEmpty())
	{
		return;
	}

	FVLogExtensionSessionData* DebuggerData = GetVLogExtensionData();
	if (DebuggerData == nullptr)
	{
		return;
	}

	BeginPendingRefresh(*DebuggerData);

	// Snapshot-specific bookkeeping below: clear stale watchdog flags and stamp the request timestamp.
	// (BeginPendingRefresh handles bPendingRefresh + OnDataUpdated bind shared with the per-category command path.)

	// Clear any stale timeout from a previous sync attempt; the new request gets its own deadline.
	DebuggerData->bSnapshotTimedOut = false;

	// Invalidate the previous "snapshot received" state.
	// Without this, a Retry after a previous timeout (which set bSnapshotReceived=true to unblock the switcher) would re-register a watchdog that immediately
	// self-stops at its first tick because the flag is still set, leaving the widget stuck in Waiting if the remote remains unresponsive.
	DebuggerData->bSnapshotReceived = false;

	// Record the moment we publish the request so the timeout ticker can measure elapsed time independently
	// of when the widget was constructed or last rebound. 0.0 means no request in flight, so a real timestamp here unambiguously signals "request is in flight".
	DebuggerData->SnapshotRequestTimeSeconds = FPlatformTime::Seconds();

	// Hide the categories and display feedback for the waiting state
	SwitcherStateIndex = SwitcherSlotIndexForWaitingState;

	// Send the snapshot request - the response carries PackedState for every registered category
	// plus the bUseVerbosityFilterWhenRecording toggle in a single round-trip.
	RemoteSessionsManager->SendCommand(SessionInfo->Address, FVisualLoggerFilterSnapshotMessage{});

	// Arm the timeout watchdog. Unregister any previously-armed one first so rapid Retry clicks do not stack
	// parallel tickers; the prior one would self-stop on its next tick when bSnapshotReceived flips, but
	// the brief overlap is wasteful.
	if (SnapshotTimeoutHandle.IsValid())
	{
		UnRegisterActiveTimer(SnapshotTimeoutHandle.ToSharedRef());
	}
	SnapshotTimeoutHandle = RegisterActiveTimer(SnapshotTimeoutTickInterval
		, FWidgetActiveTimerDelegate::CreateSP(this, &SLogCategoryFilter::TickSnapshotTimeout));
#endif // WITH_TRACE_BASED_DEBUGGERS
}

EActiveTimerReturnType SLogCategoryFilter::TickSnapshotTimeout(double InCurrentTime, float InDeltaTime)
{
#if WITH_TRACE_BASED_DEBUGGERS
	FVLogExtensionSessionData* DebuggerData = GetVLogExtensionData();
	if (DebuggerData == nullptr)
	{
		return EActiveTimerReturnType::Stop;
	}

	// Response already landed (real snapshot or a previous timeout fired and stayed): nothing to watch for.
	if (DebuggerData->bSnapshotReceived)
	{
		return EActiveTimerReturnType::Stop;
	}

	// Either no request is in flight (SnapshotRequestTimeSeconds == 0) or we have not yet hit the grace period.
	if (DebuggerData->SnapshotRequestTimeSeconds <= 0.0)
	{
		return EActiveTimerReturnType::Stop;
	}

	const double Elapsed = FPlatformTime::Seconds() - DebuggerData->SnapshotRequestTimeSeconds;
	if (Elapsed < SnapshotResponseTimeoutSeconds)
	{
		return EActiveTimerReturnType::Continue;
	}

	// Timeout. Flip the switcher out of Waiting by setting bSnapshotReceived; ApplyDebuggerDataToRows reads
	// it and moves to the Ready slot with an empty mirror (no recording column, display-side filters still work).
	// bPendingRefresh is cleared so cells become interactive (recording column will be hidden, but the path is consistent).
	DebuggerData->bSnapshotTimedOut = true;
	DebuggerData->bSnapshotReceived = true;
	DebuggerData->bPendingRefresh = false;

	// The remote did not advertise recording or rendering support; default both flags to false so the UI hides every remote-driven control.
	DebuggerData->bRemoteRecordingSupported = false;
	DebuggerData->bRemoteRenderingSupported = false;
	ApplyDebuggerDataToRows();
#endif // WITH_TRACE_BASED_DEBUGGERS
	return EActiveTimerReturnType::Stop;
}

void SLogCategoryFilter::ApplyDebuggerDataToRows()
{
	bool bSnapshotReceived = false;
	if (FVLogExtensionSessionData* DebuggerData = GetVLogExtensionData())
	{
		for (const TSharedPtr<FLogCategoryFilterRow>& Item : AllCategories)
		{
			if (!Item)
			{
				continue;
			}
			if (const uint32* PackedState = DebuggerData->VisualLoggerCategoryFiltersByName.Find(Item->CategoryName))
			{
				Item->PackedState = *PackedState;
				Item->bSnapshotApplied = true;
			}
			// Intentionally no else-branch: per-category response handlers fire one at a time over the message bus, but the mirror is cumulative.
			// Categories that have not yet been observed keep their initial Item->bSnapshotApplied=false
			// (set at row construction in BuildCategoryRows) until their actual response lands.
		}
		bUsingVerbosityFilterWhenRecording = DebuggerData->bUsingVerbosityFilterWhenRecording;
		bSnapshotReceived = DebuggerData->bSnapshotReceived;
	}

	// Recording column visibility ANDs the user's primary toggle with the remote's reported capability.
	// On timeout (bRemoteRecordingSupported=false set by TickSnapshotTimeout) or render-only remotes,
	// we keep the column hidden even if bUsingVerbosityFilterWhenRecording is stale-true.
	const FVLogExtensionSessionData* CachedDebuggerData = GetVLogExtensionData();
	const bool bRemoteRecordingSupported = (CachedDebuggerData != nullptr) && CachedDebuggerData->bRemoteRecordingSupported;
	SetRecordingColumnVisibility(bUsingVerbosityFilterWhenRecording && bRemoteRecordingSupported);

	// Only flip to Ready once a full snapshot has been received. A state-change or per-category
	// response that lands ahead of the snapshot would otherwise reveal a list of rows that are
	// all still UnknownVerbosity. The switcher remains in Waiting until the snapshot fills the mirror.
	if (Switcher && bSnapshotReceived)
	{
		Switcher->SetActiveWidgetIndex(SwitcherSlotIndexForReadyState);
	}

	// Force row repaint after the switcher flip so mutated Item data is visible.
	if (ListView)
	{
		ListView->RequestListRefresh();
	}
}

#if WITH_TRACE_BASED_DEBUGGERS
void SLogCategoryFilter::BeginPendingRefresh(FVLogExtensionSessionData& DebuggerData)
{
	// Mark session data as pending response so cells gate their interactivity until the remote echo lands.
	DebuggerData.bPendingRefresh = true;

	// Register the response callback. OnDataUpdated is a single-slot FSimpleDelegate: every command site (snapshot fetch, primary-toggle, per-category)
	// binds the SAME ApplyDebuggerDataToRows helper so a narrower lambda from a later site cannot silently swallow an in-flight snapshot response.
	// ApplyDebuggerDataToRows is idempotent across both response shapes (snapshot vs. per-category response).
	DebuggerData.OnDataUpdated.BindSPLambda(this, [this]()
	{
		ApplyDebuggerDataToRows();
	});
}
#endif // WITH_TRACE_BASED_DEBUGGERS

void SLogCategoryFilter::SetUseVerbosityLevelFiltering(const bool bEnable)
{
#if WITH_TRACE_BASED_DEBUGGERS
	TSharedPtr<TraceBasedDebuggers::FRemoteSessionsManager> RemoteSessionsManager;
	TSharedPtr<TraceBasedDebuggers::FSessionInfo> SessionInfo;
	if (!GetActiveRemoteSession(RemoteSessionsManager, SessionInfo))
	{
		return;
	}

	FVLogExtensionSessionData* DebuggerData = GetVLogExtensionData();
	if (DebuggerData == nullptr)
	{
		return;
	}

	BeginPendingRefresh(*DebuggerData);

	// Hide the categories and display feedback for the waiting state
	if (Switcher)
	{
		Switcher->SetActiveWidgetIndex(SwitcherSlotIndexForWaitingState);
	}

	// Send command to enable/disable the filtering
	RemoteSessionsManager->SendCommand(SessionInfo->Address, FVerbosityFilteringStateChangeCommandMessage{ .bEnableFiltering = bEnable });
#endif // WITH_TRACE_BASED_DEBUGGERS
}

void SLogCategoryFilter::SetRecordingColumnVisibility(const bool bVisible)
{
	if (HeaderRow)
	{
		// The recording-label column tracks the recording column's visibility: when the primary toggle
		// is off the per-category record gate is bypassed anyway, so the label gate has no observable effect.
		HeaderRow->SetShowGeneratedColumn(ColumnIds::Recording, bVisible);
		HeaderRow->SetShowGeneratedColumn(ColumnIds::RecordingLabel, bVisible);
	}

	if (ListView)
	{
		ListView->RequestListRefresh();
	}
}

void SLogCategoryFilter::SetCategoryRecordingVerbosity(const FName InCategoryName, const ELogVerbosity::Type InVerbosity) const
{
#if WITH_TRACE_BASED_DEBUGGERS
	// Verbosity-only; the ShouldRecord bit is owned by SetCategoryShouldRecord.
	GetMutableDefault<UVisualLoggerUserSettings>()->SetCategoryRecordingVerbosity(InCategoryName, InVerbosity);

	TSharedPtr<TraceBasedDebuggers::FRemoteSessionsManager> RemoteSessionsManager;
	TSharedPtr<TraceBasedDebuggers::FSessionInfo> SessionInfo;
	if (!GetActiveRemoteSession(RemoteSessionsManager, SessionInfo))
	{
		return;
	}

	FVLogExtensionSessionData* DebuggerData = GetVLogExtensionData();
	if (DebuggerData == nullptr)
	{
		return;
	}

	// Mark session data as pending response
	DebuggerData->bPendingRefresh = true;

	// Hide the categories and display feedback for the waiting state
	if (Switcher)
	{
		Switcher->SetActiveWidgetIndex(SwitcherSlotIndexForWaitingState);
	}

	// No OnDataUpdated binding: the SyncVerbosityLevels callback bound on the last RefreshCategoryList stays
	// authoritative for whatever the server echoes back.
	// MirrorData=nullptr keeps the local mirror server-authoritative; FieldMask is verbosity-only so the
	// ShouldRecord bit (owned by SetCategoryShouldRecord) is not touched.
	constexpr uint16 FieldMask = static_cast<uint16>(VisualLogger::EFilterField::RecordingMaxVerbosity);
	Private::SendPerCategoryCommand(*RemoteSessionsManager, SessionInfo->Address, /*MirrorData=*/nullptr, InCategoryName, FieldMask,
		[InVerbosity](VisualLogger::FCategoryFilterPackedState& State)
		{
			State.SetRecordingMaxVerbosity(InVerbosity);
		});
#endif // WITH_TRACE_BASED_DEBUGGERS
}

ELogVerbosity::Type SLogCategoryFilter::GetCategoryRecordingVerbosity(const FName InCategoryName) const
{
	// Project the recording-side fields out of the unified PackedState mirror.
	// "ShouldRecord = false" maps to NoLogging in the widget surface (matches the projection ApplyDebuggerDataToRows applies to Item->Verbosity).
	// Categories absent from the mirror have not been observed in any snapshot or per-category response yet; surface UnknownVerbosity so the row renders "(unknown)".
	if (const FVLogExtensionSessionData* DebuggerData = GetVLogExtensionData())
	{
		if (const uint32* PackedState = DebuggerData->VisualLoggerCategoryFiltersByName.Find(InCategoryName))
		{
			const VisualLogger::FCategoryFilterPackedState FilterState(*PackedState);
			return FilterState.ShouldRecord() ? FilterState.GetRecordingMaxVerbosity() : ELogVerbosity::NoLogging;
		}
	}

	return UnknownVerbosity;
}

bool SLogCategoryFilter::CanChangeCategoryVerbosity(const FName InCategoryName) const
{
	// Shared gate for per-row and header-bulk recording controls.
	// Requires: active session, initial snapshot received (matches the per-row Item->bSnapshotApplied gate), no command in flight.
	// On snapshot timeout bSnapshotReceived flips to true but the recording column is hidden via SetRecordingColumnVisibility, so the predicate's "true" answer is unreachable from the UI.
	if (const FVLogExtensionSessionData* DebuggerData = GetVLogExtensionData())
	{
		if (!DebuggerData->bSnapshotReceived || DebuggerData->bPendingRefresh)
		{
			return false;
		}

		return true;
	}

	return false;
}

void SLogCategoryFilter::SendPerCategoryRecordingCommand(
	const FName CategoryName,
	const uint16 FieldMask,
	TFunctionRef<void(VisualLogger::FCategoryFilterPackedState&)> Mutate) const
{
#if WITH_TRACE_BASED_DEBUGGERS
	TSharedPtr<TraceBasedDebuggers::FRemoteSessionsManager> RemoteSessionsManager;
	TSharedPtr<TraceBasedDebuggers::FSessionInfo> SessionInfo;
	if (!GetActiveRemoteSession(RemoteSessionsManager, SessionInfo))
	{
		return;
	}
	// Optimistic local-mirror update so the header tri-state reflects the click immediately, rather than waiting for the message-bus round-trip.
	// The PerCategoryFilter response handler will overwrite this value on arrival, correcting if the remote disagreed.
	Private::SendPerCategoryCommand(*RemoteSessionsManager, SessionInfo->Address, GetVLogExtensionData(), CategoryName, FieldMask, Mutate);
#endif // WITH_TRACE_BASED_DEBUGGERS
}

void SLogCategoryFilter::ApplyBulkPerCategoryRecordingCommand(
	const uint16 FieldMask,
	TFunctionRef<void(VisualLogger::FCategoryFilterPackedState&)> Mutate) const
{
#if WITH_TRACE_BASED_DEBUGGERS
	TSharedPtr<TraceBasedDebuggers::FRemoteSessionsManager> RemoteSessionsManager;
	TSharedPtr<TraceBasedDebuggers::FSessionInfo> SessionInfo;
	if (!GetActiveRemoteSession(RemoteSessionsManager, SessionInfo))
	{
		return;
	}
	FVLogExtensionSessionData* DebuggerData = GetVLogExtensionData();
	for (const TSharedPtr<FLogCategoryFilterRow>& Item : FilteredCategories)
	{
		if (!Item)
		{
			continue;
		}
		Private::SendPerCategoryCommand(*RemoteSessionsManager, SessionInfo->Address, DebuggerData, Item->CategoryName, FieldMask, Mutate);
	}
#endif // WITH_TRACE_BASED_DEBUGGERS
}

void SLogCategoryFilter::SetCategoryShouldRecord(const FName InCategoryName, const bool bShouldRecord) const
{
#if WITH_TRACE_BASED_DEBUGGERS
	// Persist before the remote command so the toggle survives editor restart; mirrors SetCategoryRecordingVerbosity above.
	GetMutableDefault<UVisualLoggerUserSettings>()->SetCategoryShouldRecord(InCategoryName, bShouldRecord);

	SendPerCategoryRecordingCommand(
		InCategoryName,
		static_cast<uint16>(VisualLogger::EFilterField::ShouldRecord),
		[bShouldRecord](VisualLogger::FCategoryFilterPackedState& State)
		{
			State.SetShouldRecord(bShouldRecord);
		});
#endif // WITH_TRACE_BASED_DEBUGGERS
}

void SLogCategoryFilter::SetCategoryShouldRecordLabel(const FName InCategoryName, const bool bRecordLabel) const
{
#if WITH_TRACE_BASED_DEBUGGERS
	GetMutableDefault<UVisualLoggerUserSettings>()->SetCategoryShouldRecordLabel(InCategoryName, bRecordLabel);

	SendPerCategoryRecordingCommand(
		InCategoryName,
		static_cast<uint16>(VisualLogger::EFilterField::RecordLabel),
		[bRecordLabel](VisualLogger::FCategoryFilterPackedState& State)
		{
			State.SetShouldRecordLabel(bRecordLabel);
		});
#endif // WITH_TRACE_BASED_DEBUGGERS
}

bool SLogCategoryFilter::GetCategoryShouldRecordLabel(const FName InCategoryName) const
{
	if (FVLogExtensionSessionData* DebuggerData = GetVLogExtensionData())
	{
		if (const uint32* PackedState = DebuggerData->VisualLoggerCategoryFiltersByName.Find(InCategoryName))
		{
			const VisualLogger::FCategoryFilterPackedState FilterState(*PackedState);
			return FilterState.ShouldRecordLabel();
		}
	}
	return false;
}

void SLogCategoryFilter::ApplyBulkRecordingVerbosity(const ELogVerbosity::Type InVerbosity)
{
	// Bulk verbosity also flips ShouldRecord so picking a verbosity always implies "enable for that verbosity", matching the per-row picker semantics.
	// NoLogging here would not be a valid user pick (the bulk menu omits it), so we do not need a NoLogging branch.
	//
	// One per-category command is sent per filtered row rather than a single FVisualLoggerBulkFilterCommandMessage:
	// the bulk message hits EVERY registered category on the remote, but this menu is scoped to the search-filtered subset visible in the widget.
	// Sending N targeted commands preserves the "only what the user sees" semantic.
	//
	// Persist before fan-out so the bulk toggle survives editor restart.
	const bool bShouldRecord = (InVerbosity != ELogVerbosity::NoLogging);
	ApplyBulkRecordingSetting([InVerbosity, bShouldRecord](UVisualLoggerUserSettings& Settings, const FName CategoryName)
		{
			Settings.SetCategoryRecordingVerbosity(CategoryName, InVerbosity, /*bSaveConfig=*/false);
			Settings.SetCategoryShouldRecord(CategoryName, bShouldRecord, /*bSaveConfig=*/false);
		});

	constexpr uint16 FieldMask = static_cast<uint16>(VisualLogger::EFilterField::RecordingMaxVerbosity)
		| static_cast<uint16>(VisualLogger::EFilterField::ShouldRecord);
	ApplyBulkPerCategoryRecordingCommand(FieldMask,
		[InVerbosity, bShouldRecord](VisualLogger::FCategoryFilterPackedState& State)
		{
			State.SetRecordingMaxVerbosity(InVerbosity);
			State.SetShouldRecord(bShouldRecord);
		});
}

void SLogCategoryFilter::SetAllFilteredShouldRecord(const bool bShouldRecord)
{
	ApplyBulkRecordingSetting([bShouldRecord](UVisualLoggerUserSettings& Settings, const FName CategoryName)
		{
			Settings.SetCategoryShouldRecord(CategoryName, bShouldRecord, /*bSaveConfig=*/false);
		});

	ApplyBulkPerCategoryRecordingCommand(
		static_cast<uint16>(VisualLogger::EFilterField::ShouldRecord),
		[bShouldRecord](VisualLogger::FCategoryFilterPackedState& State)
		{
			State.SetShouldRecord(bShouldRecord);
		});
}

void SLogCategoryFilter::SetAllFilteredShouldRecordLabel(const bool bShouldRecordLabel)
{
	ApplyBulkRecordingSetting([bShouldRecordLabel](UVisualLoggerUserSettings& Settings, const FName CategoryName)
		{
			Settings.SetCategoryShouldRecordLabel(CategoryName, bShouldRecordLabel, /*bSaveConfig=*/false);
		});

	ApplyBulkPerCategoryRecordingCommand(
		static_cast<uint16>(VisualLogger::EFilterField::RecordLabel),
		[bShouldRecordLabel](VisualLogger::FCategoryFilterPackedState& State)
		{
			State.SetShouldRecordLabel(bShouldRecordLabel);
		});
}

void SLogCategoryFilter::ApplyBulkRecordingSetting(TFunctionRef<void(UVisualLoggerUserSettings&, FName)> ApplyOne) const
{
	// Recording-side parallel to ApplyBulkDisplaySetting. Pairs with ApplyBulkPerCategoryRecordingCommand: this writes the user-settings tier, that fans the change out to the remote.
	UVisualLoggerUserSettings* VisLogSettings = GetMutableDefault<UVisualLoggerUserSettings>();
	for (const TSharedPtr<FLogCategoryFilterRow>& Item : FilteredCategories)
	{
		if (!Item)
		{
			continue;
		}
		ApplyOne(*VisLogSettings, Item->CategoryName);
	}
	VisLogSettings->SaveConfig();
}

void SLogCategoryFilter::ApplyBulkDisplaySetting(TFunctionRef<void(UVisualLoggerUserSettings&, FName)> ApplyOne)
{
	// Display side is local-authoritative: UVisualLoggerUserSettings setters write the struct field, mirror to the FVisualLogger runtime registry,
	// and (when bSaveConfig is true) persist to ini.
	// Callers pass bSaveConfig=false on each ApplyOne invocation; this helper does the single trailing SaveConfig so the loop produces one ini write rather than N.
	UVisualLoggerUserSettings* VisLogSettings = GetMutableDefault<UVisualLoggerUserSettings>();
	for (const TSharedPtr<FLogCategoryFilterRow>& Item : FilteredCategories)
	{
		if (!Item)
		{
			continue;
		}
		ApplyOne(*VisLogSettings, Item->CategoryName);
	}
	VisLogSettings->SaveConfig();

	if (ListView)
	{
		ListView->RequestListRefresh();
	}
}

void SLogCategoryFilter::ApplyBulkRenderingVerbosity(const ELogVerbosity::Type Verbosity)
{
	// The bulk menu omits NoLogging so InVerbosity is always a real verbosity here; the verbosity setter implies "enable for that verbosity", matching the per-row picker semantics.
	// Label rendering is controlled independently via SetAllFilteredShouldRenderLabel.
	ApplyBulkDisplaySetting([Verbosity](UVisualLoggerUserSettings& Settings, const FName CategoryName)
	{
		Settings.SetCategoryShouldRender(CategoryName, true, /*bSaveConfig=*/false);
		Settings.SetCategoryRenderingVerbosity(CategoryName, Verbosity, /*bSaveConfig=*/false);
	});
}

void SLogCategoryFilter::SetAllFilteredShouldRender(const bool bShouldRender)
{
	ApplyBulkDisplaySetting([bShouldRender](UVisualLoggerUserSettings& Settings, const FName CategoryName)
	{
		Settings.SetCategoryShouldRender(CategoryName, bShouldRender, /*bSaveConfig=*/false);
	});
}

void SLogCategoryFilter::SetAllFilteredShouldRenderLabel(const bool bShouldRenderLabel)
{
	// Local-authoritative setter parallel to SetAllFilteredShouldRecordLabel (which uses the remote command bus).
	ApplyBulkDisplaySetting([bShouldRenderLabel](UVisualLoggerUserSettings& Settings, const FName CategoryName)
	{
		Settings.SetCategoryShouldRenderLabel(CategoryName, bShouldRenderLabel, /*bSaveConfig=*/false);
	});
}

ECategoryGroupState SLogCategoryFilter::ComputeFilteredRemoteTriState(TFunctionRef<bool(const VisualLogger::FCategoryFilterPackedState&)> BitPredicate) const
{
	// Recording state lives on the remote and is mirrored into VisualLoggerCategoryFiltersByName on snapshot/response.
	// Categories absent from the mirror (or with no debugger data at all) count as Off.
	FVLogExtensionSessionData* DebuggerData = GetVLogExtensionData();
	return TriState::Compute(FilteredCategories, [DebuggerData, &BitPredicate](const FName CategoryName)
	{
		if (DebuggerData == nullptr)
		{
			return false;
		}
		const uint32* PackedState = DebuggerData->VisualLoggerCategoryFiltersByName.Find(CategoryName);
		return PackedState != nullptr && BitPredicate(VisualLogger::FCategoryFilterPackedState(*PackedState));
	});
}

ECategoryGroupState SLogCategoryFilter::ComputeFilteredDisplayTriStateImpl(TFunctionRef<bool(const FVisualLoggerCategoryDisplayState&)> StatePredicate) const
{
	const UVisualLoggerUserSettings* VisLogSettings = GetDefault<UVisualLoggerUserSettings>();
	return TriState::Compute(FilteredCategories, [VisLogSettings, &StatePredicate](const FName CategoryName)
	{
		const FVisualLoggerCategoryDisplayState* State = VisLogSettings->FindCategoryDisplayState(CategoryName);
		return State != nullptr && StatePredicate(*State);
	});
}

ECategoryGroupState SLogCategoryFilter::ComputeFilteredRecordingTriState() const
{
	return ComputeFilteredRemoteTriState([](const VisualLogger::FCategoryFilterPackedState& State)
	{
		return State.ShouldRecord();
	});
}

ECategoryGroupState SLogCategoryFilter::ComputeFilteredRecordLabelTriState() const
{
	return ComputeFilteredRemoteTriState([](const VisualLogger::FCategoryFilterPackedState& State)
	{
		return State.ShouldRecordLabel();
	});
}

ECategoryGroupState SLogCategoryFilter::ComputeFilteredDisplayTriState() const
{
	return ComputeFilteredDisplayTriStateImpl([](const FVisualLoggerCategoryDisplayState& State)
	{
		return State.bShouldRender;
	});
}

ECategoryGroupState SLogCategoryFilter::ComputeFilteredDisplayLabelTriState() const
{
	return ComputeFilteredDisplayTriStateImpl([](const FVisualLoggerCategoryDisplayState& State)
	{
		return State.bRenderLabel;
	});
}

namespace ScalabilityMenu
{
	static const FName MenuName("RewindDebuggerVLog.ScalabilityMenu");

	// Lifecycle of the FUIAction-style submenu mirrors UE::UnrealEd::CreateToggleRealtimeEntry: ExecuteAction toggles, GetActionCheckState reads.
	FToolMenuEntry MakeCVarToggleEntry(FName EntryName, const TCHAR* CVarName, const FText& Label, const FText& Tooltip)
	{
		FToolUIAction Action;
		Action.ExecuteAction = FToolMenuExecuteAction::CreateLambda([CVarName](const FToolMenuContext&)
			{
				if (IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(CVarName))
				{
					CVar->SetWithCurrentPriority(CVar->GetInt() == 0 ? 1 : 0);
				}
			});
		Action.GetActionCheckState = FToolMenuGetActionCheckState::CreateLambda([CVarName](const FToolMenuContext&)
			{
				const IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(CVarName);
				return (CVar && CVar->GetInt() != 0) ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
			});
		return FToolMenuEntry::InitMenuEntry(EntryName, Label, Tooltip, FSlateIcon(), Action, EUserInterfaceActionType::ToggleButton);
	}

	template <typename TValue>
	TSharedRef<SWidget> MakeSpinBoxRow(
		const FText& Label,
		const FText& Tooltip,
		const TCHAR* CVarName,
		TValue SliderMin,
		TValue SliderMax,
		TValue DefaultValue)
	{
		constexpr float RowMinWidth = 220.f;
		constexpr float RowVPadding = 4.f;
		constexpr float RowHPadding = 8.f;
		return SNew(SBox)
		.Padding(FMargin(RowHPadding, RowVPadding))
		.MinDesiredWidth(RowMinWidth)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(FMargin(0.f, 0.f, RowHPadding, 0.f))
			[
				SNew(STextBlock).Text(Label)
			]
			+ SHorizontalBox::Slot()
			.FillWidth(1.f)
			.VAlign(VAlign_Center)
			[
				SNew(SSpinBox<TValue>)
				.MinValue(SliderMin)
				.MaxValue(SliderMax)
				.MinSliderValue(SliderMin)
				.MaxSliderValue(SliderMax)
				.ToolTipText(Tooltip)
				.Value_Lambda([CVarName, DefaultValue]() -> TValue
					{
						const IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(CVarName);
						if constexpr (std::is_same_v<TValue, float>)
						{
							return CVar ? CVar->GetFloat() : DefaultValue;
						}
						else
						{
							return CVar ? CVar->GetInt() : DefaultValue;
						}
					})
				.OnValueChanged_Lambda([CVarName](const TValue NewValue)
					{
						if (IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(CVarName))
						{
							CVar->SetWithCurrentPriority(NewValue);
						}
					})
			]
		];
	}

	void RegisterIfNeeded()
	{
		UToolMenus* ToolMenus = UToolMenus::Get();
		if (ToolMenus == nullptr || ToolMenus->IsMenuRegistered(MenuName))
		{
			return;
		}

		UToolMenu* Menu = ToolMenus->RegisterMenu(MenuName, NAME_None, EMultiBoxType::Menu, /*bWarnIfAlreadyRegistered*/ false);
		Menu->bShouldCloseWindowAfterMenuSelection = false;

		FToolMenuSection& ScalabilitySection = Menu->FindOrAddSection(TEXT("Scalability"), LOCTEXT("ScalabilityMenuSection", "Visual log debug shape"));
		ScalabilitySection.AddEntry(MakeCVarToggleEntry(
			TEXT("TransparencyEnabled"),
			DebugDraw::CVarNames::TransparencyEnabled,
			LOCTEXT("TransparencyEnabled", "Transparency Enabled"),
			LOCTEXT("TransparencyEnabledTooltip", "When on (default), VLog shapes honor their submitted alpha and use the translucent render passes.\n"
				"Disable to clamp every submitted alpha to 255 - skips the translucent sort + draw at the cost of fully-opaque shapes.\n"
				"Mirrors UE.DebugDraw.TransparencyEnabled CVar.")));
		ScalabilitySection.AddEntry(MakeCVarToggleEntry(
			TEXT("WorldDepthEnabled"),
			DebugDraw::CVarNames::WorldDepthEnabled,
			LOCTEXT("WorldDepth", "World Depth Enabled"),
			LOCTEXT("WorldDepthTooltip", "Honor world depth for occluded shapes.\n"
				"Disable to skip the scene-depth-copy pass and render every shape on top.\n"
				"Mirrors UE.DebugDraw.WorldDepthEnabled.")));
		ScalabilitySection.AddEntry(MakeCVarToggleEntry(
			TEXT("SolidOutline"),
			DebugDraw::CVarNames::SolidOutline,
			LOCTEXT("SolidOutline", "Solid Outline"),
			LOCTEXT("SolidOutlineTooltip", "Draw the wireframe outline on top of Solid* shapes.\n"
				"Disable to save line entries in solid-heavy scenes.\n"
				"Mirrors UE.DebugDraw.SolidOutline.")));

		// Slider range mirrors the runtime soft bounds (DebugDrawModule.cpp::ScaleSegments); the CVar accepts any float so console users can go outside this range.
		constexpr float SegmentMultiplierSliderMin = 0.25f;
		constexpr float SegmentMultiplierSliderMax = 2.0f;
		ScalabilitySection.AddEntry(FToolMenuEntry::InitWidget(
			TEXT("SegmentMultiplier"),
			MakeSpinBoxRow<float>(
				LOCTEXT("SegmentMultiplier", "Segment Multiplier"),
				LOCTEXT("SegmentMultiplierTooltip", "Multiplier applied to the segment count of every curved debug shape.\n"
					"Mirrors UE.DebugDraw.SegmentMultiplier."),
				DebugDraw::CVarNames::SegmentMultiplier,
				SegmentMultiplierSliderMin,
				SegmentMultiplierSliderMax,
				1.0f),
			FText::GetEmpty(),
			/*bNoIndent*/ true));

		ScalabilitySection.AddEntry(FToolMenuEntry::InitWidget(
			TEXT("SphereMaxSides"),
			MakeSpinBoxRow<int32>(
				LOCTEXT("SphereMaxSides", "Sphere Max Sides"),
				LOCTEXT("SphereMaxSidesTooltip", "Hard cap on Sphere wireframe segment count (UV grid; cost is quadratic in N).\n"
					"Applied AFTER Segment Multiplier.\n"
					"Mirrors UE.DebugDraw.SphereMaxSides."),
				DebugDraw::CVarNames::SphereMaxSides,
				UE::DebugDraw::SphereMaxSidesUserFloor,
				UE::DebugDraw::SphereMaxSidesUserCeiling,
				12),
			FText::GetEmpty(),
			/*bNoIndent*/ true));
	}
} // namespace ScalabilityMenu

namespace SettingsMenu
{
	static const FName MenuName("RewindDebuggerVLog.SettingsMenu");

	void RegisterIfNeeded()
	{
		UToolMenus* ToolMenus = UToolMenus::Get();
		if (ToolMenus == nullptr || ToolMenus->IsMenuRegistered(MenuName))
		{
			return;
		}

		UToolMenu* Menu = ToolMenus->RegisterMenu(MenuName, NAME_None, EMultiBoxType::Menu, /*bWarnIfAlreadyRegistered*/ false);
		Menu->bShouldCloseWindowAfterMenuSelection = true;

		// Single-section menu: pass FText() so no visible header renders (mirrors LevelEditorSubmenus::CreateGestureDirectionWidget at LevelEditorSubmenus.cpp:845).
		// The FName stays so menu-extension hooks can target the section.
		FToolMenuSection& Section = Menu->FindOrAddSection(TEXT("RelatedSettings"), FText());

		// Stateless lambdas convert to function pointers, so each settings link captures only the GetDefault accessor with no allocation.
		auto AddSettingsLink = [&Section](FName EntryName, const FText& Label, const FText& Tooltip, const UDeveloperSettings* (*GetSettings)())
			{
				FToolUIAction Action;
				Action.ExecuteAction = FToolMenuExecuteAction::CreateLambda([GetSettings](const FToolMenuContext&)
					{
						if (const UDeveloperSettings* Settings = GetSettings())
						{
							ISettingsModule& SettingsModule = FModuleManager::LoadModuleChecked<ISettingsModule>("Settings");
							SettingsModule.ShowViewer(Settings->GetContainerName(), Settings->GetCategoryName(), Settings->GetSectionName());
						}
					});
				Section.AddMenuEntry(EntryName, Label, Tooltip, FSlateIcon(), Action);
			};

		AddSettingsLink(
			TEXT("OpenRewindDebuggerVLogSettings"),
			LOCTEXT("OpenRewindDebuggerVLogSettings", "Rewind Debugger - Visual Logging (User)..."),
			LOCTEXT("OpenRewindDebuggerVLogSettingsTooltip", "Open the Rewind Debugger Visual Log settings panel (selected-objects scoping, HUD log lines)."),
			[]() -> const UDeveloperSettings* { return GetDefault<URewindDebuggerVLogSettings>(); });

		AddSettingsLink(
			TEXT("OpenVisualLoggerUserSettings"),
			LOCTEXT("OpenVisualLoggerUserSettings", "VisualLogger (User)..."),
			LOCTEXT("OpenVisualLoggerUserSettingsTooltip", "Open the per-user VisualLogger settings panel (display filters, per-category recording overrides)."),
			[]() -> const UDeveloperSettings* { return GetDefault<UVisualLoggerUserSettings>(); });

		AddSettingsLink(
			TEXT("OpenVisualLoggerSettings"),
			LOCTEXT("OpenVisualLoggerSettings", "VisualLogger (Project)..."),
			LOCTEXT("OpenVisualLoggerSettingsTooltip", "Open the project-wide VisualLogger settings panel (recording defaults, verbosity-filter policy)."),
			[]() -> const UDeveloperSettings* { return GetDefault<UVisualLoggerSettings>(); });
	}
} // namespace SettingsMenu

TSharedRef<SWidget> SLogCategoryFilter::BuildScalabilityMenu()
{
	// Throttling: the parent filter widget (wrapped in SMenuThrottleGuard at RewindDebuggerVLog.cpp) remains alive while this nested popup is open, so the editor keeps redrawing.
	ScalabilityMenu::RegisterIfNeeded();
	return UToolMenus::Get()->GenerateWidget(ScalabilityMenu::MenuName, FToolMenuContext());
}

TSharedRef<SWidget> SLogCategoryFilter::BuildSettingsMenu()
{
	SettingsMenu::RegisterIfNeeded();
	return UToolMenus::Get()->GenerateWidget(SettingsMenu::MenuName, FToolMenuContext());
}

} // UE::RewindDebugger
#undef LOCTEXT_NAMESPACE
