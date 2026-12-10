// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NavigationToolItemContextMenu.h"
#include "Framework/Commands/GenericCommands.h"
#include "ISequencer.h"
#include "Items/NavigationToolMarker.h"
#include "Menus/SequencerMarkedFrameContextMenu.h"
#include "ToolMenu.h"
#include "ToolMenus.h"
#include "Menus/NavigationToolItemMenuContext.h"
#include "NavigationTool.h"
#include "NavigationToolCommands.h"
#include "NavigationToolView.h"
#include "Utils/NavigationToolMiscUtils.h"

#define LOCTEXT_NAMESPACE "NavigationToolItemContextMenu"

namespace UE::SequenceNavigator
{

using namespace Sequencer;

FName FNavigationToolItemContextMenu::GetMenuName()
{
	static const FName MenuName(TEXT("SequenceNavigator.ItemContextMenu"));
	return MenuName;
}

TSharedRef<SWidget> FNavigationToolItemContextMenu::CreateMenu(const TSharedRef<FNavigationToolView>& InToolView
	, const TArray<FNavigationToolViewModelWeakPtr>& InWeakItemList)
{
	UToolMenus* const ToolMenus = UToolMenus::Get();

	const FName MenuName = GetMenuName();

	if (!ToolMenus->IsMenuRegistered(MenuName))
	{
		UToolMenu* const ContextMenu = ToolMenus->RegisterMenu(MenuName, NAME_None, EMultiBoxType::Menu);
		ContextMenu->AddDynamicSection(TEXT("Main"), FNewToolMenuDelegate::CreateStatic(&FNavigationToolItemContextMenu::PopulateMenu));
	}

	UNavigationToolItemMenuContext* const ContextObject = NewObject<UNavigationToolItemMenuContext>();
	ContextObject->Init(InToolView->GetOwnerTool(), InWeakItemList);

	FToolMenuContext Context(InToolView->GetBaseCommandList(), nullptr, ContextObject);
	return ToolMenus->GenerateWidget(MenuName, Context);
}

void FNavigationToolItemContextMenu::PopulateMenu(UToolMenu* const InMenu)
{
	if (!InMenu)
	{
		return;
	}

	UToolMenu& MenuRef = *InMenu;

	CreateToolSection(MenuRef);
	CreateGenericSection(MenuRef);
	CreateMarkedFrameSection(MenuRef);

	/*FToolMenuSection* ContextActionsSection = MenuRef.FindSection(TEXT("ContextActions"));
	if (!ContextActionsSection)
	{
		ContextActionsSection = &MenuRef.AddSection(TEXT("ContextActions")
			, LOCTEXT("ContextActions", "Context Actions")
			, FToolMenuInsert(NAME_None, EToolMenuInsertType::First));
	}*/

	// Note: Since the Navigation Tool Command List is linked to the Command List (see INavigationTool::SetBaseCommandList),
	// we do NOT need to add the entry with a different Command List
	/*ContextActionsSection->AddMenuEntry(
		ToolCommands.OpenAdvancedRenamerTool_SelectedActors,
		TAttribute<FText>(),
		TAttribute<FText>(),
		FSlateIcon(FAppStyle::GetAppStyleSetName(), TEXT("GenericCommands.Rename")));

	ContextActionsSection->AddMenuEntry(
		ToolCommands.OpenAdvancedRenamerTool_SharedClassActors,
		TAttribute<FText>(),
		TAttribute<FText>(),
		FSlateIcon(FAppStyle::GetAppStyleSetName(), TEXT("GenericCommands.Rename")));*/
}

void FNavigationToolItemContextMenu::CreateGenericSection(UToolMenu& InMenu)
{
	// Disabling all for now
	/*const FGenericCommands& GenericCommands = FGenericCommands::Get();

	FToolMenuSection& GenericSection = InMenu.FindOrAddSection(TEXT("GenericActions"), LOCTEXT("GenericActionsHeader", "Generic Actions"));

	//GenericSection.AddMenuEntry(GenericCommands.Cut);
	//GenericSection.AddMenuEntry(GenericCommands.Copy);
	//GenericSection.AddMenuEntry(GenericCommands.Paste);
	//GenericSection.AddMenuEntry(GenericCommands.Duplicate);
	GenericSection.AddMenuEntry(GenericCommands.Delete);
	GenericSection.AddMenuEntry(GenericCommands.Rename);*/
}

void FNavigationToolItemContextMenu::CreateToolSection(UToolMenu& InMenu)
{
	const FNavigationToolCommands& ToolCommands = FNavigationToolCommands::Get();

	FToolMenuSection& ToolSection = InMenu.FindOrAddSection(TEXT("ToolActions"), LOCTEXT("ToolActionsHeader", "Sequence Navigator Actions"));

	FToolMenuEntry& ExpandAllEntry = ToolSection.AddMenuEntry(ToolCommands.ExpandAll);
	ExpandAllEntry.Icon = FSlateIcon(FAppStyle::GetAppStyleSetName(), TEXT("TreeArrow_Expanded"));

	FToolMenuEntry& CollapseAllEntry = ToolSection.AddMenuEntry(ToolCommands.CollapseAll);
	CollapseAllEntry.Icon = FSlateIcon(FAppStyle::GetAppStyleSetName(), TEXT("TreeArrow_Collapsed"));

	FToolMenuEntry& SelectAllChildrenEntry = ToolSection.AddMenuEntry(ToolCommands.SelectAllChildren);
	SelectAllChildrenEntry.Icon = FSlateIcon(FAppStyle::GetAppStyleSetName(), TEXT("LevelEditor.SelectAllDescendants"));

	FToolMenuEntry& SelectImmediateChildrenEntry = ToolSection.AddMenuEntry(ToolCommands.SelectImmediateChildren);
	SelectImmediateChildrenEntry.Icon = FSlateIcon(FAppStyle::GetAppStyleSetName(), TEXT("LevelEditor.SelectImmediateChildren"));

	FToolMenuEntry& FocusSelectionEntry = ToolSection.AddMenuEntry(ToolCommands.FocusSingleSelection);
	FocusSelectionEntry.Icon = FSlateIcon(FAppStyle::GetAppStyleSetName(), TEXT("WorldPartition.FocusSelection"));

	FToolMenuEntry& FocusInContentBrowserEntry = ToolSection.AddMenuEntry(ToolCommands.FocusInContentBrowser);
	FocusInContentBrowserEntry.Icon = FSlateIcon(FAppStyle::GetAppStyleSetName(), TEXT("ContentBrowser.TabIcon"));
}

void FNavigationToolItemContextMenu::CreateMarkedFrameSection(UToolMenu& InMenu)
{
	using namespace MarkedFrameContextMenu;

	UNavigationToolItemMenuContext* const ItemsContext = InMenu.FindContext<UNavigationToolItemMenuContext>();
	if (!ItemsContext)
	{
		return;
	}

	const TConstArrayView<FNavigationToolViewModelWeakPtr> Items = ItemsContext->GetItems();
	if (Items.Num() != 1)
	{
		return;
	}

	const FNavigationToolViewModelPtr Item = Items[0].ImplicitPin();
	const TSharedPtr<FViewModel> ItemModel = Item.AsModel();
	if (!ItemModel.IsValid())
	{
		return;
	}

	const FNavigationToolMarker* const MarkerItem = ItemModel->CastThis<FNavigationToolMarker>();
	if (!MarkerItem)
	{
		return;
	}

	const TSharedPtr<INavigationTool> Tool = ItemsContext->GetTool();
	const TSharedPtr<ISequencer> Sequencer = Tool.IsValid() ? Tool->GetSequencer() : nullptr;
	UMovieSceneSequence* const Sequence = MarkerItem->GetParentSequence();
	if (!Tool.IsValid() || !Sequencer.IsValid() || !Sequence)
	{
		return;
	}

	// The marked frame menu section resolves the index against the focused sequence, so the
	// marker's own sequence must be focused for the actions to target the right marked frame.
	// Skip focusing when it already is (avoids ResetToNewRootSequence on a plain right-click),
	// and skip the section entirely if focusing didn't take effect (FocusSequence fails silently).
	if (Sequencer->GetFocusedMovieSceneSequence() != Sequence)
	{
		FocusSequence(*Tool, *Sequence);

		if (Sequencer->GetFocusedMovieSceneSequence() != Sequence)
		{
			return;
		}
	}

	// The display mode is a sequencer timeline setting, so the navigation tool must not offer the Display Mode section
	FSequencerMarkedFrameContextMenu::AddMarkedFrameContextSection(&InMenu, Sequencer, MarkerItem->GetMarkedFrameIndex(), /*bInIncludeDisplayModeSection=*/false);
}

} // namespace UE::SequenceNavigator

#undef LOCTEXT_NAMESPACE
