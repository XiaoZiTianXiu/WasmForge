// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "VisualDebugControlPanel.h"

#if UE_VISUAL_DEBUG_CONTROL_PANEL_ENABLED

#include "Containers/UnrealString.h"
#include "Debug/DebugDrawShapeSink.h"
#include "DebugDrawCVarNames.h"
#include "Features/IModularFeatures.h"
#include "HAL/IConsoleManager.h"
#include "Layout/Margin.h"
#include "Logging/LogVerbosity.h"
#include "Math/Vector2D.h"
#include "Misc/CoreDelegates.h"
#include "Misc/DelayedAutoRegister.h"
#include "SlateIM.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Styling/AppStyle.h"
#include "Styling/SlateTypes.h"
#include "Styling/StyleColors.h"
#include "Templates/UniquePtr.h"
#include "Types/SlateEnums.h"
#include "VisualLogger/VisualLogger.h"
#include "VisualLogger/VisualLoggerCategoryFilter.h"
#if UE_DEBUG_RECORDING_ENABLED
#include "VisualLogger/VisualLoggerSettings.h"
#endif
#if UE_DEBUG_RENDERING_ENABLED
// UVisualLoggerUserSettings owns the per-user persisted display-side state consumed by the rendering-verbosity toggle below.
#include "VisualLogger/VisualLoggerUserSettings.h"
#endif
#if WITH_EDITOR
// ISettingsModule deep-links to the project-settings page for VLog; the deep link is editor-only because ISettingsModule lives in the editor settings stack.
#include "ISettingsModule.h"
#include "Modules/ModuleManager.h"
#endif

