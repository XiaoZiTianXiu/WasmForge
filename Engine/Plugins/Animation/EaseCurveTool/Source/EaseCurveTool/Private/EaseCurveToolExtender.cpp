// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EaseCurveToolExtender.h"
#include "EaseCurveTool.h"
#include "EaseCurveToolCommands.h"
#include "EaseCurveToolSettings.h"
#include "EaseCurveToolUtils.h"
#include "Features/IModularFeatures.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "ISequencer.h"
#include "ISequencerModule.h"
#include "Modules/ModuleManager.h"
#include "SequencerSettings.h"
#include "Styling/AppStyle.h"
#include "Toolkits/AssetEditorToolkit.h"
#include "ToolMenus.h"
#include "ToolMenu.h"
#include "ToolMenuSection.h"
#include "Widgets/Layout/SExpandableArea.h"
#include "Widgets/SNullWidget.h"

#define LOCTEXT_NAMESPACE "EaseCurveToolExtender"

namespace UE::EaseCurveTool
{

FEaseCurveToolExtender& FEaseCurveToolExtender::Get()
{
	static FEaseCurveToolExtender Instance;
	return Instance;
}

FEaseCurveToolExtender::~FEaseCurveToolExtender()
{
	Shutdown();
}

void FEaseCurveToolExtender::Startup()
{
	if (bStarted)
	{
		return;
	}

	bStarted = true;

	IModularFeatures::Get().RegisterModularFeature(GetModularFeatureName(), this);

	if (ISequencerModule* const SequencerModule = FModuleManager::GetModulePtr<ISequencerModule>(TEXT("Sequencer")))
	{
		SequencerCreatedHandle = SequencerModule->RegisterOnSequencerCreated(
			FOnSequencerCreated::FDelegate::CreateRaw(this, &FEaseCurveToolExtender::OnSequencerCreated));
	}

	// The sweep runs on the core ticker rather than off another Sequencer, so it never waits on one.
	// The interval keeps it from walking every entry each frame, so a tool whose Sequencer went away
	// keeps its tab until the next sweep.
	static constexpr float StaleEntrySweepInterval = 0.5f;
	StaleEntryTickerHandle = FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateRaw(this, &FEaseCurveToolExtender::TickRemoveStaleEntries), StaleEntrySweepInterval);
}

void FEaseCurveToolExtender::Shutdown()
{
	if (!bStarted)
	{
		return;
	}

	bStarted = false;

	IModularFeatures::Get().UnregisterModularFeature(GetModularFeatureName(), this);

	// Stopped before the entries go, so a sweep cannot run against a half torn down map
	FTSTicker::RemoveTicker(StaleEntryTickerHandle);
	StaleEntryTickerHandle.Reset();

	if (ISequencerModule* const SequencerModule = FModuleManager::GetModulePtr<ISequencerModule>(TEXT("Sequencer")))
	{
		SequencerModule->UnregisterOnSequencerCreated(SequencerCreatedHandle);
		SequencerCreatedHandle.Reset();
	}

	for (TPair<FName, FEaseCurveToolEntry>& EntryPair : ToolEntries)
	{
		RemoveSidebarExtension(EntryPair.Value);
		RemoveSequencerClosedHandler(EntryPair.Value);
	}

	ToolEntries.Empty();
}

FName FEaseCurveToolExtender::FindOrAddEntryForSequencer(const TSharedRef<ISequencer>& InSequencer)
{
	if (FEaseCurveToolEntry* const ExistingEntry = FindEntryForSequencer(*InSequencer))
	{
		return ExistingEntry->ToolId;
	}

	// Swept before the id is minted, because a Sequencer destroyed without being closed leaves an entry
	// the mint skips past, climbing the new tool's tab id past the one the dead tool registered.
	RemoveStaleEntries();

	const FName NewToolId = MakeToolInstanceId(*InSequencer);
	if (NewToolId.IsNone())
	{
		return NAME_None;
	}

	// Filled in before it is added, so a half built entry is never reachable through the extender.
	FEaseCurveToolEntry NewEntry;
	NewEntry.ToolId = NewToolId;
	NewEntry.Tool = MakeShared<FEaseCurveTool>(InSequencer);
	NewEntry.WeakSequencer = InSequencer;
	NewEntry.SequencerClosedHandle = InSequencer->OnCloseEvent().AddRaw(this, &FEaseCurveToolExtender::OnSequencerClosed, NewToolId);

	FEaseCurveToolEntry& AddedEntry = ToolEntries.Add(NewToolId, MoveTemp(NewEntry));

	AddedEntry.Tool->Init(NewToolId);

	AddSidebarExtension(AddedEntry);

	return NewToolId;
}

