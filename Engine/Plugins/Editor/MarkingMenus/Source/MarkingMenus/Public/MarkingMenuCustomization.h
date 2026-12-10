// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Framework/Commands/InputChord.h"
#include "InputCoreTypes.h"
#include "Internationalization/Text.h"
#include "MarkingMenuTypes.h"
#include "UObject/NameTypes.h"
#include "UObject/ObjectMacros.h"

#include "MarkingMenuCustomization.generated.h"

/** How a user entry runs. */
UENUM(BlueprintType)
enum class EMarkingMenuUserActionType : uint8
{
	/** Runs a registered UI command, resolved through the menu's context. */
	EditorCommand,

	/** Runs a Python script through the console. */
	Python,

	/** Runs a console command. */
	ConsoleCommand,

	/** Opens another marking menu by name. */
	Menu UMETA(DisplayName = "Marking Menu")
};

/** Moves or hides one registered entry of a menu. */
USTRUCT()
struct FMarkingMenuEntryOverride
{
	GENERATED_BODY()

	/** Name of the registered entry. */
	UPROPERTY(EditAnywhere, Category = "Marking Menus")
	FName EntryName;

	/** Defaults to Overflow so a half-filled element never displaces anything. */
	UPROPERTY(EditAnywhere, Category = "Marking Menus", meta = (EditCondition = "!bHidden"))
	EMarkingMenuSlot Slot = EMarkingMenuSlot::Overflow;

	UPROPERTY(EditAnywhere, Category = "Marking Menus")
	bool bHidden = false;
};

/** An entry the user added to a menu. */
USTRUCT(BlueprintType)
struct FMarkingMenuUserEntry
{
	GENERATED_BODY()

	/** Identity of the entry in the layout. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Marking Menus")
	FName Name;

	/** When empty, the command's label is used, or else the script. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Marking Menus")
	FText Label;

	/** Style set and style name of the icon. Both must be set, otherwise the command's icon is used. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Marking Menus")
	FName IconStyleSet;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Marking Menus")
	FName IconStyleName;

	/** Defaults to Overflow so a half-filled element never displaces anything. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Marking Menus")
	EMarkingMenuSlot Slot = EMarkingMenuSlot::Overflow;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Marking Menus")
	EMarkingMenuUserActionType ActionType = EMarkingMenuUserActionType::EditorCommand;

	/** "BindingContext.CommandName". */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Marking Menus", meta = (EditCondition = "ActionType == EMarkingMenuUserActionType::EditorCommand", EditConditionHides))
	FName Command;

	/** The Python script or console command line. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Marking Menus", meta = (EditCondition = "ActionType == EMarkingMenuUserActionType::Python || ActionType == EMarkingMenuUserActionType::ConsoleCommand", EditConditionHides, MultiLine = true))
	FString Script;

	/** The menu a Menu entry opens. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Marking Menus", meta = (EditCondition = "ActionType == EMarkingMenuUserActionType::Menu", EditConditionHides))
	FName SubMenu;
};

/** The user's changes to one menu. */
USTRUCT()
struct FMarkingMenuCustomization
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Marking Menus")
	FName MenuName;

	UPROPERTY(EditAnywhere, Category = "Marking Menus", meta = (TitleProperty = "EntryName"))
	TArray<FMarkingMenuEntryOverride> Overrides;

	UPROPERTY(EditAnywhere, Category = "Marking Menus", meta = (TitleProperty = "Label"))
	TArray<FMarkingMenuUserEntry> UserEntries;
};

/** A marking menu the user created. Its layout is edited like any menu's, through FMarkingMenuCustomization. */
USTRUCT()
struct FMarkingMenuCustomMenu
{
	GENERATED_BODY()

	/** Identity of the menu, MarkingMenus.Custom.<n>. */
	UPROPERTY(EditAnywhere, Category = "Marking Menus")
	FName MenuName;

	UPROPERTY(EditAnywhere, Category = "Marking Menus")
	FText DisplayName;

	/** The context provider whose context the menu opens in. */
	UPROPERTY(EditAnywhere, Category = "Marking Menus")
	FName ProviderName;
};

/** Enables, disables or rebinds the input of one trigger. */
USTRUCT()
struct FMarkingMenuTriggerOverride
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Marking Menus")
	FName TriggerName;

	UPROPERTY(EditAnywhere, Category = "Marking Menus")
	bool bEnabled = true;

	/** When false, Chord and MouseButton are ignored and the trigger keeps its command's chord. */
	UPROPERTY(EditAnywhere, Category = "Marking Menus")
	bool bOverrideInput = false;

	UPROPERTY(EditAnywhere, Category = "Marking Menus")
	FInputChord Chord;

	/** None means key-only. */
	UPROPERTY(EditAnywhere, Category = "Marking Menus")
	FKey MouseButton;
};