namespace UE::VisualLogger::Private::ControlPanel
{

const FVector2f WindowSize(1280.0f, 820.0f);

const TArray<FString>& GetVerbosityOptions()
{
	// Index == ELogVerbosity::Type so combos roundtrip with a direct cast.
	static const TArray<FString> Options = []()
	{
		TArray<FString> Result;
		Result.Reserve(ELogVerbosity::NumVerbosity);
		for (int32 Verb = ELogVerbosity::NoLogging; Verb < ELogVerbosity::NumVerbosity; ++Verb)
		{
			Result.Emplace(::ToString(static_cast<ELogVerbosity::Type>(Verb)));
		}
		return Result;
	}();
	return Options;
}

ELogVerbosity::Type OptionIndexToVerbosity(const int32 Index)
{
	const int32 Clamped = FMath::Clamp(Index, 0, static_cast<int32>(ELogVerbosity::NumVerbosity) - 1);
	return static_cast<ELogVerbosity::Type>(Clamped);
}

// CVar row helpers: per-frame read + draw + write-back via Set(ECVF_SetByConsole) so FConsoleVariableDelegate fires.
// Shows "(unavailable)" when the lookup returns null (DebugDraw module not loaded yet).
//
// FindConsoleVariable is called per row per frame; bTrackFrequentCalls=false bypasses IConsoleManager's "many FindConsoleObject() calls" warning.

constexpr float CVarLabelColumnWidth = 220.f;
constexpr float CVarValueColumnWidth = 200.f;
// Subsection-level indent for rows nested under a DrawSubsectionHeader (which itself sits at 12 px); doubles the header indent so the row hierarchy reads at a glance.
constexpr float CVarRowSubsectionIndentPx = 24.f;

// Shared column widths for the VLog tab's bulk-apply arms + category grid. Lifted to namespace scope so DrawBulkApplyArm can reuse them without per-call plumbing.
constexpr float BulkArmLabelColumnWidth = 80.0f;
constexpr float BulkVerbosityColumnWidth = 150.0f;

// Two preambles cover ~95% of the inline row cells: vertically-centered auto-size, or fully-centered auto-size (header icons / grid cells).
inline void LayoutVCenter()
{
	SlateIM::AutoSize();
	SlateIM::VAlign(VAlign_Center);
}

inline void LayoutCenter()
{
	SlateIM::AutoSize();
	SlateIM::HAlign(HAlign_Center);
	SlateIM::VAlign(VAlign_Center);
}

// Inline-code background for the trailing CVar name. Faint fill, no border, zero radius - reads as an identifier token, not a button (border + radius is what signaled "press me" on earlier iterations).
const FSlateBrush* GetCVarPillBrush()
{
	static const FSlateRoundedBoxBrush Brush(FLinearColor(0.47f, 0.57f, 0.71f, 0.13f), /*Radius=*/0.f, FLinearColor::Transparent, /*Outline=*/0.f);
	return &Brush;
}

const FTextBlockStyle& GetCVarPillTextStyle()
{
	static const FTextBlockStyle Style = []()
	{
		FTextBlockStyle Out = FAppStyle::Get().GetWidgetStyle<FTextBlockStyle>("MonospacedText");
		Out.SetColorAndOpacity(FLinearColor(0.75f, 0.8f, 0.9f, 1.0f));
		return Out;
	}();
	return Style;
}

// RAII wrapper around SlateIM::Begin/EndDisabledState. SlateIM's flag is single-bool, not stacked (SlateIMManager.h:bCurrentEnabledState); EndDisabledState unconditionally sets the flag to true, so nested FScopedDisabled instances can only coexist when their conditions are mutually exclusive (only one ever activates per scope nesting).
struct FScopedDisabled
{
	explicit FScopedDisabled(const bool bDisable)
		: bApplied(bDisable)
	{
		if (bApplied)
		{
			SlateIM::BeginDisabledState();
		}
	}
	~FScopedDisabled()
	{
		if (bApplied)
		{
			SlateIM::EndDisabledState();
		}
	}
	FScopedDisabled(const FScopedDisabled&) = delete;
	FScopedDisabled& operator=(const FScopedDisabled&) = delete;
private:
	bool bApplied;
};

// Shared scaffolding for the three CVar row helpers: Label / value-or-unavailable / CVar-name pill. ValueWidget is invoked only when the CVar resolves, with the live IConsoleVariable in hand.
// MinValueColumnWidth > 0 reserves a fixed width for the value cell so trailing CVar-name pills align across rows; pass 0 to let the value cell shrink to its widget (preferred when only a few rows share the section).
template <typename ValueWidgetFunc>
void DrawCVarRow(const TCHAR* CVarName, const TCHAR* Label, const float LeftIndentPx, const float MinValueColumnWidth, ValueWidgetFunc&& ValueWidget)
{
	SlateIM::HAlign(HAlign_Fill);
	SlateIM::Padding(FMargin(LeftIndentPx, 2.f, 0.f, 0.f));
	SlateIM::BeginHorizontalStack();
	{
		LayoutVCenter();
		SlateIM::MinWidth(CVarLabelColumnWidth);
		SlateIM::Text(Label);

		IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(CVarName, /*bTrackFrequentCalls=*/false);
		if (CVar != nullptr)
		{
			LayoutVCenter();
			if (MinValueColumnWidth > 0.f)
			{
				SlateIM::MinWidth(MinValueColumnWidth);
			}
			SlateIM::SetToolTip(CVar->GetHelp());
			ValueWidget(*CVar);
		}
		else
		{
			LayoutVCenter();
			if (MinValueColumnWidth > 0.f)
			{
				SlateIM::MinWidth(MinValueColumnWidth);
			}
			SlateIM::Text(TEXT("(unavailable)"));
		}

		LayoutVCenter();
		SlateIM::Padding(FMargin(8.f, 0.f, 0.f, 0.f));
		SlateIM::BeginBorder(GetCVarPillBrush(), {.ContentPadding = FMargin(8.f, 1.f, 8.f, 1.f)});
		{
			const FTextBlockStyle& PillStyle = GetCVarPillTextStyle();
			SlateIM::Text(CVarName, PillStyle.ColorAndOpacity, &PillStyle);
		}
		SlateIM::EndBorder();
	}
	SlateIM::EndHorizontalStack();
}

inline void DrawCVarBoolRow(const TCHAR* CVarName, const TCHAR* Label, const float LeftIndentPx = 0.f, const float MinValueColumnWidth = CVarValueColumnWidth)
{
	DrawCVarRow(CVarName, Label, LeftIndentPx, MinValueColumnWidth, [](IConsoleVariable& CVar)
	{
		bool Value = CVar.GetBool();
		if (SlateIM::CheckBox(Value))
		{
			CVar.Set(Value, ECVF_SetByConsole);
		}
	});
}

inline void DrawCVarIntRow(const TCHAR* CVarName, const TCHAR* Label, const float LeftIndentPx = 0.f, const TOptional<int32> Min = {}, const TOptional<int32> Max = {}, const float MinValueColumnWidth = CVarValueColumnWidth)
{
	DrawCVarRow(CVarName, Label, LeftIndentPx, MinValueColumnWidth, [&](IConsoleVariable& CVar)
	{
		int32 Value = CVar.GetInt();
		if (SlateIM::SpinBox(Value, Min, Max))
		{
			CVar.Set(Value, ECVF_SetByConsole);
		}
	});
}

inline void DrawCVarFloatRow(const TCHAR* CVarName, const TCHAR* Label, const float LeftIndentPx = 0.f, const TOptional<float> Min = {}, const TOptional<float> Max = {}, const float MinValueColumnWidth = CVarValueColumnWidth)
{
	DrawCVarRow(CVarName, Label, LeftIndentPx, MinValueColumnWidth, [&](IConsoleVariable& CVar)
	{
		float Value = CVar.GetFloat();
		if (SlateIM::SpinBox(Value, Min, Max))
		{
			CVar.Set(Value, ECVF_SetByConsole);
		}
	});
}

// "NormalFontBold" is in StarshipCoreStyle (runtime); "BoldFont" is editor-only and degrades silently in cooked builds.
const FTextBlockStyle& GetSectionHeaderStyle()
{
	static const FTextBlockStyle Style = []()
	{
		FTextBlockStyle Out;
		FSlateFontInfo BoldFont = FAppStyle::GetFontStyle("NormalFontBold");
		BoldFont.Size = 13;
		Out.SetFont(BoldFont);
		Out.SetColorAndOpacity(FLinearColor(0.95f, 0.85f, 0.55f, 1.0f));
		return Out;
	}();
	return Style;
}

void DrawSectionHeader(const TCHAR* Title)
{
	SlateIM::HAlign(HAlign_Fill);
	SlateIM::Padding(FMargin(0.f, 12.f, 0.f, 4.f));
	// 3-arg overload required: the 2-arg form forces FSlateColor::UseForeground(), which STextBlock::SetColorAndOpacity then writes over the style's ColorAndOpacity (see SlateIM_Widgets.cpp).
	const FTextBlockStyle& Style = GetSectionHeaderStyle();
	SlateIM::Text(Title, Style.ColorAndOpacity, &Style);
}

// Lighter / smaller header for nested categories under a section.
// Demoted vs DrawSectionHeader so two-level hierarchies (e.g. DebugDraw tab: plugin -> Capacity / Render quality / Shader-text) read at a glance.
const FTextBlockStyle& GetSubsectionHeaderStyle()
{
	static const FTextBlockStyle Style = []()
	{
		FTextBlockStyle Out;
		FSlateFontInfo BoldFont = FAppStyle::GetFontStyle("NormalFontBold");
		BoldFont.Size = 11;
		Out.SetFont(BoldFont);
		Out.SetColorAndOpacity(FLinearColor(0.75f, 0.75f, 0.75f, 1.0f));
		return Out;
	}();
	return Style;
}

void DrawSubsectionHeader(const TCHAR* Title)
{
	SlateIM::HAlign(HAlign_Fill);
	SlateIM::Padding(FMargin(12.f, 8.f, 0.f, 2.f));
	// See DrawSectionHeader for why the color is passed explicitly via the 3-arg overload.
	const FTextBlockStyle& Style = GetSubsectionHeaderStyle();
	SlateIM::Text(Title, Style.ColorAndOpacity, &Style);
}

// 1-px-tall horizontal divider used to break the Categories tab into bands; HAlign_Fill stretches horizontally, DesiredSize.Y pins height.
void DrawSectionSeparator()
{
	SlateIM::HAlign(HAlign_Fill);
	SlateIM::Padding(FMargin(0.f, 8.f));
	SlateIM::Image(FSlateColor(FLinearColor(1.f, 1.f, 1.f, 0.12f)), FVector2D(1.f, 1.f));
}

// Bold, small, muted - sits one level below DrawSubsectionHeader so the column header reads as a structural cue, not another section.
const FTextBlockStyle& GetCVarColumnHeaderStyle()
{
	static const FTextBlockStyle Style = []()
	{
		FTextBlockStyle Out;
		FSlateFontInfo BoldFont = FAppStyle::GetFontStyle("NormalFontBold");
		BoldFont.Size = 9;
		Out.SetFont(BoldFont);
		Out.SetColorAndOpacity(FLinearColor(0.55f, 0.6f, 0.7f, 1.0f));
		return Out;
	}();
	return Style;
}

// Column header row matching the layout used by DrawCVarRow: [Setting] [Value] [Console variable]. Sits at the same indent as the rows below so the three columns line up.
void DrawCVarColumnHeader(const float LeftIndentPx = 0.f, const float MinValueColumnWidth = CVarValueColumnWidth)
{
	const FTextBlockStyle& Style = GetCVarColumnHeaderStyle();
	SlateIM::HAlign(HAlign_Fill);
	SlateIM::Padding(FMargin(LeftIndentPx, 6.f, 0.f, 2.f));
	SlateIM::BeginHorizontalStack();
	{
		LayoutVCenter();
		SlateIM::MinWidth(CVarLabelColumnWidth);
		SlateIM::Text(TEXT("Setting"), Style.ColorAndOpacity, &Style);

		LayoutVCenter();
		SlateIM::MinWidth(MinValueColumnWidth);
		SlateIM::Text(TEXT("Value"), Style.ColorAndOpacity, &Style);

		LayoutVCenter();
		SlateIM::Padding(FMargin(8.f, 0.f, 0.f, 0.f));
		SlateIM::Text(TEXT("Console variable"), Style.ColorAndOpacity, &Style);
	}
	SlateIM::EndHorizontalStack();
}

// Module-scope ownership; panel is constructed at EndOfEngineInit (after Slate is up) and torn down at OnPreExit.
TUniquePtr<FVisualDebugControlPanel> GControlPanel;

// AUTORTFM_DISABLE required as the lambda + destructor touch the AUTORTFM_DISABLE class.
AUTORTFM_DISABLE void DestroyControlPanel()
{
	GControlPanel.Reset();
}

FDelayedAutoRegisterHelper GControlPanelAutoRegister(
	EDelayedRegisterRunPhase::EndOfEngineInit,
	[] AUTORTFM_DISABLE ()
	{
		// Guards Live-Coding re-fire AND doubles as OnPreExit-subscription guard (panel lives for the process).
		// Edge case unprotected: a manual Destroy then a re-fire would add a duplicate OnPreExit entry; harmless (both Resets are no-ops on null), no current path triggers it.
		if (!GControlPanel)
		{
			GControlPanel = MakeUnique<FVisualDebugControlPanel>();
			FCoreDelegates::OnPreExit.AddStatic(&DestroyControlPanel);
		}
	});

} // namespace UE::VisualLogger::Private::ControlPanel

