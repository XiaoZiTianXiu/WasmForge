// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Customization/MarkingMenuPreview.h"
#include "Framework/Commands/InputChord.h"
#include "Input/Reply.h"
#include "InputCoreTypes.h"
#include "Internationalization/Text.h"
#include "MarkingMenuCustomization.h"
#include "MarkingMenuTypes.h"
#include "Styling/SlateTypes.h"
#include "Templates/FunctionFwd.h"
#include "Templates/SharedPointer.h"
#include "ToolMenu.h"
#include "Types/SlateEnums.h"
#include "UObject/NameTypes.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

class SWidget;
class UMarkingMenuUserSettings;

/**
 * The customization panel on the Marking Menus preferences page. It shows one trigger's menu as it would open now,
 * generated against the trigger provider's preview context, and edits it in place. Every edit is one undo step that
 * writes the settings CDO and saves it to the global user config. Every edit except a text field's focus-loss commit
 * then rebuilds the whole panel, as does an undo or redo.
 */
class SMarkingMenuCustomizationPanel : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SMarkingMenuCustomizationPanel)
	{
	}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

private:
	enum class ESelectionKind : uint8
	{
		None,
		Slot,
		Overflow,
		Hidden
	};

	struct FSelection
	{
		ESelectionKind Kind = ESelectionKind::None;

		/** The radial slot, for ESelectionKind::Slot. Overflow means the Add to Overflow row, which takes new entries like an empty slot. */
		EMarkingMenuSlot Slot = EMarkingMenuSlot::N;

		/** The entry, for ESelectionKind::Overflow and ESelectionKind::Hidden. */
		FName EntryName;
	};

	/** One level of the shown menu: the root menu, or a submenu opened from the level before it. */
	struct FShownMenu
	{
		TStrongObjectPtr<UToolMenu> Menu;

		/** The parent's entry that opens this submenu. None for the root. */
		FName EntryName;

		/** The menu a Marking Menu entry opens, found again by this name. None for the root and for ToolMenus submenus, which are found again by EntryName. */
		FName TargetMenuName;

		FText Label;

		/** Where EntryName sat in the parent when the submenu was opened. */
		EMarkingMenuSlot Slot = EMarkingMenuSlot::Overflow;
	};

	enum class EUserEntryTextField : uint8
	{
		Label,
		IconStyleSet,
		IconStyleName,
		Script
	};

	/** Regenerates the shown menus and the preview, then replaces the panel content. */
	void Rebuild();

	/** Replaces the panel content from the current state without regenerating anything. */
	void RefreshContent();

	void RefreshCommandOptions();

	/** Fills the Suggested combo from the contexts suggested for the selected trigger's menu, which every submenu shares. */
	void RefreshSuggestedCommandOptions();

	/** Adds an editor command entry to the selected empty slot, then saves and rebuilds. */
	void AddCommandEntryToSelectedSlot(FName InCommand);

	/** Applies PendingSelectionEntryName and drops a selection whose entry is gone. */
	void ResolveSelection();

	/**
	 * Runs InEdit through UE::MarkingMenus::Private::EditUserSettings, so a change to the settings is one named undo step
	 * that is saved and synced, and an edit that changes nothing records none. Every write to the settings goes through here.
	 * @param InTransactionName The name shown in the undo history.
	 * @param InEdit The edit to apply. It runs before the panel is rebuilt, so panel state it reads is still current.
	 * @param bInRebuild False for a text field's focus-loss commit, where rebuilding would swallow the click that moved focus.
	 */
	void EditSettings(const FText& InTransactionName, TFunctionRef<void(UMarkingMenuUserSettings&)> InEdit, bool bInRebuild = true);

	const FMarkingMenuTrigger* GetSelectedTrigger() const;
	UToolMenu* GetShownMenu() const;
	FName GetShownMenuName() const;

	/** The display name of the menu at InDepth of MenuStack. */
	FText GetMenuLabel(int32 InDepth) const;

	/** The previewed item the selection points at, or null for an empty slot, a hidden entry or no selection. */
	const UE::MarkingMenus::Private::FMarkingMenuPreviewItem* FindSelectedItem() const;

	/** The selected item's slot: the radial slot, or Overflow. */
	EMarkingMenuSlot GetSelectedItemSlot() const;

	const FMarkingMenuUserEntry* FindSelectedUserEntry(const UMarkingMenuUserSettings& InSettings) const;

	TSharedRef<SWidget> MakeContent();
	TSharedRef<SWidget> MakeHeader();
	TSharedRef<SWidget> MakeCustomMenuRow(const FMarkingMenuCustomMenu& InCustomMenu);
	TSharedRef<SWidget> MakeTriggerRow(const FMarkingMenuTrigger& InTrigger);
	TSharedRef<SWidget> MakeSubMenuRow();
	TSharedRef<SWidget> MakePreview();
	TSharedRef<SWidget> MakeSlotCell(EMarkingMenuSlot InSlot);
	TSharedRef<SWidget> MakeCenterCell();
	TSharedRef<SWidget> MakeSelectionActions();
	TSharedRef<SWidget> MakeEmptySlotActions();
	TSharedRef<SWidget> MakeRegisteredItemActions(const UE::MarkingMenus::Private::FMarkingMenuPreviewItem& InItem);
	TSharedRef<SWidget> MakeUserItemActions(const UE::MarkingMenus::Private::FMarkingMenuPreviewItem& InItem, const FMarkingMenuUserEntry& InUserEntry);
	TSharedRef<SWidget> MakeHiddenEntryActions();

	/** @param bInRadialSlotsOnly Leaves out Overflow, for a Marking Menu entry, which opens only from a radial slot. */
	TSharedRef<SWidget> MakeMoveToCombo(bool bInRadialSlotsOnly = false);

	TSharedRef<SWidget> MakeTriggerOptionWidget(TSharedPtr<int32> InOption) const;
	TSharedRef<SWidget> MakeProviderOptionWidget(TSharedPtr<FName> InOption) const;
	TSharedRef<SWidget> MakeMouseButtonOptionWidget(TSharedPtr<FKey> InOption) const;
	TSharedRef<SWidget> MakeSlotOptionWidget(TSharedPtr<EMarkingMenuSlot> InOption) const;
	TSharedRef<SWidget> MakeRegisteredEntryOptionWidget(TSharedPtr<UE::MarkingMenus::Private::FMarkingMenuPreviewEntry> InOption) const;
	TSharedRef<SWidget> MakeCommandOptionWidget(TSharedPtr<FString> InOption) const;

	void OnTriggerSelected(TSharedPtr<int32> InOption, ESelectInfo::Type InSelectInfo);
	FReply OnAddCustomMenuClicked();
	FReply OnBackClicked();
	FReply OnResetMenuClicked();
	FReply OnRevertToDefaultsClicked();
	FReply OnRefreshClicked();

	/** InMenuName is bound when the custom menu row is made, so a commit that arrives after the shown menu changed still edits the menu its widget showed. */
	void OnCustomMenuNameCommitted(const FText& InText, ETextCommit::Type InCommitType, FName InMenuName);
	void OnCustomMenuProviderSelected(TSharedPtr<FName> InOption, ESelectInfo::Type InSelectInfo, FName InMenuName);
	FReply OnDeleteCustomMenuClicked(FName InMenuName);

	void OnTriggerKeySelected(const FInputChord& InChord);
	FReply OnClearTriggerKeyClicked();
	void OnMouseButtonSelected(TSharedPtr<FKey> InOption, ESelectInfo::Type InSelectInfo);
	FReply OnResetTriggerInputClicked();
	void OnTriggerEnabledChanged(ECheckBoxState InState);

	FReply OnSlotClicked(EMarkingMenuSlot InSlot);
	FReply OnOverflowItemClicked(FName InEntryName);
	FReply OnHiddenEntryClicked(FName InEntryName);
	FReply OnRestoreClicked(FName InEntryName);

	void OnPlaceEntrySelected(TSharedPtr<UE::MarkingMenus::Private::FMarkingMenuPreviewEntry> InOption, ESelectInfo::Type InSelectInfo);
	void OnAddCommandSelected(TSharedPtr<FString> InOption, ESelectInfo::Type InSelectInfo);
	void OnAddSuggestedCommandSelected(TSharedPtr<FString> InOption, ESelectInfo::Type InSelectInfo);
	void OnAddMarkingMenuSelected(TSharedPtr<FString> InOption, ESelectInfo::Type InSelectInfo);
	FReply OnAddScriptEntryClicked(EMarkingMenuUserActionType InActionType);

	void OnMoveToSelected(TSharedPtr<EMarkingMenuSlot> InOption, ESelectInfo::Type InSelectInfo);
	FReply OnClearClicked();
	FReply OnResetEntryClicked();
	FReply OnOpenSubMenuClicked();

	void OnUserEntryTextCommitted(const FText& InText, ETextCommit::Type InCommitType, EUserEntryTextField InField);
	void OnUserEntryCommandSelected(TSharedPtr<FString> InOption, ESelectInfo::Type InSelectInfo);
	void OnUserEntryTargetSelected(TSharedPtr<FString> InOption, ESelectInfo::Type InSelectInfo);
	FReply OnDeleteUserEntryClicked();

	/** The shown trigger. A name survives triggers being registered or removed between rebuilds, where an index would not. */
	FName SelectedTriggerName;

	/** Index of SelectedTriggerName in Triggers, found again by every Rebuild. INDEX_NONE when there are no triggers. */
	int32 SelectedTriggerIndex = INDEX_NONE;

	/** IMarkingMenusModule::GetTriggers() as of the last Rebuild. */
	TArray<FMarkingMenuTrigger> Triggers;

	/** The root menu first, then each open submenu. Empty when the root could not be generated. */
	TArray<FShownMenu> MenuStack;

	/** False when the selected trigger's provider has nothing to preview against, such as no level viewport. */
	bool bHasPreviewContext = false;

	/** The preview of MenuStack.Last(). */
	UE::MarkingMenus::Private::FMarkingMenuPreview Preview;

	/** True when MenuStack.Last() is a custom menu, which has no registered entries and is filled by user entries alone. */
	bool bIsShownMenuCustom = false;

	FSelection Selection;

	/** An edited entry to select wherever the next Rebuild places it, so the selection follows a move. */
	FName PendingSelectionEntryName;

	/** Combo options. The combos keep pointers to these arrays, so they live as long as the panel. */
	TArray<TSharedPtr<int32>> TriggerOptions;
	TArray<TSharedPtr<FKey>> MouseButtonOptions;
	TArray<TSharedPtr<EMarkingMenuSlot>> SlotOptions;

	/** SlotOptions without Overflow. */
	TArray<TSharedPtr<EMarkingMenuSlot>> RadialSlotOptions;

	TArray<TSharedPtr<UE::MarkingMenus::Private::FMarkingMenuPreviewEntry>> RegisteredEntryOptions;

	/** IMarkingMenusModule::GetContextProviderNames() as of the last Rebuild. */
	TArray<TSharedPtr<FName>> ProviderOptions;

	/** Display strings of Editing::GetMenuOptions() for the shown menu, with their menu names at the same indices. */
	TArray<TSharedPtr<FString>> MenuOptionStrings;
	TArray<FName> MenuOptionValues;

	/** Display strings of Editing::GetCommandOptions(), with their values at the same indices. */
	TArray<TSharedPtr<FString>> CommandOptionStrings;
	TArray<FName> CommandOptionValues;

	/** The same for the commands of the selected trigger's suggested contexts. Empty hides the Suggested combo. */
	TArray<TSharedPtr<FString>> SuggestedCommandOptionStrings;
	TArray<FName> SuggestedCommandOptionValues;
};
