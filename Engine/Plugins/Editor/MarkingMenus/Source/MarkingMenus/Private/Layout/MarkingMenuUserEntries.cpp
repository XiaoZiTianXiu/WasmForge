// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Layout/MarkingMenuUserEntries.h"

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Engine/Engine.h"
#include "Framework/Commands/InputBindingManager.h"
#include "Framework/Commands/UIAction.h"
#include "Framework/Commands/UICommandInfo.h"
#include "IMarkingMenusModule.h"
#include "Internationalization/Text.h"
#include "MarkingMenuCustomization.h"
#include "MarkingMenuLayout.h"
#include "MarkingMenuTypes.h"
#include "Modules/ModuleManager.h"
#include "Templates/SharedPointer.h"
#include "Textures/SlateIcon.h"
#include "ToolMenu.h"
#include "ToolMenuContext.h"

namespace UE::MarkingMenus::Private
{

TSharedPtr<FUICommandInfo> FindUserEntryCommand(FName InCommand)
{
	const FString CommandText = InCommand.ToString();
	int32 DotIndex = INDEX_NONE;
	if (!CommandText.FindLastChar(TEXT('.'), DotIndex))
	{
		return nullptr;
	}

	const FName BindingContext(*CommandText.Left(DotIndex));
	const FName CommandName(*CommandText.RightChop(DotIndex + 1));
	return FInputBindingManager::Get().FindCommandInContext(BindingContext, CommandName);
}

TArray<FString> SplitConsoleCommandLines(const FString& InScript)
{
	TArray<FString> Lines;
	InScript.ParseIntoArrayLines(Lines);
	for (FString& Line : Lines)
	{
		Line.TrimStartAndEndInline();
	}
	Lines.RemoveAll([](const FString& InLine)
	{
		return InLine.IsEmpty();
	});
	return Lines;
}

FMarkingMenuItem MakeUserEntryItem(const FMarkingMenuUserEntry& InEntry, const UToolMenu& InGeneratedMenu)
{
	FMarkingMenuItem Item;
	Item.EntryName = InEntry.Name;
	Item.Label = InEntry.Label;

	TSharedPtr<FUICommandInfo> CommandInfo;
	if (InEntry.ActionType == EMarkingMenuUserActionType::Menu)
	{
		Item.bIsSubMenu = true;
		Item.SubMenuName = InEntry.SubMenu;

		// The label falls back to the target's trigger, which is how the user knows the menu.
		FMarkingMenuTrigger TargetTrigger;
		bool bHasTarget = false;
		if (!InEntry.SubMenu.IsNone() && IMarkingMenusModule::IsAvailable())
		{
			for (const FMarkingMenuTrigger& Trigger : IMarkingMenusModule::Get().GetTriggers())
			{
				if (Trigger.MenuName == InEntry.SubMenu)
				{
					TargetTrigger = Trigger;
					bHasTarget = true;
					break;
				}
			}
		}

		if (Item.Label.IsEmpty() && bHasTarget)
		{
			Item.Label = TargetTrigger.DisplayName.IsEmpty() ? FText::FromName(TargetTrigger.Name) : TargetTrigger.DisplayName;
		}
		if (Item.Label.IsEmpty())
		{
			Item.Label = FText::FromName(InEntry.SubMenu);
		}

		// The action stays empty so the item is enabled, as for a ToolMenus submenu. Without a target it must not open.
		if (!bHasTarget)
		{
			Item.Action.CanExecuteAction = FCanExecuteAction::CreateLambda([]()
			{
				return false;
			});
		}
	}
	else if (InEntry.ActionType == EMarkingMenuUserActionType::EditorCommand)
	{
		CommandInfo = FindUserEntryCommand(InEntry.Command);
		if (CommandInfo.IsValid())
		{
			if (const FUIAction* CommandAction = InGeneratedMenu.Context.GetActionForCommand(CommandInfo))
			{
				Item.Action = *CommandAction;
			}

			if (Item.Label.IsEmpty())
			{
				Item.Label = CommandInfo->GetLabel();
			}
		}

		if (Item.Label.IsEmpty())
		{
			Item.Label = FText::FromName(InEntry.Command);
		}
	}
	else
	{
		if (Item.Label.IsEmpty())
		{
			Item.Label = FText::FromString(InEntry.Script);
		}

		if (!InEntry.Script.IsEmpty())
		{
			if (InEntry.ActionType == EMarkingMenuUserActionType::Python)
			{
				// The py command runs the whole script, so multi-line code stays one command.
				const FString ConsoleLine = TEXT("py ") + InEntry.Script;
				Item.Action.ExecuteAction = FExecuteAction::CreateLambda([ConsoleLine]()
				{
					if (GEngine != nullptr)
					{
						GEngine->Exec(nullptr, *ConsoleLine);
					}
				});

				// Evaluated per call because the plugin can load after the menu was built.
				Item.Action.CanExecuteAction = FCanExecuteAction::CreateLambda([]()
				{
					return FModuleManager::Get().IsModuleLoaded("PythonScriptPlugin");
				});
			}
			else
			{
				const TArray<FString> CommandLines = SplitConsoleCommandLines(InEntry.Script);
				Item.Action.ExecuteAction = FExecuteAction::CreateLambda([CommandLines]()
				{
					if (GEngine != nullptr)
					{
						for (const FString& CommandLine : CommandLines)
						{
							GEngine->Exec(nullptr, *CommandLine);
						}
					}
				});
			}
		}
	}

	if (!InEntry.IconStyleSet.IsNone() && !InEntry.IconStyleName.IsNone())
	{
		Item.Icon = FSlateIcon(InEntry.IconStyleSet, InEntry.IconStyleName);
	}
	else if (CommandInfo.IsValid())
	{
		Item.Icon = CommandInfo->GetIcon();
	}

	if (InEntry.ActionType != EMarkingMenuUserActionType::Menu && !Item.Action.ExecuteAction.IsBound())
	{
		Item.Action.ExecuteAction = FExecuteAction::CreateLambda([]() {});
		Item.Action.CanExecuteAction = FCanExecuteAction::CreateLambda([]()
		{
			return false;
		});
	}

	return Item;
}

} // namespace UE::MarkingMenus::Private