FVisualDebugControlPanel::FVisualDebugControlPanel()
	: FSlateIMWindowBase(
		TEXT("Visual Debug Control Panel"),
		UE::VisualLogger::Private::ControlPanel::WindowSize,
		TEXT("vislog.ToggleControlPanel"),
		TEXT("Toggle a SlateIM control panel that surfaces every per-category VLog filter and every UE::DebugDraw runtime CVar in a single tabbed UI."))
{
}

void FVisualDebugControlPanel::EnableWidget()
{
	// Re-snapshot when the window is opened: console commands or the message bus may
	// have mutated the filter rows while the window was hidden.
	bNeedsSnapshotRefresh = true;
	FSlateIMWindowBase::EnableWidget();
}

void FVisualDebugControlPanel::RefreshSnapshot()
{
	using namespace UE::VisualLogger::Private::ControlPanel;

	TArray<TPair<FName, uint32>> Snapshot;
	FVisualLogger::SnapshotCategoryFilters(Snapshot);

	Entries.Reset();
	Entries.Reserve(Snapshot.Num());
	for (const TPair<FName, uint32>& Row : Snapshot)
	{
		const UE::VisualLogger::FCategoryFilterPackedState State(Row.Value);
		FFilterEntry Entry;
		Entry.CategoryName = Row.Key;
		Entry.DisplayName = Row.Key.ToString();
		Entry.bShouldRecord = State.ShouldRecord();
		Entry.bShouldRender = State.ShouldRender();
		Entry.bRecordLabel = State.ShouldRecordLabel();
		Entry.bRenderLabel = State.ShouldRenderLabel();
		Entry.RecordingVerbosityIndex = static_cast<int32>(State.GetRecordingMaxVerbosity());
		Entry.RenderingVerbosityIndex = static_cast<int32>(State.GetRenderingMaxVerbosity());
		Entries.Emplace(MoveTemp(Entry));
	}

	Entries.Sort([](const FFilterEntry& A, const FFilterEntry& B)
	{
		return A.DisplayName < B.DisplayName;
	});

	bNeedsSnapshotRefresh = false;
	RefreshFilteredView();
}

void FVisualDebugControlPanel::RefreshFilteredView()
{
	FilteredIndices.Reset();
	FilteredIndices.Reserve(Entries.Num());

	const bool bHasFilter = !NameFilter.InputText.IsEmpty() && NameFilter.TextFilter.IsValid();
	for (int32 Index = 0; Index < Entries.Num(); ++Index)
	{
		if (!bHasFilter || NameFilter.TextFilter->PassesFilter(Entries[Index].DisplayName))
		{
			FilteredIndices.Add(Index);
		}
	}
}

void FVisualDebugControlPanel::ApplyBulkRecordingVerbosity(const int32 VerbosityIndex)
{
	using namespace UE::VisualLogger::Private::ControlPanel;

	const ELogVerbosity::Type Verbosity = OptionIndexToVerbosity(VerbosityIndex);
	for (const int32 EntryIndex : FilteredIndices)
	{
		if (Entries.IsValidIndex(EntryIndex))
		{
			FFilterEntry& Entry = Entries[EntryIndex];
			FVisualLogger::SetCategoryRecordingVerbosity(Entry.CategoryName, Verbosity);
			Entry.RecordingVerbosityIndex = VerbosityIndex;
		}
	}
}

void FVisualDebugControlPanel::ApplyBulkRenderingVerbosity(const int32 VerbosityIndex)
{
	using namespace UE::VisualLogger::Private::ControlPanel;

	const ELogVerbosity::Type Verbosity = OptionIndexToVerbosity(VerbosityIndex);
	for (const int32 EntryIndex : FilteredIndices)
	{
		if (Entries.IsValidIndex(EntryIndex))
		{
			FFilterEntry& Entry = Entries[EntryIndex];
			FVisualLogger::SetCategoryRenderingVerbosity(Entry.CategoryName, Verbosity);
			Entry.RenderingVerbosityIndex = VerbosityIndex;
		}
	}
}

void FVisualDebugControlPanel::SetAllFilteredShouldRecord(const bool bShouldRecord)
{
	for (const int32 EntryIndex : FilteredIndices)
	{
		if (Entries.IsValidIndex(EntryIndex))
		{
			FFilterEntry& Entry = Entries[EntryIndex];
			FVisualLogger::SetCategoryShouldRecord(Entry.CategoryName, bShouldRecord);
			Entry.bShouldRecord = bShouldRecord;
		}
	}
}

void FVisualDebugControlPanel::SetAllFilteredShouldRender(const bool bShouldRender)
{
	for (const int32 EntryIndex : FilteredIndices)
	{
		if (Entries.IsValidIndex(EntryIndex))
		{
			FFilterEntry& Entry = Entries[EntryIndex];
			FVisualLogger::SetCategoryShouldRender(Entry.CategoryName, bShouldRender);
			Entry.bShouldRender = bShouldRender;
		}
	}
}

void FVisualDebugControlPanel::SetAllFilteredRecordLabel(const bool bRecordLabel)
{
	for (const int32 EntryIndex : FilteredIndices)
	{
		if (Entries.IsValidIndex(EntryIndex))
		{
			FFilterEntry& Entry = Entries[EntryIndex];
			FVisualLogger::SetCategoryRecordLabel(Entry.CategoryName, bRecordLabel);
			Entry.bRecordLabel = bRecordLabel;
		}
	}
}

void FVisualDebugControlPanel::SetAllFilteredRenderLabel(const bool bRenderLabel)
{
	for (const int32 EntryIndex : FilteredIndices)
	{
		if (Entries.IsValidIndex(EntryIndex))
		{
			FFilterEntry& Entry = Entries[EntryIndex];
			FVisualLogger::SetCategoryRenderLabel(Entry.CategoryName, bRenderLabel);
			Entry.bRenderLabel = bRenderLabel;
		}
	}
}

void FVisualDebugControlPanel::DrawWindow(const float DeltaTime)
{
	// SlateIM tab hierarchy: TabGroup contains TabStacks (or TabSplitters); a TabStack contains the actual Tabs.
	// Tabs called directly inside TabGroup crash inside SImTabGroup::UpdateChild because the working stack is empty.
	SlateIM::HAlign(HAlign_Fill);
	SlateIM::VAlign(VAlign_Fill);
	SlateIM::Fill();
	SlateIM::Padding(FMargin(6.0f));
	SlateIM::BeginTabGroup(TEXT("VisualDebugControlPanel"));
	{
		SlateIM::BeginTabStack();
		{
			// EndTab must always be called, even when BeginTab returns false (the return value only signals whether the tab is foregrounded; the container push happens regardless).
			if (SlateIM::BeginTab(TEXT("Categories"), {.TabTitle = NSLOCTEXT("VisualDebugControlPanel", "VisualLoggerSpecificTab", "Visual Logger")}))
			{
				DrawVLogSpecificTab(DeltaTime);
			}
			SlateIM::EndTab();

			if (SlateIM::BeginTab(TEXT("DebugDraw"), {.TabTitle = NSLOCTEXT("VisualDebugControlPanel", "DebugDrawTab", "DebugDraw")}))
			{
				DrawDebugDrawTab();
			}
			SlateIM::EndTab();
		}
		SlateIM::EndTabStack();
	}
	SlateIM::EndTabGroup();
}

