// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"

class FUICommandInfo;
class UToolMenu;
struct FMarkingMenuItem;
struct FMarkingMenuUserEntry;

namespace UE::MarkingMenus::Private
{
	/** Finds the command named "BindingContext.CommandName", splitting at the last dot. Null when there is no dot or no such command. */
	TSharedPtr<FUICommandInfo> FindUserEntryCommand(FName InCommand);

	/**
	 * The commands a console entry's script runs, in order: one per non-blank line, trimmed. The console takes everything
	 * after a command's name as its arguments, so each line has to run on its own.
	 */
	TArray<FString> SplitConsoleCommandLines(const FString& InScript);

	/**
	 * Builds a layout item from a user entry, resolving command entries against the generated menu's context.
	 * An entry that cannot run still yields an item, with its action disabled, so it holds its slot.
	 * A Marking Menu entry's label and enabled state come from the first registered trigger whose MenuName is its target.
	 */
	FMarkingMenuItem MakeUserEntryItem(const FMarkingMenuUserEntry& InEntry, const UToolMenu& InGeneratedMenu);
}