void FEaseCurveToolExtender::OnSequencerCreated(const TSharedRef<ISequencer> InSequencer)
{
	const TSharedPtr<FEaseCurveTool> NewTool = GetToolInstance(FindOrAddEntryForSequencer(InSequencer));
	if (!NewTool.IsValid())
	{
		return;
	}

	// Asked for once the tool is set up, because showing its tab invokes the spawner that setup registers.
	if (NewTool->ShouldShowToolTab())
	{
		NewTool->ShowHideToolTab(true);
	}
}

void FEaseCurveToolExtender::OnSequencerClosed(const TSharedRef<ISequencer> /*InSequencer*/, const FName InToolId)
{
	FEaseCurveToolEntry* const Entry = ToolEntries.Find(InToolId);
	if (!Entry)
	{
		return;
	}

	RemoveSidebarExtension(*Entry);
	RemoveSequencerClosedHandler(*Entry);

	ToolEntries.Remove(InToolId);
}

FName FEaseCurveToolExtender::GetModularFeatureName()
{
	static const FName FeatureName = TEXT("EaseCurveTool");
	return FeatureName;
}

FName FEaseCurveToolExtender::MakeToolInstanceId(const ISequencer& InSequencer) const
{
	// Sequencers of the same type share one settings object, so its name alone is not unique. The
	// number is raised until it lands on an id no live tool instance holds.
	const FName SettingsName = GetSequencerTypeId(InSequencer);
	if (SettingsName.IsNone())
	{
		return NAME_None;
	}

	FName NewToolId = SettingsName;
	int32 InstanceNumber = 0;

	while (ToolEntries.Contains(NewToolId))
	{
		NewToolId = FName(SettingsName, NAME_EXTERNAL_TO_INTERNAL(++InstanceNumber));
	}

	return NewToolId;
}

FEaseCurveToolExtender::FEaseCurveToolEntry* FEaseCurveToolExtender::FindEntryForSequencer(const ISequencer& InSequencer)
{
	for (TPair<FName, FEaseCurveToolEntry>& EntryPair : ToolEntries)
	{
		if (EntryPair.Value.WeakSequencer.Pin().Get() == &InSequencer)
		{
			return &EntryPair.Value;
		}
	}

	return nullptr;
}

void FEaseCurveToolExtender::RemoveStaleEntries()
{
	// A Sequencer that is destroyed without being closed never broadcasts its close event, so its entry
	// is dropped here instead. Left in place the tool keeps ticking and its sidebar extender keeps
	// running for every sidebar built, though it adds nothing once its Sequencer is gone.
	TArray<FName> StaleToolIds;

	for (TPair<FName, FEaseCurveToolEntry>& EntryPair : ToolEntries)
	{
		if (EntryPair.Value.WeakSequencer.IsValid())
		{
			continue;
		}

		RemoveSidebarExtension(EntryPair.Value);
		RemoveSequencerClosedHandler(EntryPair.Value);

		StaleToolIds.Add(EntryPair.Key);
	}

	// Dropped outside the walk, because removing from the map invalidates the iterator the walk holds.
	for (const FName StaleToolId : StaleToolIds)
	{
		ToolEntries.Remove(StaleToolId);
	}
}

bool FEaseCurveToolExtender::TickRemoveStaleEntries(const float /*InDeltaTime*/)
{
	RemoveStaleEntries();

	return true;
}

FName FEaseCurveToolExtender::GetSequencerTypeId(const ISequencer& InSequencer)
{
	const USequencerSettings* const SequencerSettings = InSequencer.GetSequencerSettings();
	return SequencerSettings ? SequencerSettings->GetFName() : NAME_None;
}

TSharedPtr<FEaseCurveTool> FEaseCurveToolExtender::GetToolInstance(const FName InToolId)
{
	const FEaseCurveToolEntry* const Entry = Get().ToolEntries.Find(InToolId);
	if (!Entry)
	{
		return nullptr;
	}

	return Entry->Tool;
}