void FVisualDebugControlPanel::DrawBulkApplyArm(const TCHAR* ArmLabel,
	const bool bVerbosityActive,
	int32& BulkVerbosityIndex,
	const TArray<FString>& VerbosityOptions,
	const bool bHasFilteredRows,
	TFunctionRef<void(int32)> ApplyVerbosity,
	TFunctionRef<void(bool)> SetAll,
	TFunctionRef<void(bool)> SetAllLabels)
{
	using namespace UE::VisualLogger::Private::ControlPanel;

	SlateIM::HAlign(HAlign_Fill);
	SlateIM::Padding(FMargin(0.0f, 4.0f, 0.0f, 0.0f));
	SlateIM::BeginHorizontalStack();
	{
		LayoutVCenter();
		SlateIM::MinWidth(BulkArmLabelColumnWidth);
		SlateIM::Text(ArmLabel);

		// Verbosity combo: gated by the primary toggle; the cap is ignored at runtime when the toggle is off.
		// The Apply Verbosity button sits OUTSIDE this scope so the button's internal EndDisabledState (SlateIM_Widgets.cpp:362, unconditional flag=true) cannot prematurely clear FScopedDisabled's disabled state; instead the button folds bVerbosityActive into its own .bEnabled gate.
		{
			FScopedDisabled DisabledScope(!bVerbosityActive);
			LayoutVCenter();
			SlateIM::Padding(FMargin(6.0f, 0.0f, 0.0f, 0.0f));
			SlateIM::MinWidth(BulkVerbosityColumnWidth);
			// bForceRefresh=false: option list is constant; passing true would discard in-flight clicks (see ComboBox_Impl).
			SlateIM::ComboBox(VerbosityOptions, BulkVerbosityIndex, false);
		}

		LayoutVCenter();
		SlateIM::Padding(FMargin(6.0f, 0.0f, 0.0f, 0.0f));
		if (SlateIM::Button(TEXT("Apply verbosity"), {.bEnabled = bVerbosityActive && bHasFilteredRows}))
		{
			ApplyVerbosity(BulkVerbosityIndex);
		}

		// Trailing buttons sit outside any FScopedDisabled scope; SlateIM::Button({.bEnabled=false}) wraps with paired Begin/End (SlateIM_Widgets.cpp:317/362) and EndDisabledState unconditionally sets bCurrentEnabledState=true - no outer disabled state exists here for End to corrupt.
		LayoutVCenter();
		SlateIM::Padding(FMargin(12.0f, 0.0f, 0.0f, 0.0f));
		if (SlateIM::Button(TEXT("Enable all"), {.bEnabled = bHasFilteredRows}))
		{
			SetAll(true);
		}

		LayoutVCenter();
		SlateIM::Padding(FMargin(6.0f, 0.0f, 0.0f, 0.0f));
		if (SlateIM::Button(TEXT("Disable all"), {.bEnabled = bHasFilteredRows}))
		{
			SetAll(false);
		}

		LayoutVCenter();
		SlateIM::Padding(FMargin(12.0f, 0.0f, 0.0f, 0.0f));
		if (SlateIM::Button(TEXT("Enable labels"), {.bEnabled = bHasFilteredRows}))
		{
			SetAllLabels(true);
		}

		LayoutVCenter();
		SlateIM::Padding(FMargin(6.0f, 0.0f, 0.0f, 0.0f));
		if (SlateIM::Button(TEXT("Disable labels"), {.bEnabled = bHasFilteredRows}))
		{
			SetAllLabels(false);
		}
	}
	SlateIM::EndHorizontalStack();
}

