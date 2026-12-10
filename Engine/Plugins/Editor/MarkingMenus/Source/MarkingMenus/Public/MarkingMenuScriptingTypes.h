// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Framework/Commands/InputChord.h"
#include "InputCoreTypes.h"
#include "Internationalization/Text.h"
#include "MarkingMenuCustomization.h"
#include "MarkingMenuTypes.h"
#include "UObject/NameTypes.h"
#include "UObject/ObjectMacros.h"

#include "MarkingMenuScriptingTypes.generated.h"

/** Where an item of a menu's layout comes from. */
UENUM(BlueprintType)
enum class EMarkingMenuScriptingItemSource : uint8
{
	/** A built-in entry in the slot the menu gave it. */
	Registered,

	/** A built-in entry the user moved to its slot. */
	Moved,

	/** A user entry, stored in the menu's UserEntries. */
	User
};

/** One item of a menu's layout, as the menu would open now. */
USTRUCT(BlueprintType)
struct FMarkingMenuScriptingItemInfo
{
	GENERATED_BODY()

	/** The built-in entry's name, or the user entry's User.<n> name. */
	UPROPERTY(BlueprintReadOnly, Category = "Marking Menus")
	FName EntryName;

	UPROPERTY(BlueprintReadOnly, Category = "Marking Menus")
	FText Label;

	/** The slot the item is drawn in. Overflow is the list under the compass. */
	UPROPERTY(BlueprintReadOnly, Category = "Marking Menus")
	EMarkingMenuSlot Slot = EMarkingMenuSlot::Overflow;

	UPROPERTY(BlueprintReadOnly, Category = "Marking Menus")
	EMarkingMenuScriptingItemSource Source = EMarkingMenuScriptingItemSource::Registered;

	/** False when the item can't run right now, for example a command that is not mapped where the menu opens. It keeps its slot. */
	UPROPERTY(BlueprintReadOnly, Category = "Marking Menus")
	bool bEnabled = true;

	/** The menu the item opens, which GetMenu takes: a Marking Menu entry's target, or a submenu's "<menu>.<entry name>". None when the item opens no menu. */
	UPROPERTY(BlueprintReadOnly, Category = "Marking Menus")
	FName SubMenuName;
};

/** A built-in entry the user hid. */
USTRUCT(BlueprintType)
struct FMarkingMenuScriptingEntryInfo
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Marking Menus")
	FName EntryName;

	/** The entry's label, or its name when the menu doesn't have the entry right now. */
	UPROPERTY(BlueprintReadOnly, Category = "Marking Menus")
	FText Label;
};

/** One trigger of a marking menu: a place and key that open it. A menu can have several, for example one per editor. */
USTRUCT(BlueprintType)
struct FMarkingMenuScriptingTriggerInfo
{
	GENERATED_BODY()

	/** The trigger's name, such as Sequencer.Interpolation. It is what TriggerName arguments take. */
	UPROPERTY(BlueprintReadOnly, Category = "Marking Menus")
	FName Name;

	/** The name the preferences panel shows. */
	UPROPERTY(BlueprintReadOnly, Category = "Marking Menus")
	FText DisplayName;

	/** The place the trigger opens the menu over, one of ListPlaces. */
	UPROPERTY(BlueprintReadOnly, Category = "Marking Menus")
	FName Place;

	/** The key that opens the menu here. Its Key is invalid when the trigger has no key. */
	UPROPERTY(BlueprintReadOnly, Category = "Marking Menus")
	FInputChord Chord;

	/** The mouse button that opens the menu while Chord is held. None when the key alone opens it. */
	UPROPERTY(BlueprintReadOnly, Category = "Marking Menus")
	FKey MouseButton;

	/** True when the key was set in the marking menu preferences; false when it comes from the menu's editor command. */
	UPROPERTY(BlueprintReadOnly, Category = "Marking Menus")
	bool bKeyIsOverride = false;

	/** False when the user turned the trigger off. */
	UPROPERTY(BlueprintReadOnly, Category = "Marking Menus")
	bool bEnabled = true;

	/** The key as the panel shows it, such as "W + Left Mouse Button", or "No key (won't open)". */
	UPROPERTY(BlueprintReadOnly, Category = "Marking Menus")
	FText KeyText;
};

/** A marking menu: its key, its layout as it would open now, and the user's entries in it. */
USTRUCT(BlueprintType)
struct FMarkingMenuScriptingMenuInfo
{
	GENERATED_BODY()

	/** The name the other functions take, such as MarkingMenus.LevelViewport.Navigation, or "<parent menu>.<entry name>" for a submenu. */
	UPROPERTY(BlueprintReadOnly, Category = "Marking Menus")
	FName MenuName;