TSharedPtr<FEaseCurveTool> FEaseCurveToolExtender::FindToolInstance(const TSharedRef<ISequencer>& InSequencer)
{
	const FEaseCurveToolEntry* const Entry = Get().FindEntryForSequencer(*InSequencer);
	if (!Entry)
	{
		return nullptr;
	}

	return Entry->Tool;
}

TSharedPtr<FEaseCurveTool> FEaseCurveToolExtender::FindToolInstanceByCurveEditor(const TSharedRef<FCurveEditor>& InCurveEditor)
{
	for (const TPair<FName, FEaseCurveToolEntry>& EntryPair : Get().ToolEntries)
	{
		const TSharedPtr<ISequencer> Sequencer = EntryPair.Value.WeakSequencer.Pin();
		if (!Sequencer.IsValid())
		{
			continue;
		}

		if (FEaseCurveToolUtils::GetCurveEditorFromSequencer(Sequencer.ToSharedRef()) == InCurveEditor)
		{
			return EntryPair.Value.Tool;
		}
	}

	return nullptr;
}

TArray<TSharedPtr<FEaseCurveTool>> FEaseCurveToolExtender::FindToolInstancesBySequence(const UMovieSceneSequence& InSequence)
{
	// Only a Sequencer focused on the sequence qualifies. One that has it as its root but is focused on a subsequence would
	// hand over that subsequence's keys, which a caller naming the root did not ask for.
	TArray<TSharedPtr<FEaseCurveTool>> FocusedTools;

	for (const TPair<FName, FEaseCurveToolEntry>& EntryPair : Get().ToolEntries)
	{
		const TSharedPtr<ISequencer> Sequencer = EntryPair.Value.WeakSequencer.Pin();
		if (!Sequencer.IsValid())
		{
			continue;
		}

		if (Sequencer->GetFocusedMovieSceneSequence() == &InSequence)
		{
			FocusedTools.Add(EntryPair.Value.Tool);
		}
	}

	return FocusedTools;
}

void FEaseCurveToolExtender::AddSidebarExtension(FEaseCurveToolEntry& InEntry)
{
	InEntry.SidebarExtender = MakeShared<FExtender>();

	// No command list, because FExtender::Apply() pushes one over the list the sidebar built its
	// menu with, and AddSidebarWidget() needs that list to tell one sidebar from another. The tool
	// widget handles its own shortcuts through SEaseCurveTool::OnKeyDown().
	InEntry.SidebarExtender->AddMenuExtension(TEXT("KeyEdit")
		, EExtensionHook::After
		, /*CommandList=*/nullptr
		, FMenuExtensionDelegate::CreateStatic(&FEaseCurveToolExtender::AddSidebarWidget, InEntry.ToolId)
	);

	if (ISequencerModule* const SequencerModule = FModuleManager::GetModulePtr<ISequencerModule>(TEXT("Sequencer")))
	{
		SequencerModule->GetSidebarExtensibilityManager()->AddExtender(InEntry.SidebarExtender);
	}
}

void FEaseCurveToolExtender::RemoveSidebarExtension(FEaseCurveToolEntry& InEntry)
{
	if (!InEntry.SidebarExtender.IsValid())
	{
		return;
	}

	if (ISequencerModule* const SequencerModule = FModuleManager::GetModulePtr<ISequencerModule>(TEXT("Sequencer")))
	{
		SequencerModule->GetSidebarExtensibilityManager()->RemoveExtender(InEntry.SidebarExtender);
	}

	InEntry.SidebarExtender.Reset();
}

void FEaseCurveToolExtender::RemoveSequencerClosedHandler(FEaseCurveToolEntry& InEntry)
{
	if (!InEntry.SequencerClosedHandle.IsValid())
	{
		return;
	}

	if (const TSharedPtr<ISequencer> Sequencer = InEntry.WeakSequencer.Pin())
	{
		Sequencer->OnCloseEvent().Remove(InEntry.SequencerClosedHandle);
	}

	InEntry.SequencerClosedHandle.Reset();
}