void FVisualDebugControlPanel::DrawVLogSpecificTab(const float DeltaTime)
{
	using namespace UE::VisualLogger::Private::ControlPanel;

	// VLog-only knobs only (pure DrawDebug knobs live in the DebugDraw tab).
	// Two rendering-pipeline toggles grouped here: live immediate render (UE_VLOG_* path) + replay shader pipeline (SVisualLogger UI scrub path).
	{
		DrawSectionHeader(TEXT("Rendering pipeline"));

		// Both toggles route through the DebugDraw plugin; when UE.DebugDraw.Enabled is 0 the plugin discards every submission so neither toggle has visible effect.
		IConsoleVariable* DebugDrawEnabledCVar = IConsoleManager::Get().FindConsoleVariable(UE::DebugDraw::CVarNames::Enabled, /*bTrackFrequentCalls=*/false);
		const bool bDebugDrawEnabled = (DebugDrawEnabledCVar == nullptr) || DebugDrawEnabledCVar->GetBool();
		const bool bShapeSinkAvailable = IModularFeatures::Get().IsModularFeatureAvailable(IDebugDrawShapeSink::GetModularFeatureName());
		// Flat single-flag disabled regions (SlateIM Begin/End is not stacked - SlateIMManager.h:bCurrentEnabledState). Both row-gates fold every relevant dependency.
		const bool bImmediateRowEnabled    = bDebugDrawEnabled;
		const bool bShaderPipelineEnabled  = bDebugDrawEnabled && bShapeSinkAvailable;

#if UE_DEBUG_RENDERING_ENABLED
		// Live UE_VLOG_* shapes render during emit when this is on.
		// CVar lookup with FVisualLogger::SetImmediateRenderEnabled fallback for the no-CVar-registered startup window (atomic-only safety net).
		{
			FScopedDisabled DisabledScope(!bImmediateRowEnabled);
			SlateIM::HAlign(HAlign_Fill);
			SlateIM::Padding(FMargin(0.f, 2.f));
			SlateIM::BeginHorizontalStack();
			{
				LayoutVCenter();
				SlateIM::MinWidth(CVarLabelColumnWidth);
				SlateIM::Text(TEXT("Immediate render"));

				bool bImmediateRender = FVisualLogger::IsImmediateRenderEnabled();
				LayoutVCenter();
				if (SlateIM::CheckBox(bImmediateRender))
				{
					if (IConsoleVariable* ImmediateRenderCVar = IConsoleManager::Get().FindConsoleVariable(TEXT("vislog.ImmediateRender")))
					{
						ImmediateRenderCVar->Set(bImmediateRender, ECVF_SetByConsole);
					}
					else
					{
						FVisualLogger::SetImmediateRenderEnabled(bImmediateRender);
					}
				}

				LayoutVCenter();
				SlateIM::Padding(FMargin(8.f, 0.f, 0.f, 0.f));
				SlateIM::BeginBorder(GetCVarPillBrush(), {.ContentPadding = FMargin(8.f, 1.f, 8.f, 1.f)});
				{
					const FTextBlockStyle& PillStyle = GetCVarPillTextStyle();
					SlateIM::Text(TEXT("vislog.ImmediateRender"), PillStyle.ColorAndOpacity, &PillStyle);
				}
				SlateIM::EndBorder();
			}
			SlateIM::EndHorizontalStack();
		}
#endif

		// Replay shader pipeline: SVisualLogger UI scrub routes through UE::DebugDraw::* (post-PP) instead of FDebugRenderSceneProxy aggregation.
		// Pass MinValueColumnWidth=0 to skip the cross-row pill alignment; this section only has 2 rows so the gap looks worse than the misalignment.
		{
			FScopedDisabled DisabledScope(!bShaderPipelineEnabled);
			DrawCVarBoolRow(TEXT("vislog.UseShaderPipeline"), TEXT("Use shader pipeline (replay)"), /*LeftIndentPx=*/0.f, /*MinValueColumnWidth=*/0.f);
		}

		// Inline notes outside any disabled wrap so the diagnostic text reads at full brightness.
		if (!bShapeSinkAvailable)
		{
			SlateIM::HAlign(HAlign_Fill);
			SlateIM::Padding(FMargin(CVarLabelColumnWidth, 0.f, 0.f, 2.f));
			SlateIM::Text(TEXT("(no IDebugDrawShapeSink registered - DebugDraw plugin unavailable)"));
		}
		if (!bDebugDrawEnabled)
		{
			SlateIM::HAlign(HAlign_Fill);
			SlateIM::Padding(FMargin(CVarLabelColumnWidth, 0.f, 0.f, 2.f));
			SlateIM::Text(TEXT("(UE.DebugDraw.Enabled is off - see the DebugDraw tab)"));
		}
	}

	DrawSectionSeparator();

	DrawSectionHeader(TEXT("Category Filtering"));

	// Periodic snapshot tracks external mutations (vislog.filter.* commands, message-bus updates, RewindDebugger UI).
	// Read-locked walk over a TChunkedArray; 1 Hz cost is negligible.
	constexpr float AutoRefreshIntervalSeconds = 1.0f;
	if (bAutoRefresh)
	{
		TimeSinceLastRefresh += DeltaTime;
		if (TimeSinceLastRefresh >= AutoRefreshIntervalSeconds)
		{
			bNeedsSnapshotRefresh = true;
			TimeSinceLastRefresh = 0.0f;
		}
	}
	else
	{
		// Zero on off so re-enabling restarts from 0 rather than mid-interval; resume-from-saved leaks state and surprises users who toggle quickly.
		TimeSinceLastRefresh = 0.0f;
	}

	if (bNeedsSnapshotRefresh)
	{
		RefreshSnapshot();
	}

	const TArray<FString>& VerbosityOptions = GetVerbosityOptions();

	if (!bBulkSelectionInitialized && VerbosityOptions.IsValidIndex(ELogVerbosity::Display))
	{
		// Seed bulk dropdowns to "Display" on first draw; constructor is too early (SlateIM option list not built yet).
		BulkRecordingVerbosityIndex = static_cast<int32>(ELogVerbosity::Display);
		BulkRenderingVerbosityIndex = static_cast<int32>(ELogVerbosity::Display);
		bBulkSelectionInitialized = true;
	}

	constexpr float NameColumnWidth = 240.0f;
	constexpr float OnOffColumnWidth = 40.0f;
	constexpr float VerbosityColumnWidth = BulkVerbosityColumnWidth;  // share namespace value so column header / per-row combo / bulk-apply arm all align.
	constexpr float LabelColumnWidth = 40.0f;
	const FVector2D HeaderIconSize(16.0, 16.0);
	// Header (SImage 16 px) and row (Starship Checkbox: 18 px BackgroundImage + 2 px FCheckBoxStyle::Padding = 20 px) have different intrinsic widths.
	// Different paddings let both land on the same 40 px slot.
	// MinWidth/MaxWidth alternatives stretch SImage: SlateIM wraps cells in SBox(HAlign_Fill) (SImStackBox.cpp:70-92).
	static constexpr float HeaderIconContentWidth = 16.0f;
	static constexpr float RowCheckBoxContentWidth = 20.0f;
	const FMargin HeaderOnOffCellPadding((OnOffColumnWidth - HeaderIconContentWidth) * 0.5f, 0.0f);
	const FMargin HeaderLabelCellPadding((LabelColumnWidth - HeaderIconContentWidth) * 0.5f, 0.0f);
	const FMargin RowOnOffCellPadding((OnOffColumnWidth - RowCheckBoxContentWidth) * 0.5f, 0.0f);
	const FMargin RowLabelCellPadding((LabelColumnWidth - RowCheckBoxContentWidth) * 0.5f, 0.0f);

	// Read primary toggles once; they drive per-row + bulk-verbosity gray-out so the UI matches ResolveAndCheckFilter's runtime gating.
#if UE_DEBUG_RECORDING_ENABLED
	const bool bRecordingVerbosityActive = FVisualLogger::IsUsingVerbosityFilterWhenRecording();
#else
	constexpr bool bRecordingVerbosityActive = false;
#endif
#if UE_DEBUG_RENDERING_ENABLED
	const bool bRenderingVerbosityActive = FVisualLogger::IsUsingVerbosityFilterWhenRendering();
#else
	constexpr bool bRenderingVerbosityActive = false;
#endif

	SlateIM::HAlign(HAlign_Fill);
	SlateIM::VAlign(VAlign_Fill);
	SlateIM::Fill();
	SlateIM::BeginVerticalStack();
	{
		// Search row.
		// HAlign_Left + fixed SearchFieldWidth keep the trailing buttons clustered next to the search field rather than shoved to the window's right edge.
		SlateIM::HAlign(HAlign_Left);
		SlateIM::BeginHorizontalStack();
		{
			constexpr float SearchFieldWidth = 280.f;
			SlateIM::AutoSize();
			SlateIM::HAlign(HAlign_Fill);
			SlateIM::VAlign(VAlign_Center);
			SlateIM::MinWidth(SearchFieldWidth);
			SlateIM::MaxWidth(SearchFieldWidth);
			if (SlateIM::TextFilter(NameFilter, TEXT("Search categories...")))
			{
				RefreshFilteredView();
			}

			LayoutVCenter();
			SlateIM::Padding(FMargin(6.0f, 0.0f, 0.0f, 0.0f));
			if (SlateIM::Button(TEXT("Refresh")))
			{
				bNeedsSnapshotRefresh = true;
			}

			LayoutVCenter();
			SlateIM::Padding(FMargin(6.0f, 0.0f, 0.0f, 0.0f));
			SlateIM::CheckBox(bAutoRefresh, {.Label = TEXT("Auto-refresh (1s)")});

			LayoutVCenter();
			SlateIM::Padding(FMargin(6.0f, 0.0f, 0.0f, 0.0f));
			if (SlateIM::Button(TEXT("Reset all to default")))
			{
				FVisualLogger::ResetAllCategoryFiltersToDefault();
				bNeedsSnapshotRefresh = true;
			}

#if WITH_EDITOR
			// Editor-only deep-links to the project / per-user VLog settings pages.
			// ISettingsModule is editor-only; the rest of the panel runs in cooked builds too, so this branch must compile out when WITH_EDITOR is 0.
			LayoutVCenter();
			SlateIM::Padding(FMargin(12.0f, 0.0f, 0.0f, 0.0f));
			SlateIM::SetToolTip(TEXT("Open the VisualLogger page in Project Settings (recording-side policy: UVisualLoggerSettings)."));
			if (SlateIM::Button(TEXT("Project settings")))
			{
				if (ISettingsModule* SettingsModule = FModuleManager::GetModulePtr<ISettingsModule>("Settings"))
				{
					// Section name is the C++ class name (UDeveloperSettings::GetSectionName() default).
					// "VisualLogger" (without the Settings suffix) lands on the page header but does not scroll-to / select the section.
					SettingsModule->ShowViewer("Project", "Engine", "VisualLoggerSettings");
				}
			}

			LayoutVCenter();
			SlateIM::Padding(FMargin(6.0f, 0.0f, 0.0f, 0.0f));
			SlateIM::SetToolTip(TEXT("Open the per-user VisualLogger (User) page in Editor Preferences (display-side state: UVisualLoggerUserSettings)."));
			if (SlateIM::Button(TEXT("User settings")))
			{
				if (ISettingsModule* SettingsModule = FModuleManager::GetModulePtr<ISettingsModule>("Settings"))
				{
					SettingsModule->ShowViewer("Editor", "General", "VisualLoggerUserSettings");
				}
			}
#endif // WITH_EDITOR
		}
		SlateIM::EndHorizontalStack();

		// Section break: controls band above (search / primary toggles / bulk apply) -> count band below.
		DrawSectionSeparator();

		// Summary line: filtered / total category counts.
		// Total counts categories registered with the registry; first-touch is when a UE_VLOG macro fires.
		// When the search is empty FilteredIndices == Entries, so we collapse to "N categories" and only spell out both counts when the user is narrowing.
		const bool bSearchActive = !NameFilter.InputText.IsEmpty();
		const FString Summary = bSearchActive
			? FString::Printf(TEXT("%d / %d categories"), FilteredIndices.Num(), Entries.Num())
			: FString::Printf(TEXT("%d categories"), Entries.Num());
		SlateIM::AutoSize();
		SlateIM::Padding(FMargin(0.0f, 0.0f, 0.0f, 4.0f));
		SlateIM::Text(Summary);

		// Section break: count band above -> list band below (column header + scrollable rows).
		DrawSectionSeparator();

		// Verbosity-filter toggles (recording + rendering). Immediate-render moved to the Rendering pipeline section above.
		// Each toggle maps to FVisualLogger::bUseVerbosityFilter* atomic; when off the arm bypasses the per-category MaxVerbosity cap.
		SlateIM::HAlign(HAlign_Fill);
		SlateIM::Padding(FMargin(0.0f, 6.0f, 0.0f, 0.0f));
		SlateIM::BeginHorizontalStack();
		{
#if UE_DEBUG_RECORDING_ENABLED
			bool bUseRecordingVerbosityFilter = FVisualLogger::IsUsingVerbosityFilterWhenRecording();
			LayoutVCenter();
			SlateIM::Padding(FMargin(0.0f, 0.0f, 12.0f, 0.0f));
			if (SlateIM::CheckBox(bUseRecordingVerbosityFilter, {.Label = TEXT("Use recording verbosity filter")}))
			{
				// Persist through UVisualLoggerSettings so the config UPROPERTY mirror stays in sync with the runtime atomic.
				GetMutableDefault<UVisualLoggerSettings>()->SetUseVerbosityFilterWhenRecording(bUseRecordingVerbosityFilter);
			}
#endif

#if UE_DEBUG_RENDERING_ENABLED
			bool bUseRenderingVerbosityFilter = FVisualLogger::IsUsingVerbosityFilterWhenRendering();
			LayoutVCenter();
			if (SlateIM::CheckBox(bUseRenderingVerbosityFilter, {.Label = TEXT("Use rendering verbosity filter")}))
			{
				// Persist through UVisualLoggerUserSettings; the setter writes EditorPerProjectUserSettings.ini and mirrors into the runtime atomic.
				GetMutableDefault<UVisualLoggerUserSettings>()->SetUseVerbosityFilterWhenRendering(bUseRenderingVerbosityFilter);
			}
#endif
		}
		SlateIM::EndHorizontalStack();

		// Bulk-apply panel: per-arm verbosity combo + Apply, plus enable/disable record/render and label buttons over the filtered subset.
		const bool bHasFilteredRows = !FilteredIndices.IsEmpty();

		DrawSectionHeader(TEXT("Bulk apply (to filtered rows)"));

#if UE_DEBUG_RECORDING_ENABLED
		DrawBulkApplyArm(TEXT("Recording:"),
			bRecordingVerbosityActive,
			BulkRecordingVerbosityIndex,
			VerbosityOptions,
			bHasFilteredRows,
			[this](int32 Index)  { ApplyBulkRecordingVerbosity(Index); },
			[this](bool bValue)  { SetAllFilteredShouldRecord(bValue); },
			[this](bool bValue)  { SetAllFilteredRecordLabel(bValue); });
#endif // UE_DEBUG_RECORDING_ENABLED

#if UE_DEBUG_RENDERING_ENABLED
		DrawBulkApplyArm(TEXT("Rendering:"),
			bRenderingVerbosityActive,
			BulkRenderingVerbosityIndex,
			VerbosityOptions,
			bHasFilteredRows,
			[this](int32 Index)  { ApplyBulkRenderingVerbosity(Index); },
			[this](bool bValue)  { SetAllFilteredShouldRender(bValue); },
			[this](bool bValue)  { SetAllFilteredRenderLabel(bValue); });
#endif // UE_DEBUG_RENDERING_ENABLED

		// Pinned column header.
		// Icon brushes are all from StarshipCoreStyle (runtime-available); editor-only brushes (Animation.Record, Icons.Comment) would resolve to a placeholder in cooked builds.
		SlateIM::HAlign(HAlign_Fill);
		SlateIM::Padding(FMargin(2.0f, 4.0f));
		SlateIM::BeginHorizontalStack();
		{
			LayoutVCenter();
			SlateIM::MinWidth(NameColumnWidth);
			SlateIM::Text(TEXT("Category"));

#if UE_DEBUG_RECORDING_ENABLED
			constexpr FLinearColor RecordingIconColor(0.85f, 0.20f, 0.20f, 1.0f);
			LayoutCenter();
			SlateIM::Padding(HeaderOnOffCellPadding);
			SlateIM::SetToolTip(TEXT("Recording: should record (per-category)"));
			SlateIM::Image(FName(TEXT("Icons.FilledCircle")), FSlateColor(RecordingIconColor), HeaderIconSize);

			LayoutCenter();
			SlateIM::MinWidth(VerbosityColumnWidth);
			SlateIM::Text(TEXT("Recording verbosity"));

			LayoutCenter();
			SlateIM::Padding(HeaderLabelCellPadding);
			SlateIM::SetToolTip(TEXT("Recording: emit formatted label on the recorded entry"));
			SlateIM::Image(FName(TEXT("Icons.Tag")), {.DesiredSize = HeaderIconSize});
#endif

#if UE_DEBUG_RENDERING_ENABLED
			LayoutCenter();
			SlateIM::Padding(HeaderOnOffCellPadding);
			SlateIM::SetToolTip(TEXT("Display: should render shape (per-category)"));
			SlateIM::Image(FName(TEXT("Icons.Visible")), {.DesiredSize = HeaderIconSize});

			LayoutCenter();
			SlateIM::MinWidth(VerbosityColumnWidth);
			SlateIM::Text(TEXT("Rendering verbosity"));

			LayoutCenter();
			SlateIM::Padding(HeaderLabelCellPadding);
			SlateIM::SetToolTip(TEXT("Display: emit formatted label on the rendered shape"));
			SlateIM::Image(FName(TEXT("Icons.Tag")), {.DesiredSize = HeaderIconSize});
#endif
		}
		SlateIM::EndHorizontalStack();

		// Category list inside an explicit ScrollBox: scroll-bar visibility resolves
		// against the scroll-box viewport on the first frame (the STreeView-based
		// BeginTable defers it until a layout invalidation, hence the resize-to-show
		// bug seen in earlier iterations of this debug surface).
		SlateIM::HAlign(HAlign_Fill);
		SlateIM::VAlign(VAlign_Fill);
		SlateIM::Fill();
		SlateIM::BeginScrollBox();
		{
			// Per-row combos pass bForceRefresh=false: option list is constant, and SlateIM re-syncs the selected index automatically.
			// Passing true would discard in-flight clicks and reassert the prior index (caused the "verbosity resets to NoLogging on auto-refresh" bug previously).
			for (const int32 EntryIndex : FilteredIndices)
			{
				if (!Entries.IsValidIndex(EntryIndex))
				{
					continue;
				}
				FFilterEntry& Entry = Entries[EntryIndex];

				SlateIM::HAlign(HAlign_Fill);
				SlateIM::Padding(FMargin(2.0f, 1.0f));
				SlateIM::BeginHorizontalStack();
				{
					LayoutVCenter();
					SlateIM::MinWidth(NameColumnWidth);
					SlateIM::Text(Entry.DisplayName);

#if UE_DEBUG_RECORDING_ENABLED
					// Row uses Row*CellPadding (sized for the 20 px Checkbox) so cells match the 40 px header columns built with HeaderOnOffCellPadding (sized for the 16 px SImage).
					LayoutCenter();
					SlateIM::Padding(RowOnOffCellPadding);
					if (SlateIM::CheckBox(Entry.bShouldRecord))
					{
						FVisualLogger::SetCategoryShouldRecord(Entry.CategoryName, Entry.bShouldRecord);
					}

					{
						FScopedDisabled DisabledScope(!bRecordingVerbosityActive);
						LayoutVCenter();
						SlateIM::MinWidth(VerbosityColumnWidth);
						if (SlateIM::ComboBox(VerbosityOptions, Entry.RecordingVerbosityIndex, false))
						{
							FVisualLogger::SetCategoryRecordingVerbosity(Entry.CategoryName, OptionIndexToVerbosity(Entry.RecordingVerbosityIndex));
						}
					}

					LayoutCenter();
					SlateIM::Padding(RowLabelCellPadding);
					if (SlateIM::CheckBox(Entry.bRecordLabel))
					{
						FVisualLogger::SetCategoryRecordLabel(Entry.CategoryName, Entry.bRecordLabel);
					}
#endif

#if UE_DEBUG_RENDERING_ENABLED
					LayoutCenter();
					SlateIM::Padding(RowOnOffCellPadding);
					if (SlateIM::CheckBox(Entry.bShouldRender))
					{
						FVisualLogger::SetCategoryShouldRender(Entry.CategoryName, Entry.bShouldRender);
					}

					{
						FScopedDisabled DisabledScope(!bRenderingVerbosityActive);
						LayoutVCenter();
						SlateIM::MinWidth(VerbosityColumnWidth);
						if (SlateIM::ComboBox(VerbosityOptions, Entry.RenderingVerbosityIndex, false))
						{
							FVisualLogger::SetCategoryRenderingVerbosity(Entry.CategoryName, OptionIndexToVerbosity(Entry.RenderingVerbosityIndex));
						}
					}

					LayoutCenter();
					SlateIM::Padding(RowLabelCellPadding);
					if (SlateIM::CheckBox(Entry.bRenderLabel))
					{
						FVisualLogger::SetCategoryRenderLabel(Entry.CategoryName, Entry.bRenderLabel);
					}
#endif
				}
				SlateIM::EndHorizontalStack();
			}
		}
		SlateIM::EndScrollBox();
	}
	SlateIM::EndVerticalStack();
}