	/** The first trigger's name as the preferences panel shows it. A submenu's is its entry name. */
	UPROPERTY(BlueprintReadOnly, Category = "Marking Menus")
	FText DisplayName;

	/** True for a menu the user created. */
	UPROPERTY(BlueprintReadOnly, Category = "Marking Menus")
	bool bIsCustom = false;

	/** The place the first trigger opens the menu over, one of ListPlaces. A submenu's is its root menu's. */
	UPROPERTY(BlueprintReadOnly, Category = "Marking Menus")
	FName Place;

	/** The key that opens the menu, from its first trigger; Triggers lists them all. Its Key is invalid when the menu has no key, and always for a submenu. */
	UPROPERTY(BlueprintReadOnly, Category = "Marking Menus")
	FInputChord Chord;

	/** The mouse button that opens the menu from its first trigger while Chord is held. None when the key alone opens it. */
	UPROPERTY(BlueprintReadOnly, Category = "Marking Menus")
	FKey MouseButton;

	/** True when the first trigger's key was set in the marking menu preferences; false when it comes from the menu's editor command. */
	UPROPERTY(BlueprintReadOnly, Category = "Marking Menus")
	bool bKeyIsOverride = false;

	/** False when the user turned the menu's first trigger off. Triggers has each trigger's on/off state. */
	UPROPERTY(BlueprintReadOnly, Category = "Marking Menus")
	bool bEnabled = true;

	/** The first trigger's key as the panel shows it, such as "W + Left Mouse Button", or "No key (won't open)". Empty for a submenu. */
	UPROPERTY(BlueprintReadOnly, Category = "Marking Menus")
	FText KeyText;

	/** Every trigger that opens the menu, in the order the preferences panel lists them. The key fields above describe the first. Empty for a submenu. */
	UPROPERTY(BlueprintReadOnly, Category = "Marking Menus")
	TArray<FMarkingMenuScriptingTriggerInfo> Triggers;

	/** The layout in slot order N, NE, E, SE, S, SW, W, NW, then Overflow. Empty when LayoutUnavailableReason is set. */
	UPROPERTY(BlueprintReadOnly, Category = "Marking Menus")
	TArray<FMarkingMenuScriptingItemInfo> Items;

	/** The built-in entries the user hid, including ones the menu doesn't have right now. Empty when LayoutUnavailableReason is set. */
	UPROPERTY(BlueprintReadOnly, Category = "Marking Menus")
	TArray<FMarkingMenuScriptingEntryInfo> HiddenEntries;

	/** The user entries stored for the menu, in the form AddUserEntry and UpdateUserEntry take. Listed even when the layout can't be read. */
	UPROPERTY(BlueprintReadOnly, Category = "Marking Menus")
	TArray<FMarkingMenuUserEntry> UserEntries;

	/** Why Items and HiddenEntries could not be read right now, for example because the place the menu opens over is not open. Empty when they were read. */
	UPROPERTY(BlueprintReadOnly, Category = "Marking Menus")
	FString LayoutUnavailableReason;
};

/** A place a marking menu can open over. */
USTRUCT(BlueprintType)
struct FMarkingMenuScriptingPlaceInfo
{
	GENERATED_BODY()

	/** The name Place arguments take, such as LevelViewport or Sequencer. */
	UPROPERTY(BlueprintReadOnly, Category = "Marking Menus")
	FName Name;

	/** Where its menus open, such as "Level viewports, in Animation mode". May be empty. */
	UPROPERTY(BlueprintReadOnly, Category = "Marking Menus")
	FText Description;
};

/** An editor command a user entry can run. */
USTRUCT(BlueprintType)
struct FMarkingMenuScriptingCommandInfo
{
	GENERATED_BODY()

	/** "BindingContext.CommandName", the form a user entry's Command takes. */
	UPROPERTY(BlueprintReadOnly, Category = "Marking Menus")
	FName Command;

	UPROPERTY(BlueprintReadOnly, Category = "Marking Menus")
	FText Label;

	/** The description of the command's binding context, such as "Level Editor". */
	UPROPERTY(BlueprintReadOnly, Category = "Marking Menus")
	FText Context;

	/** True for the commands the menu suggests, which come first. */
	UPROPERTY(BlueprintReadOnly, Category = "Marking Menus")
	bool bSuggested = false;
};

/** The commands that matched a search, capped. */
USTRUCT(BlueprintType)
struct FMarkingMenuScriptingCommandList
{
	GENERATED_BODY()

	/** At most 100 commands: the suggested ones first, then the rest. */
	UPROPERTY(BlueprintReadOnly, Category = "Marking Menus")
	TArray<FMarkingMenuScriptingCommandInfo> Commands;

	/** How many commands matched, including those past the first 100. */
	UPROPERTY(BlueprintReadOnly, Category = "Marking Menus")
	int32 TotalMatches = 0;
};
