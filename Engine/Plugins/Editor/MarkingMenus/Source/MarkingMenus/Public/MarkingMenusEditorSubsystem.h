// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "EditorSubsystem.h"
#include "Framework/Commands/InputChord.h"
#include "InputCoreTypes.h"
#include "Internationalization/Text.h"
#include "MarkingMenuCustomization.h"
#include "MarkingMenuScriptingTypes.h"
#include "MarkingMenuTypes.h"
#include "Templates/UniquePtr.h"
#include "ToolsetCore/ToolsetProvider.h"
#include "ToolsetCore/ToolsetRegistration.h"
#include "UObject/NameTypes.h"
#include "UObject/ObjectMacros.h"

#include "MarkingMenusEditorSubsystem.generated.h"

#define UE_API MARKINGMENUS_API

/**
 * Script and agent access to the marking menus in Editor Preferences: their slots, keys, user entries and custom menus.
 * A marking menu is named by its menu name (ListMenus); a submenu by "<parent menu>.<entry name>". Built-in entries come
 * from the menu and can be moved, hidden or reset; user entries (User.<n>) are added, edited and removed; custom menus
 * start empty and fill with user entries. Workflow: ListMenus, GetMenu, then MoveEntry, AddUserEntry or SetMenuKey;
 * CreateCustomMenu plus an AddUserEntry of type Menu nests one menu in another. Reading built-in entries needs the place
 * the menu opens over (LayoutUnavailableReason says which). Every change is one undo step and is saved to your
 * preferences at once. Errors raise with a message starting with "[Code:Argument]".
 * Each menu lists its triggers in Triggers; the key and on/off functions change all of them, or the one named by TriggerName.
 * Names: a menu by its menu name, such as MarkingMenus.LevelViewport.Navigation or MarkingMenus.Custom.3, and a submenu by <parent menu>.<entry name>; a built-in entry by its entry name and a user entry by User.<n>; a slot is an EMarkingMenuSlot and an entry type an EMarkingMenuUserActionType; a place is a provider name such as LevelViewport or Sequencer (ListPlaces); a command is BindingContext.CommandName (ListCommands); a key is an FInputChord plus a mouse button FKey, where None means key-only.
 */
UCLASS(MinimalAPI)
class UMarkingMenusEditorSubsystem : public UEditorSubsystem, public IToolsetProvider
{
	GENERATED_BODY()

public:
	//~ Begin UEditorSubsystem
	UE_API virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	UE_API virtual void Deinitialize() override;
	//~ End UEditorSubsystem

	//~ Begin IToolsetProvider
	virtual bool UsesInstanceDispatch() const override
	{
		return true;
	}
	UE_API virtual UObject* ResolveToolDispatchTarget() const override;
	//~ End IToolsetProvider