void FVisualDebugControlPanel::DrawDebugDrawTab()
{
	using namespace UE::VisualLogger::Private::ControlPanel;
	using namespace UE::DebugDraw::CVarNames;

	// Surfaces every CVar declared in DebugDrawCVarNames.h, grouped by section.
	// Names resolve at compile time, but FindConsoleVariable can return null pre-load; row helpers then show "(unavailable)".

	// Read primary switches once so dependent rows can cascade-dim consistently. Default to enabled when the CVar is not yet registered (permissive).
	auto IsPrimaryOn = [](const TCHAR* Name) -> bool
	{
		IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(Name, /*bTrackFrequentCalls=*/false);
		return CVar == nullptr || CVar->GetBool();
	};
	const bool bDrawDebugHelpersEnabled = IsPrimaryOn(TEXT("r.EnableDrawDebugHelpers"));
	const bool bDebugDrawEnabled        = IsPrimaryOn(Enabled);
	const bool bLabelsEnabled           = IsPrimaryOn(LabelEnabled);
	const bool bTextEnabled             = IsPrimaryOn(TextEnabled);

	SlateIM::HAlign(HAlign_Fill);
	SlateIM::VAlign(VAlign_Fill);
	SlateIM::Fill();
	SlateIM::BeginScrollBox();
	{
		// Top-level group 1: DrawDebug* helpers (engine-side gameplay API in Engine/DrawDebugHelpers.cpp).
		// Two toggles: the engine-side primary kill switch + the fast-path shader-pipeline migration gate.
		// UseShaderPipeline below is meaningless when EnableDrawDebugHelpers is off; surfacing both side-by-side makes the dependency visible.
		DrawSectionHeader(TEXT("DrawDebugHelpers"));
		DrawCVarColumnHeader();

		DrawCVarBoolRow(TEXT("r.EnableDrawDebugHelpers"), TEXT("Enable DrawDebug helpers"));

		// UseShaderPipeline depends on the engine-side kill switch, the modular-feature sink registration, AND the DebugDraw plugin primary toggle (the plugin discards every submission when off).
		const bool bShapeSinkAvailable = IModularFeatures::Get().IsModularFeatureAvailable(IDebugDrawShapeSink::GetModularFeatureName());
		const bool bUseShaderPipelineRowEnabled = bDrawDebugHelpersEnabled && bShapeSinkAvailable && bDebugDrawEnabled;
		{
			FScopedDisabled DisabledScope(!bUseShaderPipelineRowEnabled);
			DrawCVarBoolRow(TEXT("DrawDebugHelpers.UseShaderPipeline"), TEXT("Use shader pipeline"));
		}

		// Inline note outside the disabled wrap so the diagnostic reads at full brightness.
		if (!bShapeSinkAvailable)
		{
			SlateIM::HAlign(HAlign_Fill);
			SlateIM::Padding(FMargin(CVarLabelColumnWidth, 0.f, 0.f, 2.f));
			SlateIM::Text(TEXT("(no IDebugDrawShapeSink registered - DebugDraw plugin unavailable)"));
		}

		DrawSectionSeparator();

		// Top-level group 2: UE::DebugDraw plugin (the shader-pipeline backend the helpers above route into).
		// Pool capacity, per-shape render quality, and the shader-text glyph pipeline; subsections demote so the hierarchy reads "plugin -> sub-category" at a glance.
		DrawSectionHeader(TEXT("UE::DebugDraw"));

		// Each row group uses one FScopedDisabled scope with a gate combining every condition that should dim it. SlateIM's flag is non-stacking, so scopes must close before the next one opens (never nest).
		// Labels drop subsection-name prefix (under "Labels" / "Shader-text pipeline" the row label reads naturally without "Label" / "Text" repeated).
		constexpr float RowIndent = CVarRowSubsectionIndentPx;
		// Labels go through the Text shader pipeline at drain time (FLabelPool::DrainViaShaderText -> UE::DebugDraw::Text), so the label tuning rows also dim when Text is off.
		const bool bLabelRowsEnabled = bDebugDrawEnabled && bLabelsEnabled && bTextEnabled;
		const bool bTextRowsEnabled  = bDebugDrawEnabled && bTextEnabled;
		DrawCVarColumnHeader(RowIndent);

		DrawSubsectionHeader(TEXT("Capacity / primary toggle"));
		DrawCVarBoolRow(Enabled, TEXT("Enabled"), RowIndent);
		{
			FScopedDisabled DisabledScope(!bDebugDrawEnabled);
			DrawCVarBoolRow(AutoShrink, TEXT("Auto-shrink"), RowIndent);
			// Buffer caps: TOptional Max stays unset so the spinbox grows to whatever the project wants without being clamped by the UI.
			DrawCVarIntRow(MaxLines,     TEXT("Max lines"),     RowIndent, TOptional<int32>(0));
			DrawCVarIntRow(MaxTriangles, TEXT("Max triangles"), RowIndent, TOptional<int32>(0));
		}

		DrawSubsectionHeader(TEXT("Render quality"));
		{
			FScopedDisabled DisabledScope(!bDebugDrawEnabled);
			// SegmentMultiplier scales the segment count of curved primitives; 0.25 is the lowest the engine respects.
			// 2.0 is the practical upper band (above it the SphereMaxSides cap binds anyway); bounds match the RewindDebugger scalability menu, console users can override.
			DrawCVarFloatRow(SegmentMultiplier,   TEXT("Segment multiplier"), RowIndent, TOptional<float>(0.25f), TOptional<float>(2.0f));
			// SphereMaxSides hard-caps the UV-grid sphere's segment count (cost grows quadratically).
			// Bounds come from UE::DebugDraw::CVarNames so the slider stays in sync with the VLog/DrawDebug call-site cap.
			DrawCVarIntRow(SphereMaxSides,        TEXT("Sphere max sides"),   RowIndent, TOptional<int32>(UE::DebugDraw::SphereMaxSidesUserFloor), TOptional<int32>(UE::DebugDraw::SphereMaxSidesUserCeiling));
			DrawCVarBoolRow(TransparencyEnabled,  TEXT("Transparency enabled"), RowIndent);
			DrawCVarBoolRow(WorldDepthEnabled,    TEXT("World-depth enabled"),  RowIndent);
			DrawCVarBoolRow(SolidOutline,         TEXT("Solid outline"),        RowIndent);
			DrawCVarBoolRow(SortTranslucent,      TEXT("Sort translucent"),     RowIndent);
			// Triangle PS face-normal fake-lighting strength. 0 = flat unlit (matches legacy LineBatcher mesh path for parity validation); 0.3 = readability default; 1 = full Lambert.
			DrawCVarFloatRow(FakeLightingAmplitude, TEXT("Fake lighting amplitude"), RowIndent, TOptional<float>(0.0f), TOptional<float>(1.0f));
		}

		// Shader-text pipeline first, Labels second: labels drain through UE::DebugDraw::Text, so the dependency reads top-to-bottom.
		DrawSubsectionHeader(TEXT("Shader-text pipeline"));
		{
			FScopedDisabled DisabledScope(!bDebugDrawEnabled);
			DrawCVarBoolRow(TextEnabled, TEXT("Enabled"), RowIndent);
		}

		// Single scope around every Text detail row including the Glyph-atlas row. The Re-bake button must NOT pass .bEnabled while inside this scope: SlateIM::Button({.bEnabled=false}) wraps with paired Begin/End (SlateIM_Widgets.cpp:317/362) and the End sets bCurrentEnabledState=true unconditionally, which would corrupt this outer DisabledScope. The ButtonScope below uses a mutually exclusive condition (bTextRowsEnabled && !bReBakeAvailable can only fire when the outer DisabledScope is inactive) so its End cannot collide with this scope.
		{
			FScopedDisabled DisabledScope(!bTextRowsEnabled);
			DrawCVarIntRow(TextMaxGlyphs,     TEXT("Max glyphs"),   RowIndent, TOptional<int32>(0));
			DrawCVarFloatRow(TextMaxDistance, TEXT("Max distance"), RowIndent, TOptional<float>(0.f));
			DrawCVarFloatRow(TextFontSize,    TEXT("Font size"),    RowIndent, TOptional<float>(1.f));

			// Glyph atlas / Re-bake button row. Lives inside the bTextRowsEnabled scope so the whole row dims when text is off.
			IConsoleCommand* ReBakeCmd = nullptr;
			if (IConsoleObject* ReBakeObject = IConsoleManager::Get().FindConsoleObject(TEXT("UE.DebugDraw.Text.ReBakeGlyphTable")))
			{
				ReBakeCmd = ReBakeObject->AsCommand();
			}
			const bool bReBakeAvailable = (ReBakeCmd != nullptr);
			SlateIM::HAlign(HAlign_Fill);
			SlateIM::Padding(FMargin(RowIndent, 2.f, 0.f, 0.f));
			SlateIM::BeginHorizontalStack();
			{
				LayoutVCenter();
				SlateIM::MinWidth(CVarLabelColumnWidth);
				SlateIM::Text(TEXT("Glyph atlas"));

				// Extra dim only when text IS enabled but the command is missing; when text is off the outer scope already dims the row.
				FScopedDisabled ButtonScope(bTextRowsEnabled && !bReBakeAvailable);
				LayoutVCenter();
				SlateIM::SetToolTip(bReBakeAvailable
					? TEXT("Re-bake the bitmap glyph atlas at the current UE.DebugDraw.Text.FontSize. Stop emitting UE::DebugDraw::Text() submissions before pressing - the bake mutates the table in place.")
					: TEXT("UE.DebugDraw.Text.ReBakeGlyphTable is not registered; the DebugDraw module may be unloaded or built without text-rendering support."));
				if (SlateIM::Button(TEXT("Re-bake glyph table")) && bReBakeAvailable)
				{
					ReBakeCmd->Execute({}, nullptr, *GLog);
				}
			}
			SlateIM::EndHorizontalStack();

			DrawCVarFloatRow(TextWdTrSortThreshold, TEXT("WdTr sort threshold"), RowIndent);
			DrawCVarBoolRow(TextLogStats,           TEXT("Log stats"),           RowIndent);
		}

		// Label pool sits downstream of the Text pipeline: EnqueueLabel -> FLabelPool cull -> UE::DebugDraw::Text at drain.
		// MaxSlots is the per-frame slot reservation cap; MaxPerFrame is the post-cull top-N keep-nearest cap (0 keeps every label).
		DrawSubsectionHeader(TEXT("Labels"));
		{
			FScopedDisabled DisabledScope(!bDebugDrawEnabled);
			DrawCVarBoolRow(LabelEnabled, TEXT("Enabled"), RowIndent);
		}
		{
			FScopedDisabled DisabledScope(!bLabelRowsEnabled);
			DrawCVarIntRow(LabelMaxSlots,    TEXT("Max pool slots"), RowIndent, TOptional<int32>(0));
			DrawCVarIntRow(LabelMaxPerFrame, TEXT("Max per frame"),  RowIndent, TOptional<int32>(0));
			DrawCVarBoolRow(LabelLogStats,   TEXT("Log pool stats"), RowIndent);
		}
	}
	SlateIM::EndScrollBox();
}

#endif // UE_VISUAL_DEBUG_CONTROL_PANEL_ENABLED
