// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "CoreTypes.h"
#include "Framework/Commands/InputChord.h"
#include "InputCoreTypes.h"
#include "Internationalization/Text.h"
#include "MarkingMenuCustomization.h"
#include "MarkingMenuTypes.h"
#include "UObject/NameTypes.h"

class UMarkingMenuUserSettings;

/**
 * Edits on UMarkingMenuUserSettings for the customization panel. Each edit changes the first customization or trigger
 * override with a matching name, which is the one the runtime reads, and creates one at the end when there is none.
 * After an edit, a customization left with no overrides and no user entries, and a trigger override that is enabled
 * with no input override, are removed.
 */
namespace UE::MarkingMenus::Private::Editing
{
	/**
	 * Pins an entry to a slot and unhides it. Every other pinned claimant of a radial slot (a visible override or a
	 * user entry) moves to Overflow first, so the placed entry always gets the slot.
	 */
	void PlaceEntry(UMarkingMenuUserSettings& InOutSettings, FName InMenuName, FName InEntryName, EMarkingMenuSlot InSlot);

	void HideEntry(UMarkingMenuUserSettings& InOutSettings, FName InMenuName, FName InEntryName);

	/** Removes every override for the entry. */
	void ResetEntry(UMarkingMenuUserSettings& InOutSettings, FName InMenuName, FName InEntryName);

	/** Adds InEntry under the name User.<n>, the smallest n >= 1 that no user entry of the menu uses, and returns that name. A radial InEntry.Slot first moves every other pinned claimant of that slot to Overflow. */
	FName AddUserEntry(UMarkingMenuUserSettings& InOutSettings, FName InMenuName, FMarkingMenuUserEntry InEntry);

	/** Replaces the user entry with the same Name. Does nothing when there is none. When the slot changes to a radial InEntry.Slot, every other pinned claimant of that slot first moves to Overflow; an edit that keeps the slot displaces nobody. */
	void UpdateUserEntry(UMarkingMenuUserSettings& InOutSettings, FName InMenuName, const FMarkingMenuUserEntry& InEntry);

	void PlaceUserEntry(UMarkingMenuUserSettings& InOutSettings, FName InMenuName, FName InUserEntryName, EMarkingMenuSlot InSlot);

	void RemoveUserEntry(UMarkingMenuUserSettings& InOutSettings, FName InMenuName, FName InUserEntryName);

	/** Removes every customization for the menu. */
	void ResetMenu(UMarkingMenuUserSettings& InOutSettings, FName InMenuName);

	void SetTriggerEnabled(UMarkingMenuUserSettings& InOutSettings, FName InTriggerName, bool bInEnabled);

	/** Overrides the trigger's input. InMouseButton None means key-only. */
	void SetTriggerInput(UMarkingMenuUserSettings& InOutSettings, FName InTriggerName, const FInputChord& InChord, const FKey& InMouseButton);

	/** Returns the trigger to its command's input. */
	void ResetTriggerInput(UMarkingMenuUserSettings& InOutSettings, FName InTriggerName);

	/** The input a trigger responds to. */
	struct FMarkingMenuTriggerInput
	{
		FInputChord Chord;
		FKey MouseButton;
		bool bIsOverride = false;
	};

	/** The override's input when it has one; otherwise the command's first valid chord and the registered button. */
	FMarkingMenuTriggerInput GetEffectiveTriggerInput(const FMarkingMenuTrigger& InTrigger, const FMarkingMenuTriggerOverride* InOverride);

	/** "W", or "W + Left Mouse Button" for a key+mouse trigger. A trigger without a valid chord shows "No key (won't open)" alone, without a mouse button. */
	FText GetTriggerInputText(const FMarkingMenuTriggerInput& InInput);

	/** Appends a custom menu with the lowest unused id (MarkingMenus.Custom.<n>) and a display name no other custom menu uses, and returns the id. */
	FName AddCustomMenu(UMarkingMenuUserSettings& InOutSettings, FName InProviderName);

	/**
	 * Stores InDisplayName as given. Returns false and changes nothing when the menu is unknown, the text is blank
	 * after trimming, or it equals the current name exactly (case-sensitive, so a case-only rename is stored).
	 */
	bool RenameCustomMenu(UMarkingMenuUserSettings& InOutSettings, FName InMenuName, const FText& InDisplayName);

	/** True when RenameCustomMenu would change the name: the menu is known, the text is not blank after trimming, and it differs from the current name (case-sensitive). */
	bool CanRenameCustomMenu(const UMarkingMenuUserSettings& InSettings, FName InMenuName, const FText& InDisplayName);

	void SetCustomMenuProvider(UMarkingMenuUserSettings& InOutSettings, FName InMenuName, FName InProviderName);

	/** Removes the custom menu and everything that refers to it: its customization, its trigger override, and the Menu user entries of every menu that open it. */
	void DeleteCustomMenu(UMarkingMenuUserSettings& InOutSettings, FName InMenuName);

	/** Removes every customization, trigger override and custom menu, and sets the timing and gesture values to their defaults. */
	void RevertToDefaults(UMarkingMenuUserSettings& InOutSettings);

	/** LevelViewport when it is among the names, otherwise the first name, otherwise None. */
	FName GetDefaultCustomMenuProvider(TConstArrayView<FName> InProviderNames);

	struct FMarkingMenuMenuOption
	{
		FName MenuName;
		FText DisplayName;
	};

	/** One option per distinct MenuName (the first trigger wins) except InExcludedMenuName, named by the trigger's display name or else its name, sorted by that name. */
	TArray<FMarkingMenuMenuOption> GetMenuOptions(TConstArrayView<FMarkingMenuTrigger> InTriggers, FName InExcludedMenuName);

	struct FMarkingMenuCommandOption
	{
		/** "BindingContext.CommandName", the form a user entry's Command takes. */
		FName Value;

		/** "<Context description>: <Label> (<Value>)". */
		FText DisplayName;
	};

	/** Every command of every known binding context, sorted by display name. */
	TArray<FMarkingMenuCommandOption> GetCommandOptions();

	/** The commands of the named binding contexts only, sorted like the all-commands overload. A context that is not known contributes nothing. */
	TArray<FMarkingMenuCommandOption> GetCommandOptions(TConstArrayView<FName> InBindingContextNames);
}