	/**
	 * Lists every marking menu that has a trigger, built-in and custom, in the order the preferences panel lists them, each
	 * as GetMenu returns it. A menu whose place is not open right now has empty Items and HiddenEntries and says why in
	 * LayoutUnavailableReason. Never raises.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	UE_API TArray<FMarkingMenuScriptingMenuInfo> ListMenus() const;

	/**
	 * Returns a menu's key, whether it is on, its layout as it would open now, and its user entries.
	 * Items and HiddenEntries need the place the menu opens over (for example an open level viewport); without it, or when
	 * the menu doesn't have the named submenu right now, they are empty and LayoutUnavailableReason says why. A submenu has
	 * no key, so its key fields keep their defaults.
	 * Raises NotFound when MenuName doesn't start with a menu name from ListMenus.
	 * @param MenuName A menu name from ListMenus, or a submenu as "<parent menu>.<entry name>" (an item's SubMenuName).
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	UE_API FMarkingMenuScriptingMenuInfo GetMenu(FName MenuName) const;

	/** Lists the places a marking menu can open over, sorted by name, each with where its menus open. Their names are what Place arguments take. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	UE_API TArray<FMarkingMenuScriptingPlaceInfo> ListPlaces() const;

	/**
	 * Lists the editor commands a user entry can run, named "BindingContext.CommandName" as an entry's Command takes them.
	 * Returns at most 100: the menu's suggested commands first (bSuggested), then the rest by context and label.
	 * TotalMatches counts every match.
	 * Raises NotFound when MenuName is set and doesn't start with a menu name from ListMenus.
	 * @param MenuName The menu whose suggested commands come first; a submenu uses its root menu's. None for no suggestions.
	 * @param SearchText Case-insensitive text matched against the command name and label. Empty matches every command.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	UE_API FMarkingMenuScriptingCommandList ListCommands(FName MenuName, const FString& SearchText) const;

	/**
	 * Sets the key that opens a menu, replacing the one its editor command gives it. Chord.Key is a key name such as K; a None MouseButton makes the menu key-only. From Python, build a key with unreal.Key() and import_text, for example k = unreal.Key(); k.import_text('K'); over MCP pass {"KeyName": "K"}.
	 * Chord may carry modifiers. MouseButton is None, LeftMouseButton, RightMouseButton or MiddleMouseButton, and the menu opens when that button is pressed while Chord is held.
	 * Raises NotFound when MenuName is a submenu (a submenu has no key) or not a menu, or TriggerName is not one of the menu's triggers, and InvalidArgument when Chord.Key is None, a mouse button or a modifier key, or MouseButton is any other key.
	 * @param MenuName A menu name from ListMenus.
	 * @param TriggerName A trigger name from the menu's Triggers; None for every trigger of the menu.
	 * @return The updated menu, as GetMenu returns it.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	UE_API FMarkingMenuScriptingMenuInfo SetMenuKey(FName MenuName, const FInputChord& Chord, const FKey& MouseButton, FName TriggerName = NAME_None);

	/**
	 * Returns a menu to the key its editor command gives it, undoing SetMenuKey. Does nothing when the menu has no key of its own set.
	 * Raises NotFound when MenuName is a submenu or not a menu, or TriggerName is not one of the menu's triggers.
	 * @param MenuName A menu name from ListMenus.
	 * @param TriggerName A trigger name from the menu's Triggers; None for every trigger of the menu.
	 * @return The updated menu, as GetMenu returns it.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	UE_API FMarkingMenuScriptingMenuInfo ResetMenuKey(FName MenuName, FName TriggerName = NAME_None);

	/**
	 * Turns a menu's key on or off. While off, its key does only its normal job; the menu keeps its key, layout and entries, and a Marking Menu entry in another menu still opens it.
	 * Raises NotFound when MenuName is a submenu or not a menu, or TriggerName is not one of the menu's triggers.
	 * @param MenuName A menu name from ListMenus.
	 * @param bEnabled True to turn the menu's key on, false to turn it off.
	 * @param TriggerName A trigger name from the menu's Triggers; None for every trigger of the menu.
	 * @return The updated menu, as GetMenu returns it.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	UE_API FMarkingMenuScriptingMenuInfo SetMenuEnabled(FName MenuName, bool bEnabled, FName TriggerName = NAME_None);

	/**
	 * Removes every change made to a menu's layout: moved and hidden built-in entries and all user entries. Its key and on/off state stay.
	 * Does nothing when the menu has no changes. Raises NotFound when MenuName doesn't start with a menu name from ListMenus.
	 * @param MenuName A menu name from ListMenus, or a submenu as "<parent menu>.<entry name>".
	 * @return The updated menu, as GetMenu returns it.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	UE_API FMarkingMenuScriptingMenuInfo ResetMenuLayout(FName MenuName);

	/**
	 * Puts an entry in a slot and shows it if it was hidden. Whatever else was pinned to a radial slot moves to Overflow. Works on built-in entries and on user entries.
	 * Overflow is the list under the compass. A Marking Menu user entry (type Menu) takes radial slots only.
	 * A built-in entry is checked against the menu as it opens now, so it needs the place the menu opens over (GetMenu's LayoutUnavailableReason says if it is missing); a user entry doesn't, and moving one in a submenu that can't be read right now logs a warning, as AddUserEntry does.
	 * Raises NotFound when MenuName or EntryName is unknown, and InvalidArgument when EntryName is None (unnamed entries, such as cameras, can't be changed) or Slot is Overflow for a Marking Menu user entry.
	 * @param MenuName A menu name from ListMenus, or a submenu as "<parent menu>.<entry name>".
	 * @param EntryName A built-in entry's name, or a user entry's User.<n> name, from GetMenu.
	 * @param Slot The slot to put the entry in.
	 * @return The updated menu, as GetMenu returns it.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	UE_API FMarkingMenuScriptingMenuInfo MoveEntry(FName MenuName, FName EntryName, EMarkingMenuSlot Slot);

	/**
	 * Hides a built-in entry, which frees its slot. ResetEntry or MoveEntry brings it back. Needs the place the menu opens over, like MoveEntry.
	 * Raises NotFound when MenuName or EntryName is unknown, and InvalidArgument when EntryName is a user entry (use RemoveUserEntry) or None (unnamed entries can't be changed).
	 * @param MenuName A menu name from ListMenus, or a submenu as "<parent menu>.<entry name>".
	 * @param EntryName A built-in entry's name from GetMenu, including the names in HiddenEntries.
	 * @return The updated menu, as GetMenu returns it.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	UE_API FMarkingMenuScriptingMenuInfo HideEntry(FName MenuName, FName EntryName);

	/**
	 * Puts a built-in entry back where the menu put it, shown. Also clears a hidden entry the menu no longer has. Needs the place the menu opens over, like MoveEntry.
	 * Raises NotFound when MenuName or EntryName is unknown, and InvalidArgument when EntryName is a user entry (use RemoveUserEntry) or None (unnamed entries can't be changed).
	 * @param MenuName A menu name from ListMenus, or a submenu as "<parent menu>.<entry name>".
	 * @param EntryName A built-in entry's name from GetMenu, including the names in HiddenEntries.
	 * @return The updated menu, as GetMenu returns it.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	UE_API FMarkingMenuScriptingMenuInfo ResetEntry(FName MenuName, FName EntryName);

	/**
	 * Adds a user entry to a menu and returns it as stored, with its User.<n> name. Entry.Name is ignored. Entry.Slot defaults to Overflow; a radial slot moves whatever was pinned there to Overflow.
	 * Entry.ActionType decides which field runs: Command for EditorCommand (a name from ListCommands), Script for Python and ConsoleCommand (not blank), SubMenu for Menu (a menu name from ListMenus other than MenuName; it needs no key; radial slots only).
	 * Entry.Label and the icon fields may be empty.
	 * A submenu that can't be read right now still takes the entry, since it may exist only in another mode, and a warning is logged; GetMenu's LayoutUnavailableReason says why.
	 * Raises NotFound when MenuName is unknown, Command is not a command, or SubMenu is not a menu from ListMenus; InvalidArgument for a blank script, a Menu entry in Overflow or without a SubMenu, or a Menu entry that targets its own menu.
	 * @param MenuName A menu name from ListMenus, or a submenu as "<parent menu>.<entry name>".
	 * @param Entry The entry to add.
	 * @return The stored entry.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	UE_API FMarkingMenuUserEntry AddUserEntry(FName MenuName, const FMarkingMenuUserEntry& Entry);

	/**
	 * Replaces the user entry named Entry.Name with Entry, all of its fields, so start from the entry GetMenu returned. The same checks and submenu warning as AddUserEntry apply.
	 * Raises NotFound when MenuName is unknown or the menu has no user entry named Entry.Name, and otherwise as AddUserEntry does.
	 * @param MenuName A menu name from ListMenus, or a submenu as "<parent menu>.<entry name>".
	 * @param Entry The entry to store, named as one of the menu's UserEntries.
	 * @return The updated menu, as GetMenu returns it.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	UE_API FMarkingMenuScriptingMenuInfo UpdateUserEntry(FName MenuName, const FMarkingMenuUserEntry& Entry);

	/**
	 * Deletes a user entry. Raises NotFound when MenuName is unknown or the menu has no user entry named EntryName.
	 * @param MenuName A menu name from ListMenus, or a submenu as "<parent menu>.<entry name>".
	 * @param EntryName A user entry's User.<n> name, from GetMenu's UserEntries.
	 * @return The updated menu, as GetMenu returns it.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	UE_API FMarkingMenuScriptingMenuInfo RemoveUserEntry(FName MenuName, FName EntryName);

	/**
	 * Creates an empty custom marking menu with a trigger of its own and returns it, with its MarkingMenus.Custom.<n> menu name. It has no key until SetMenuKey gives it one, and no entries until AddUserEntry fills it.
	 * A blank DisplayName gets a default name ("Custom Marking Menu", numbered when taken). Place is the place the menu opens over; None picks LevelViewport when it exists.
	 * Raises NotFound when Place is not a place from ListPlaces.
	 * @param DisplayName The name shown for the menu. Empty for a default name.
	 * @param Place A place name from ListPlaces, or None.
	 * @return The new menu, as GetMenu returns it.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	UE_API FMarkingMenuScriptingMenuInfo CreateCustomMenu(const FText& DisplayName, FName Place);

	/**
	 * Renames a custom menu. Does nothing when DisplayName is the menu's current name.
	 * Raises NotFound when MenuName is not a menu, and InvalidArgument when MenuName is not a custom menu or DisplayName is blank.
	 * @param MenuName A custom menu's name from ListMenus (bIsCustom).
	 * @param DisplayName The new name, not blank.
	 * @return The updated menu, as GetMenu returns it.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	UE_API FMarkingMenuScriptingMenuInfo RenameCustomMenu(FName MenuName, const FText& DisplayName);

	/**
	 * Changes the place a custom menu opens over. Its entries and key stay.
	 * Raises NotFound when MenuName is not a menu or Place is not a place from ListPlaces, and InvalidArgument when MenuName is not a custom menu.
	 * @param MenuName A custom menu's name from ListMenus (bIsCustom).
	 * @param Place A place name from ListPlaces.
	 * @return The updated menu, as GetMenu returns it.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	UE_API FMarkingMenuScriptingMenuInfo SetCustomMenuOpensOver(FName MenuName, FName Place);

	/**
	 * Deletes a custom menu with its key, its entries, and every Marking Menu entry in other menus that opens it.
	 * Raises NotFound when MenuName is not a menu, and InvalidArgument when MenuName is not a custom menu.
	 * @param MenuName A custom menu's name from ListMenus (bIsCustom).
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	UE_API void DeleteCustomMenu(FName MenuName);

	/**
	 * Removes every marking menu change: moved and hidden entries, user entries, keys, on/off states and custom menus, and sets the hold delay, dead zone and selection radius to their defaults. Undo brings it all back.
	 * Never raises.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	UE_API void RevertToDefaults();

private:
	TUniquePtr<UE::Toolset::FToolsetRegistration> ToolsetRegistration;
};

#undef UE_API
