// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/ModelessPaletteTree.h"

#include "Framework/Commands/UICommandInfo.h"
#include "Framework/Commands/UICommandList.h"

namespace UE::ModelessTools
{

TSharedPtr<FUICommandList> BuildCommandList(const TArray<FModelessPaletteEntry>& Entries)
{
	TSharedPtr<FUICommandList> List = MakeShared<FUICommandList>();
	for (const FModelessPaletteEntry& Entry : Entries)
	{
		if (!Entry.Command.IsValid())
		{
			continue;
		}
		List->MapAction(Entry.Command, Entry.ExecuteAction, Entry.CanExecuteAction);
	}
	return List;
}

} // namespace UE::ModelessTools