void FEaseCurveToolExtender::AddSidebarWidget(FMenuBuilder& MenuBuilder, const FName InToolId)
{
	const TSharedPtr<FEaseCurveTool> ToolInstance = GetToolInstance(InToolId);
	if (!ToolInstance.IsValid())
	{
		return;
	}

	const TSharedPtr<ISequencer> Sequencer = ToolInstance->GetSequencer();
	if (!Sequencer.IsValid())
	{
		return;
	}

	// Every extender is applied to every Sequencer sidebar, so the command list the sidebar built
	// its menu with is the only thing that tells one sidebar from another. Without this check the
	// tool is added to the sidebar of every open Sequencer.
	if (MenuBuilder.GetTopCommandList().Get() != Sequencer->GetCommandBindings().Get())
	{
		return;
	}

	const TSharedRef<SExpandableArea> ToolMenuWidget =
		SNew(SExpandableArea)
		.AreaTitle(LOCTEXT("EaseCurveToolTitle", "Ease Curve Tool"))
		.InitiallyCollapsed(false)
		.BorderImage(FAppStyle::Get().GetBrush("Brushes.Header"))
		.BodyBorderImage(FAppStyle::Get().GetBrush("Brushes.Recessed"))
		.HeaderPadding(FMargin(2.f, 5.f))
		.Visibility_Static(&FEaseCurveToolExtender::GetSidebarVisibility, InToolId)
		.BodyContent()
		[
			ToolInstance->GenerateWidget(EEaseCurveToolHost::Sidebar)
		];

	FMenuEntryStyleParams StyleParams;
	StyleParams.bNoIndent = true;
	StyleParams.HorizontalAlignment = HAlign_Fill;
	StyleParams.VerticalAlignment = VAlign_Top;

	MenuBuilder.AddWidget(ToolMenuWidget
		, FText::GetEmpty()
		, StyleParams
		, /*bInSearchable=*/true
		, FText::GetEmpty()
		, FSlateIcon()
	);
}

EVisibility FEaseCurveToolExtender::GetSidebarVisibility(const FName InToolId)
{
	const TSharedPtr<FEaseCurveTool> ToolInstance = GetToolInstance(InToolId);
	if (!ToolInstance.IsValid())
	{
		return EVisibility::Collapsed;
	}

	const UEaseCurveToolSettings* const ToolSettings = GetDefault<UEaseCurveToolSettings>();
	if (!ToolSettings)
	{
		return EVisibility::Collapsed;
	}

	if (!ToolSettings->ShouldShowInSidebar()
		|| ToolInstance->IsToolTabVisible()
		|| !ToolInstance->HasCachedKeysToEase())
	{
		return EVisibility::Collapsed;
	}

	return EVisibility::Visible;
}

TSharedRef<SWidget> FEaseCurveToolExtender::MakeQuickPresetMenu(const FName InToolId)
{
	UToolMenus* const ToolMenus = UToolMenus::Get();
	if (!ToolMenus)
	{
		return SNullWidget::NullWidget;
	}

	const TSharedPtr<FEaseCurveTool> ToolInstance = GetToolInstance(InToolId);
	if (!ToolInstance.IsValid())
	{
		return SNullWidget::NullWidget;
	}

	constexpr const TCHAR* MenuName = TEXT("EaseCurveTool.QuickPreset");

	if (!ToolMenus->IsMenuRegistered(MenuName))
	{
		UToolMenu* const ToolMenu = ToolMenus->RegisterMenu(MenuName, NAME_None, EMultiBoxType::Menu);

		const FEaseCurveToolCommands& EaseCurveToolCommands = FEaseCurveToolCommands::Get();

		FToolMenuSection& EaseCurveToolSection = ToolMenu->FindOrAddSection(TEXT("EaseCurveToolActions")
			, LOCTEXT("EaseCurveToolActions", "Ease Curve Tool"));

		EaseCurveToolSection.AddMenuEntry(EaseCurveToolCommands.QuickEase);
		EaseCurveToolSection.AddMenuEntry(EaseCurveToolCommands.QuickEaseIn);
		EaseCurveToolSection.AddMenuEntry(EaseCurveToolCommands.QuickEaseOut);
	}

	return ToolMenus->GenerateWidget(MenuName, FToolMenuContext(ToolInstance->GetCommandList()));
}

} // namespace UE::EaseCurveTool

#undef LOCTEXT_NAMESPACE
