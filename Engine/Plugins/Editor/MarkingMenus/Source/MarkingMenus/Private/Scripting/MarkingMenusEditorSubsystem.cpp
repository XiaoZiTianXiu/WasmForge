// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MarkingMenusEditorSubsystem.h"

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/Set.h"
#include "Containers/UnrealString.h"
#include "Customization/MarkingMenuCustomizationEditing.h"
#include "Customization/MarkingMenuPreview.h"
#include "Customization/MarkingMenuSettingsEdit.h"
#include "Editor.h"
#include "Editor/EditorEngine.h"
#include "Framework/Commands/InputBindingManager.h"
#include "Framework/Commands/UICommandInfo.h"
#include "IMarkingMenuContextProvider.h"
#include "IMarkingMenusModule.h"
#include "Internationalization/Text.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Layout/MarkingMenuUserEntries.h"
#include "Logging/LogMacros.h"
#include "MarkingMenuCustomization.h"
#include "MarkingMenuLayout.h"
#include "MarkingMenuSettings.h"
#include "MarkingMenuTypes.h"
#include "MarkingMenusLog.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/Optional.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "Templates/UniquePtr.h"
#include "Templates/UnrealTemplate.h"
#include "ToolMenu.h"
#include "ToolMenus.h"
#include "ToolsetCore/ToolsetRegistration.h"
#include "UObject/NameTypes.h"
#include "UObject/Stack.h"
#include "UObject/UObjectGlobals.h"

#define LOCTEXT_NAMESPACE "MarkingMenusEditorSubsystem"

namespace UE::MarkingMenus::Scripting::Private
{
	namespace ErrorCode
	{
		inline constexpr const TCHAR* NotFound = TEXT("NotFound");
		inline constexpr const TCHAR* InvalidArgument = TEXT("InvalidArgument");
	}

	/** Lists of valid values in error messages stop here, so a long list can't drown the reason. */
	constexpr int32 MaxListedNames = 40;

	/** ListCommands returns at most this many commands. */
	constexpr int32 MaxListedCommands = 100;

	/** Raises a script error "[InCode:InArgument] InReason", which Python gets as an exception and an agent as the tool's error. */
	void RaiseError(const TCHAR* InCode, const TCHAR* InArgument, const FString& InReason)
	{
		const FString Message = FString::Printf(TEXT("[%s:%s] %s"), InCode, InArgument, *InReason);
		if (FFrame::GetThreadLocalTopStackFrame() != nullptr)
		{
			UKismetSystemLibrary::RaiseScriptError(Message);
		}
		else
		{
			// RaiseScriptError does nothing without a script frame, which is the case for a call from C++.
			UE_LOGF(LogMarkingMenus, Error, "%ls", *Message);
		}
	}

	/** The names separated by commas, the first MaxListedNames only, then "... (N more)". "(none)" when there are none. */
	FString JoinNames(TConstArrayView<FString> InNames)
	{
		if (InNames.IsEmpty())
		{
			return TEXT("(none)");
		}

		const int32 ListedCount = FMath::Min(InNames.Num(), MaxListedNames);
		FString Result = FString::Join(InNames.Left(ListedCount), TEXT(", "));
		if (InNames.Num() > ListedCount)
		{
			Result += FString::Printf(TEXT(", ... (%d more)"), InNames.Num() - ListedCount);
		}
		return Result;
	}

	/** A menu name resolved against the registered triggers. */
	struct FResolvedMenu
	{
		/** The first trigger of the menu, or of the menu the submenu belongs to. */
		FMarkingMenuTrigger RootTrigger;

		/** The full name: RootTrigger.MenuName, or "<root menu>.<entry>[.<entry>...]" for a submenu. */
		FName MenuName;

		/** The submenu entry names from the root menu down. Empty for a root menu. */
		TArray<FName> SubMenuPath;
	};

	/** The provider's description, or its name when it has none or is not registered. */
	FString GetPlaceText(FName InProviderName)
	{
		const TSharedPtr<const IMarkingMenuContextProvider> Provider = IMarkingMenusModule::Get().FindContextProvider(InProviderName);
		const FText Description = Provider.IsValid() ? Provider->GetDescription() : FText::GetEmpty();
		return Description.IsEmpty() ? InProviderName.ToString() : Description.ToString();
	}

	/**
	 * The root is the first trigger whose MenuName is InMenuName; otherwise the trigger with the longest MenuName that
	 * InMenuName extends with ".<entry>...", the rest being the submenu path. Raises NotFound when there is neither.
	 */
	bool ResolveMenu(FName InMenuName, FResolvedMenu& OutMenu)
	{
		const TArray<FMarkingMenuTrigger> Triggers = IMarkingMenusModule::Get().GetTriggers();
		const FMarkingMenuTrigger* Root = Triggers.FindByPredicate([InMenuName](const FMarkingMenuTrigger& InTrigger)
		{
			return InTrigger.MenuName == InMenuName;
		});

		const FString MenuNameText = InMenuName.ToString();
		FString SubMenuPathText;
		if (Root == nullptr && !InMenuName.IsNone())
		{
			int32 RootLength = 0;
			for (const FMarkingMenuTrigger& Trigger : Triggers)
			{
				if (Trigger.MenuName.IsNone())
				{
					continue;
				}

				// FName comparison ignores case, so the prefix test does too.
				const FString TriggerMenuText = Trigger.MenuName.ToString();
				if (TriggerMenuText.Len() > RootLength
					&& MenuNameText.Len() > TriggerMenuText.Len() + 1
					&& MenuNameText.StartsWith(TriggerMenuText + TEXT("."), ESearchCase::IgnoreCase))
				{
					Root = &Trigger;
					RootLength = TriggerMenuText.Len();
				}
			}
			if (Root != nullptr)
			{
				SubMenuPathText = MenuNameText.RightChop(RootLength + 1);
			}
		}

		if (Root == nullptr)
		{
			TArray<FString> MenuNames;
			for (const FMarkingMenuTrigger& Trigger : Triggers)
			{
				if (!Trigger.MenuName.IsNone())
				{
					MenuNames.AddUnique(Trigger.MenuName.ToString());
				}
			}
			RaiseError(ErrorCode::NotFound, TEXT("MenuName"), FString::Printf(TEXT("No marking menu is named '%s'. Use ListMenus to see them. Menus: %s."), *MenuNameText, *JoinNames(MenuNames)));
			return false;
		}

		OutMenu.RootTrigger = *Root;
		OutMenu.MenuName = InMenuName;
		OutMenu.SubMenuPath.Reset();

		// Empty elements are kept, so a doubled dot names a submenu that is never found instead of a different menu. That
		// also makes an empty path parse to one empty element, so a root menu skips the parse.
		if (!SubMenuPathText.IsEmpty())
		{
			TArray<FString> PathElements;
			SubMenuPathText.ParseIntoArray(PathElements, TEXT("."), false);
			for (const FString& Element : PathElements)
			{
				OutMenu.SubMenuPath.Add(FName(*Element));
			}
		}
		return true;
	}

	/**
	 * Generates the menu against its root trigger's preview context, then each submenu down the path. Null, with the reason
	 * in OutUnavailableReason, when the place the menu opens over has nothing to preview against or a submenu is missing.
	 */
	UToolMenu* GenerateResolvedMenu(const FResolvedMenu& InMenu, FString& OutUnavailableReason)
	{
		OutUnavailableReason.Reset();

		UToolMenu* Menu = UE::MarkingMenus::Private::GeneratePreviewMenu(InMenu.RootTrigger);
		if (Menu == nullptr)
		{
			OutUnavailableReason = FString::Printf(TEXT("Nothing to read this menu against right now. It opens over: %s."), *GetPlaceText(InMenu.RootTrigger.ProviderName));
			return nullptr;
		}

		UToolMenus* ToolMenus = UToolMenus::TryGet();
		for (const FName Element : InMenu.SubMenuPath)
		{
			UToolMenu* SubMenu = ToolMenus != nullptr ? ToolMenus->GenerateSubMenu(Menu, Element) : nullptr;
			if (SubMenu == nullptr)
			{
				OutUnavailableReason = FString::Printf(TEXT("'%s' has no submenu named '%s' right now."), *Menu->GetMenuName().ToString(), *Element.ToString());
				return nullptr;
			}
			Menu = SubMenu;
		}
		return Menu;
	}

	/**
	 * Logs a warning when InMenu is a submenu that can't be generated right now. The change stays, since the submenu may
	 * exist only in another mode, but a mistyped name would otherwise store a change nothing uses without a word.
	 */
	void WarnIfSubMenuUnavailable(const FResolvedMenu& InMenu)
	{
		if (InMenu.SubMenuPath.IsEmpty())
		{
			return;
		}

		FString UnavailableReason;
		if (GenerateResolvedMenu(InMenu, UnavailableReason) == nullptr)
		{
			UE_LOGF(LogMarkingMenus, Warning, "Marking menu '%ls' can't be read right now: %ls Its changes apply only when that submenu exists, so if the name is mistyped nothing uses them.", *InMenu.MenuName.ToString(), *UnavailableReason);
		}
	}

	FMarkingMenuScriptingItemInfo MakeItemInfo(const UE::MarkingMenus::Private::FMarkingMenuPreviewItem& InPreviewItem, EMarkingMenuSlot InSlot, FName InMenuName)
	{
		using UE::MarkingMenus::Private::EMarkingMenuPreviewSource;

		const FMarkingMenuItem& Item = InPreviewItem.Item;
		FMarkingMenuScriptingItemInfo Info;
		Info.EntryName = Item.EntryName;
		Info.Label = Item.Label;
		Info.Slot = InSlot;
		Info.bEnabled = Item.IsEnabled();

		switch (InPreviewItem.Source)
		{
		case EMarkingMenuPreviewSource::Registered:
			Info.Source = EMarkingMenuScriptingItemSource::Registered;
			break;
		case EMarkingMenuPreviewSource::Moved:
			Info.Source = EMarkingMenuScriptingItemSource::Moved;
			break;
		case EMarkingMenuPreviewSource::User:
			Info.Source = EMarkingMenuScriptingItemSource::User;
			break;
		}

		// A Marking Menu entry carries its target. A ToolMenus submenu is generated by entry name under its menu, while a
		// Marking Menu entry with no target opens nothing, so only registered submenus get a joined name.
		if (!Item.SubMenuName.IsNone())
		{
			Info.SubMenuName = Item.SubMenuName;
		}
		else if (Item.bIsSubMenu && InPreviewItem.Source != EMarkingMenuPreviewSource::User)
		{
			Info.SubMenuName = UToolMenus::JoinMenuPaths(InMenuName, Item.EntryName);
		}
		return Info;
	}

	/** The trigger's info, its key as the user's settings override it. Never raises. */
	FMarkingMenuScriptingTriggerInfo MakeTriggerInfo(const FMarkingMenuTrigger& InTrigger, const UMarkingMenuUserSettings* InSettings)
	{
		namespace Editing = UE::MarkingMenus::Private::Editing;

		const FMarkingMenuTriggerOverride* Override = InSettings != nullptr ? InSettings->FindTriggerOverride(InTrigger.Name) : nullptr;
		const Editing::FMarkingMenuTriggerInput Input = Editing::GetEffectiveTriggerInput(InTrigger, Override);

		FMarkingMenuScriptingTriggerInfo Info;
		Info.Name = InTrigger.Name;
		Info.DisplayName = InTrigger.DisplayName.IsEmpty() ? FText::FromName(InTrigger.Name) : InTrigger.DisplayName;
		Info.Place = InTrigger.ProviderName;
		Info.Chord = Input.Chord;
		Info.MouseButton = Input.MouseButton;
		Info.bKeyIsOverride = Input.bIsOverride;
		Info.bEnabled = Override == nullptr || Override->bEnabled;
		Info.KeyText = Editing::GetTriggerInputText(Input);
		return Info;
	}

	/** The menu's info. Its layout comes from the menu generated now; without one, LayoutUnavailableReason says why. Never raises. */
	FMarkingMenuScriptingMenuInfo MakeMenuInfo(const FResolvedMenu& InMenu)
	{
		FMarkingMenuScriptingMenuInfo Info;
		Info.MenuName = InMenu.MenuName;
		Info.Place = InMenu.RootTrigger.ProviderName;

		const UMarkingMenuUserSettings* Settings = GetDefault<UMarkingMenuUserSettings>();
		if (InMenu.SubMenuPath.IsEmpty())
		{
			// The key fields describe the first trigger, the one the menu was resolved to.
			const FMarkingMenuScriptingTriggerInfo FirstTrigger = MakeTriggerInfo(InMenu.RootTrigger, Settings);
			Info.DisplayName = FirstTrigger.DisplayName;
			Info.Chord = FirstTrigger.Chord;
			Info.MouseButton = FirstTrigger.MouseButton;
			Info.bKeyIsOverride = FirstTrigger.bKeyIsOverride;
			Info.KeyText = FirstTrigger.KeyText;
			Info.bEnabled = FirstTrigger.bEnabled;

			for (const FMarkingMenuTrigger& Trigger : IMarkingMenusModule::Get().GetTriggers())
			{
				if (Trigger.MenuName == InMenu.MenuName)
				{
					Info.Triggers.Add(MakeTriggerInfo(Trigger, Settings));
				}
			}
		}
		else
		{
			Info.DisplayName = FText::FromName(InMenu.SubMenuPath.Last());
		}

		const FMarkingMenuCustomization* Customization = Settings != nullptr ? Settings->FindMenuCustomization(InMenu.MenuName) : nullptr;
		Info.bIsCustom = Settings != nullptr && Settings->FindCustomMenu(InMenu.MenuName) != nullptr;
		if (Customization != nullptr)
		{
			Info.UserEntries = Customization->UserEntries;
		}

		const UToolMenu* Menu = GenerateResolvedMenu(InMenu, Info.LayoutUnavailableReason);
		if (Menu == nullptr)
		{
			return Info;
		}

		const UE::MarkingMenus::Private::FMarkingMenuPreview Preview = UE::MarkingMenus::Private::BuildMarkingMenuPreview(*Menu, Customization, Info.bIsCustom);
		for (int32 SlotIndex = 0; SlotIndex < MarkingMenuRadialSlotCount; ++SlotIndex)
		{
			if (Preview.Slots[SlotIndex].IsSet())
			{
				Info.Items.Add(MakeItemInfo(Preview.Slots[SlotIndex].GetValue(), static_cast<EMarkingMenuSlot>(SlotIndex), InMenu.MenuName));
			}
		}
		for (const UE::MarkingMenus::Private::FMarkingMenuPreviewItem& OverflowItem : Preview.Overflow)
		{
			Info.Items.Add(MakeItemInfo(OverflowItem, EMarkingMenuSlot::Overflow, InMenu.MenuName));
		}
		for (const UE::MarkingMenus::Private::FMarkingMenuPreviewEntry& HiddenEntry : Preview.HiddenEntries)
		{
			FMarkingMenuScriptingEntryInfo& HiddenInfo = Info.HiddenEntries.AddDefaulted_GetRef();
			HiddenInfo.EntryName = HiddenEntry.EntryName;
			HiddenInfo.Label = HiddenEntry.Label;
		}
		return Info;
	}

	/**
	 * Runs InEdit through the edit path the panel shares, then tells an open panel to redraw when the settings changed. An
	 * edit that changes nothing records no undo step and broadcasts nothing.
	 * @return True when the settings changed.
	 */
	bool EditAndNotify(const FText& InTransactionName, TFunctionRef<void(UMarkingMenuUserSettings&)> InEdit)
	{
		if (!UE::MarkingMenus::Private::EditUserSettings(InTransactionName, InEdit))
		{
			return false;
		}
		UE::MarkingMenus::Private::OnUserSettingsChanged().Broadcast();
		return true;
	}

	/** Appends the options matching InSearchText to OutList, skipping InExcluded, counting every match and keeping MaxListedCommands. */
	void AddCommandMatches(const TArray<UE::MarkingMenus::Private::Editing::FMarkingMenuCommandOption>& InOptions, const TSet<FName>& InExcluded, bool bInSuggested, const FString& InSearchText, FMarkingMenuScriptingCommandList& OutList)
	{
		for (const UE::MarkingMenus::Private::Editing::FMarkingMenuCommandOption& Option : InOptions)
		{
			if (InExcluded.Contains(Option.Value))
			{
				continue;
			}

			// A user entry finds its command the same way, so a command it can't find (a dot in the command's own name)
			// is left out rather than offered and then refused.
			const TSharedPtr<FUICommandInfo> Command = UE::MarkingMenus::Private::FindUserEntryCommand(Option.Value);
			if (!Command.IsValid())
			{
				continue;
			}

			const FText& Label = Command->GetLabel();
			if (!InSearchText.IsEmpty()
				&& !Option.Value.ToString().Contains(InSearchText, ESearchCase::IgnoreCase)
				&& !Label.ToString().Contains(InSearchText, ESearchCase::IgnoreCase))
			{
				continue;
			}

			++OutList.TotalMatches;
			if (OutList.Commands.Num() >= MaxListedCommands)
			{
				continue;
			}

			FMarkingMenuScriptingCommandInfo& Info = OutList.Commands.AddDefaulted_GetRef();
			Info.Command = Option.Value;
			Info.Label = Label;
			const TSharedPtr<FBindingContext> Context = FInputBindingManager::Get().GetContextByName(Command->GetBindingContext());
			Info.Context = Context.IsValid() ? Context->GetContextDesc() : FText::FromName(Command->GetBindingContext());
			Info.bSuggested = bInSuggested;
		}
	}

	/** Resolves a menu that has a key of its own, which a submenu has not. Raises NotFound otherwise. */
	bool ResolveKeyMenu(FName InMenuName, FResolvedMenu& OutMenu)
	{
		if (!ResolveMenu(InMenuName, OutMenu))
		{
			return false;
		}

		if (!OutMenu.SubMenuPath.IsEmpty())
		{
			RaiseError(ErrorCode::NotFound, TEXT("MenuName"), FString::Printf(TEXT("'%s' is a submenu and has no key. Use ListMenus to see the menus that have one."), *InMenuName.ToString()));
			return false;
		}
		return true;
	}

	/**
	 * The triggers an edit changes: every trigger of the menu for a None InTriggerName, otherwise just that one. Raises
	 * NotFound, listing the menu's trigger names, when the name is not one of them.
	 */
	bool ResolveTriggerNames(const FResolvedMenu& InMenu, FName InTriggerName, TArray<FName>& OutTriggerNames)
	{
		OutTriggerNames.Reset();

		TArray<FName> MenuTriggerNames;
		for (const FMarkingMenuTrigger& Trigger : IMarkingMenusModule::Get().GetTriggers())
		{
			if (Trigger.MenuName == InMenu.RootTrigger.MenuName)
			{
				MenuTriggerNames.Add(Trigger.Name);
			}
		}

		if (InTriggerName.IsNone())
		{
			OutTriggerNames = MoveTemp(MenuTriggerNames);
			return true;
		}

		if (!MenuTriggerNames.Contains(InTriggerName))
		{
			TArray<FString> NameTexts;
			for (const FName TriggerName : MenuTriggerNames)
			{
				NameTexts.Add(TriggerName.ToString());
			}
			RaiseError(ErrorCode::NotFound, TEXT("TriggerName"), FString::Printf(TEXT("'%s' is not a trigger of '%s'. Use GetMenu to see them. Triggers: %s."), *InTriggerName.ToString(), *InMenu.MenuName.ToString(), *JoinNames(NameTexts)));
			return false;
		}

		OutTriggerNames.Add(InTriggerName);
		return true;
	}

	/**
	 * Checks what the panel's key editor accepts: a keyboard key that is not a modifier on its own for the chord, and no
	 * mouse button or a primary one. Raises InvalidArgument otherwise.
	 */
	bool ValidateKeyInput(const FInputChord& InChord, const FKey& InMouseButton)
	{
		// The registry matches only valid chords, so a modifier on its own would store a key that never opens the menu.
		if (!InChord.IsValidChord() || InChord.Key.IsMouseButton())
		{
			RaiseError(ErrorCode::InvalidArgument, TEXT("Chord"), FString::Printf(TEXT("Chord.Key must be a keyboard key such as K, not a mouse button or a modifier key on its own: '%s'."), *InChord.Key.ToString()));
			return false;
		}

		if (InMouseButton.IsValid() && InMouseButton != EKeys::LeftMouseButton && InMouseButton != EKeys::RightMouseButton && InMouseButton != EKeys::MiddleMouseButton)
		{
			RaiseError(ErrorCode::InvalidArgument, TEXT("MouseButton"), FString::Printf(TEXT("'%s' is not a button a menu opens with. Use None (key only), LeftMouseButton, RightMouseButton or MiddleMouseButton."), *InMouseButton.ToString()));
			return false;
		}
		return true;
	}

	/** The user entry InMenuName has under InEntryName, or null. The pointer is only valid until the settings change. */
	const FMarkingMenuUserEntry* FindStoredUserEntry(FName InMenuName, FName InEntryName)
	{
		const UMarkingMenuUserSettings* Settings = GetDefault<UMarkingMenuUserSettings>();
		const FMarkingMenuCustomization* Customization = Settings != nullptr ? Settings->FindMenuCustomization(InMenuName) : nullptr;
		return Customization != nullptr ? Customization->UserEntries.FindByPredicate([InEntryName](const FMarkingMenuUserEntry& InUserEntry)
		{
			return InUserEntry.Name == InEntryName;
		}) : nullptr;
	}

	/** The names of the user entries InMenuName has. */
	TArray<FString> GetStoredUserEntryNames(FName InMenuName)
	{
		TArray<FString> Names;
		const UMarkingMenuUserSettings* Settings = GetDefault<UMarkingMenuUserSettings>();
		const FMarkingMenuCustomization* Customization = Settings != nullptr ? Settings->FindMenuCustomization(InMenuName) : nullptr;
		if (Customization != nullptr)
		{
			for (const FMarkingMenuUserEntry& UserEntry : Customization->UserEntries)
			{
				Names.Add(UserEntry.Name.ToString());
			}
		}
		return Names;
	}

	/**
	 * A name that is a user entry of the menu is that entry (OutUserEntry, valid until the settings change); any other name
	 * must be a built-in entry of the menu as it opens now, a hidden one included. Raises InvalidArgument for None, and
	 * NotFound when it is neither, or when the menu can't be read to check.
	 */
	bool ResolveEntry(const FResolvedMenu& InMenu, FName InEntryName, const FMarkingMenuUserEntry*& OutUserEntry)
	{
		OutUserEntry = nullptr;

		// Changes are stored by entry name and the layout skips them for unnamed entries, so an edit would do nothing.
		if (InEntryName.IsNone())
		{
			RaiseError(ErrorCode::InvalidArgument, TEXT("EntryName"), TEXT("Entries without a name, such as the cameras in the Cameras menu, can't be moved, hidden or reset."));
			return false;
		}

		OutUserEntry = FindStoredUserEntry(InMenu.MenuName, InEntryName);
		if (OutUserEntry != nullptr)
		{
			return true;
		}

		FString UnavailableReason;
		const UToolMenu* Menu = GenerateResolvedMenu(InMenu, UnavailableReason);
		if (Menu == nullptr)
		{
			RaiseError(ErrorCode::NotFound, TEXT("EntryName"), FString::Printf(TEXT("'%s' is not a user entry, and the built-in entries can't be read right now. %s"), *InEntryName.ToString(), *UnavailableReason));
			return false;
		}

		const UMarkingMenuUserSettings* Settings = GetDefault<UMarkingMenuUserSettings>();
		const FMarkingMenuCustomization* Customization = Settings != nullptr ? Settings->FindMenuCustomization(InMenu.MenuName) : nullptr;
		const bool bIsCustomMenu = Settings != nullptr && Settings->FindCustomMenu(InMenu.MenuName) != nullptr;
		const UE::MarkingMenus::Private::FMarkingMenuPreview Preview = UE::MarkingMenus::Private::BuildMarkingMenuPreview(*Menu, Customization, bIsCustomMenu);

		const auto HasName = [InEntryName](const UE::MarkingMenus::Private::FMarkingMenuPreviewEntry& InEntry)
		{
			return InEntry.EntryName == InEntryName;
		};
		if (Preview.RegisteredEntries.ContainsByPredicate(HasName) || Preview.HiddenEntries.ContainsByPredicate(HasName))
		{
			return true;
		}

		// Unnamed entries can't be passed as EntryName, so they are not offered.
		TArray<FString> EntryNames;
		for (const TOptional<UE::MarkingMenus::Private::FMarkingMenuPreviewItem>& SlotItem : Preview.Slots)
		{
			if (SlotItem.IsSet() && !SlotItem.GetValue().Item.EntryName.IsNone())
			{
				EntryNames.AddUnique(SlotItem.GetValue().Item.EntryName.ToString());
			}
		}
		for (const UE::MarkingMenus::Private::FMarkingMenuPreviewItem& OverflowItem : Preview.Overflow)
		{
			if (!OverflowItem.Item.EntryName.IsNone())
			{
				EntryNames.AddUnique(OverflowItem.Item.EntryName.ToString());
			}
		}
		for (const UE::MarkingMenus::Private::FMarkingMenuPreviewEntry& HiddenEntry : Preview.HiddenEntries)
		{
			EntryNames.AddUnique(HiddenEntry.EntryName.ToString());
		}
		for (const FString& UserEntryName : GetStoredUserEntryNames(InMenu.MenuName))
		{
			EntryNames.AddUnique(UserEntryName);
		}
		RaiseError(ErrorCode::NotFound, TEXT("EntryName"), FString::Printf(TEXT("'%s' has no entry named '%s'. Use GetMenu to see them. Entries: %s."), *InMenu.MenuName.ToString(), *InEntryName.ToString(), *JoinNames(EntryNames)));
		return false;
	}

	/** Checks the fields the entry's ActionType runs, so an entry that could never run is refused. Raises with Argument Entry. */
	bool ValidateUserEntry(FName InMenuName, const FMarkingMenuUserEntry& InEntry)
	{
		switch (InEntry.ActionType)
		{
		case EMarkingMenuUserActionType::EditorCommand:
			if (!UE::MarkingMenus::Private::FindUserEntryCommand(InEntry.Command).IsValid())
			{
				RaiseError(ErrorCode::NotFound, TEXT("Entry"), FString::Printf(TEXT("No command is named '%s'. Use ListCommands to see them."), *InEntry.Command.ToString()));
				return false;
			}
			break;

		case EMarkingMenuUserActionType::Python:
		case EMarkingMenuUserActionType::ConsoleCommand:
			if (InEntry.Script.TrimStartAndEnd().IsEmpty())
			{
				RaiseError(ErrorCode::InvalidArgument, TEXT("Entry"), TEXT("A Python or console entry needs a Script that is not blank."));
				return false;
			}
			break;

		case EMarkingMenuUserActionType::Menu:
		{
			if (InEntry.Slot == EMarkingMenuSlot::Overflow)
			{
				RaiseError(ErrorCode::InvalidArgument, TEXT("Entry"), TEXT("A Marking Menu entry takes a radial slot (N, NE, E, SE, S, SW, W or NW), not Overflow."));
				return false;
			}
			if (InEntry.SubMenu.IsNone())
			{
				RaiseError(ErrorCode::InvalidArgument, TEXT("Entry"), TEXT("A Marking Menu entry needs SubMenu, the menu it opens."));
				return false;
			}
			if (InEntry.SubMenu == InMenuName)
			{
				RaiseError(ErrorCode::InvalidArgument, TEXT("Entry"), TEXT("A Marking Menu entry can't open the menu it is in."));
				return false;
			}

			const TArray<FMarkingMenuTrigger> Triggers = IMarkingMenusModule::Get().GetTriggers();
			if (!Triggers.ContainsByPredicate([&InEntry](const FMarkingMenuTrigger& InTrigger)
			{
				return InTrigger.MenuName == InEntry.SubMenu;
			}))
			{
				TArray<FString> MenuNames;
				for (const FMarkingMenuTrigger& Trigger : Triggers)
				{
					if (!Trigger.MenuName.IsNone())
					{
						MenuNames.AddUnique(Trigger.MenuName.ToString());
					}
				}
				RaiseError(ErrorCode::NotFound, TEXT("Entry"), FString::Printf(TEXT("No marking menu is named '%s'. Use ListMenus to see them. Menus: %s."), *InEntry.SubMenu.ToString(), *JoinNames(MenuNames)));
				return false;
			}
			break;
		}
		}
		return true;
	}

	/** Resolves a custom menu. Raises NotFound when the name is no menu, and InvalidArgument when it is a built-in menu or a submenu. */
	bool ResolveCustomMenu(FName InMenuName, FResolvedMenu& OutMenu)
	{
		if (!ResolveMenu(InMenuName, OutMenu))
		{
			return false;
		}

		const UMarkingMenuUserSettings* Settings = GetDefault<UMarkingMenuUserSettings>();
		if (Settings == nullptr || Settings->FindCustomMenu(OutMenu.MenuName) == nullptr)
		{
			RaiseError(ErrorCode::InvalidArgument, TEXT("MenuName"), FString::Printf(TEXT("'%s' is not a custom menu. Custom menus have bIsCustom set in ListMenus."), *InMenuName.ToString()));
			return false;
		}
		return true;
	}

	/** Checks the place is one a menu can open over. Raises NotFound otherwise. */
	bool ValidatePlace(FName InPlace)
	{
		const TArray<FName> ProviderNames = IMarkingMenusModule::Get().GetContextProviderNames();
		if (ProviderNames.Contains(InPlace))
		{
			return true;
		}

		TArray<FString> PlaceNames;
		for (const FName ProviderName : ProviderNames)
		{
			PlaceNames.Add(ProviderName.ToString());
		}
		RaiseError(ErrorCode::NotFound, TEXT("Place"), FString::Printf(TEXT("No place is named '%s'. Use ListPlaces to see them. Places: %s."), *InPlace.ToString(), *JoinNames(PlaceNames)));
		return false;
	}
}

void UMarkingMenusEditorSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	ToolsetRegistration = MakeUnique<UE::Toolset::FToolsetRegistration>(StaticClass());
}

void UMarkingMenusEditorSubsystem::Deinitialize()
{
	ToolsetRegistration.Reset();
	Super::Deinitialize();
}

UObject* UMarkingMenusEditorSubsystem::ResolveToolDispatchTarget() const
{
	return GEditor ? GEditor->GetEditorSubsystem<UMarkingMenusEditorSubsystem>() : nullptr;
}

TArray<FMarkingMenuScriptingMenuInfo> UMarkingMenusEditorSubsystem::ListMenus() const
{
	using namespace UE::MarkingMenus::Scripting::Private;

	TArray<FMarkingMenuScriptingMenuInfo> Result;
	TSet<FName> ListedMenuNames;
	for (const FMarkingMenuTrigger& Trigger : IMarkingMenusModule::Get().GetTriggers())
	{
		bool bIsAlreadyListed = false;
		ListedMenuNames.Add(Trigger.MenuName, &bIsAlreadyListed);
		if (bIsAlreadyListed)
		{
			continue;
		}

		FResolvedMenu Menu;
		Menu.RootTrigger = Trigger;
		Menu.MenuName = Trigger.MenuName;
		Result.Add(MakeMenuInfo(Menu));
	}
	return Result;
}

FMarkingMenuScriptingMenuInfo UMarkingMenusEditorSubsystem::GetMenu(FName MenuName) const
{
	using namespace UE::MarkingMenus::Scripting::Private;

	FResolvedMenu Menu;
	if (!ResolveMenu(MenuName, Menu))
	{
		return FMarkingMenuScriptingMenuInfo();
	}
	return MakeMenuInfo(Menu);
}

TArray<FMarkingMenuScriptingPlaceInfo> UMarkingMenusEditorSubsystem::ListPlaces() const
{
	IMarkingMenusModule& Module = IMarkingMenusModule::Get();

	TArray<FMarkingMenuScriptingPlaceInfo> Result;
	for (const FName ProviderName : Module.GetContextProviderNames())
	{
		FMarkingMenuScriptingPlaceInfo& Place = Result.AddDefaulted_GetRef();
		Place.Name = ProviderName;
		const TSharedPtr<const IMarkingMenuContextProvider> Provider = Module.FindContextProvider(ProviderName);
		if (Provider.IsValid())
		{
			Place.Description = Provider->GetDescription();
		}
	}
	return Result;
}

FMarkingMenuScriptingCommandList UMarkingMenusEditorSubsystem::ListCommands(FName MenuName, const FString& SearchText) const
{
	using namespace UE::MarkingMenus::Scripting::Private;
	namespace Editing = UE::MarkingMenus::Private::Editing;

	TArray<Editing::FMarkingMenuCommandOption> SuggestedOptions;
	if (!MenuName.IsNone())
	{
		FResolvedMenu Menu;
		if (!ResolveMenu(MenuName, Menu))
		{
			return FMarkingMenuScriptingCommandList();
		}

		const TArray<FName> SuggestedContexts = IMarkingMenusModule::Get().GetSuggestedCommandContexts(Menu.RootTrigger.MenuName);
		if (!SuggestedContexts.IsEmpty())
		{
			SuggestedOptions = Editing::GetCommandOptions(SuggestedContexts);
		}
	}

	TSet<FName> SuggestedValues;
	for (const Editing::FMarkingMenuCommandOption& Option : SuggestedOptions)
	{
		SuggestedValues.Add(Option.Value);
	}

	FMarkingMenuScriptingCommandList Result;
	AddCommandMatches(SuggestedOptions, TSet<FName>(), true, SearchText, Result);
	AddCommandMatches(Editing::GetCommandOptions(), SuggestedValues, false, SearchText, Result);
	return Result;
}

FMarkingMenuScriptingMenuInfo UMarkingMenusEditorSubsystem::SetMenuKey(FName MenuName, const FInputChord& Chord, const FKey& MouseButton, FName TriggerName)
{
	using namespace UE::MarkingMenus::Scripting::Private;
	namespace Editing = UE::MarkingMenus::Private::Editing;

	FResolvedMenu Menu;
	TArray<FName> TriggerNames;
	if (!ResolveKeyMenu(MenuName, Menu) || !ResolveTriggerNames(Menu, TriggerName, TriggerNames) || !ValidateKeyInput(Chord, MouseButton))
	{
		return FMarkingMenuScriptingMenuInfo();
	}

	EditAndNotify(LOCTEXT("SetMenuKeyStep", "Set Marking Menu Key"), [&TriggerNames, &Chord, &MouseButton](UMarkingMenuUserSettings& InSettings)
	{
		for (const FName Name : TriggerNames)
		{
			Editing::SetTriggerInput(InSettings, Name, Chord, MouseButton);
		}
	});
	return MakeMenuInfo(Menu);
}

FMarkingMenuScriptingMenuInfo UMarkingMenusEditorSubsystem::ResetMenuKey(FName MenuName, FName TriggerName)
{
	using namespace UE::MarkingMenus::Scripting::Private;
	namespace Editing = UE::MarkingMenus::Private::Editing;

	FResolvedMenu Menu;
	TArray<FName> TriggerNames;
	if (!ResolveKeyMenu(MenuName, Menu) || !ResolveTriggerNames(Menu, TriggerName, TriggerNames))
	{
		return FMarkingMenuScriptingMenuInfo();
	}

	EditAndNotify(LOCTEXT("ResetMenuKeyStep", "Reset Marking Menu Input"), [&TriggerNames](UMarkingMenuUserSettings& InSettings)
	{
		for (const FName Name : TriggerNames)
		{
			Editing::ResetTriggerInput(InSettings, Name);
		}
	});
	return MakeMenuInfo(Menu);
}

FMarkingMenuScriptingMenuInfo UMarkingMenusEditorSubsystem::SetMenuEnabled(FName MenuName, bool bEnabled, FName TriggerName)
{
	using namespace UE::MarkingMenus::Scripting::Private;
	namespace Editing = UE::MarkingMenus::Private::Editing;

	FResolvedMenu Menu;
	TArray<FName> TriggerNames;
	if (!ResolveKeyMenu(MenuName, Menu) || !ResolveTriggerNames(Menu, TriggerName, TriggerNames))
	{
		return FMarkingMenuScriptingMenuInfo();
	}

	EditAndNotify(LOCTEXT("SetMenuEnabledStep", "Enable or Disable Marking Menu"), [&TriggerNames, bEnabled](UMarkingMenuUserSettings& InSettings)
	{
		for (const FName Name : TriggerNames)
		{
			Editing::SetTriggerEnabled(InSettings, Name, bEnabled);
		}
	});
	return MakeMenuInfo(Menu);
}

FMarkingMenuScriptingMenuInfo UMarkingMenusEditorSubsystem::ResetMenuLayout(FName MenuName)
{
	using namespace UE::MarkingMenus::Scripting::Private;
	namespace Editing = UE::MarkingMenus::Private::Editing;

	FResolvedMenu Menu;
	if (!ResolveMenu(MenuName, Menu))
	{
		return FMarkingMenuScriptingMenuInfo();
	}

	EditAndNotify(LOCTEXT("ResetMenuLayoutStep", "Reset Marking Menu"), [MenuName](UMarkingMenuUserSettings& InSettings)
	{
		Editing::ResetMenu(InSettings, MenuName);
	});
	return MakeMenuInfo(Menu);
}

FMarkingMenuScriptingMenuInfo UMarkingMenusEditorSubsystem::MoveEntry(FName MenuName, FName EntryName, EMarkingMenuSlot Slot)
{
	using namespace UE::MarkingMenus::Scripting::Private;
	namespace Editing = UE::MarkingMenus::Private::Editing;

	FResolvedMenu Menu;
	const FMarkingMenuUserEntry* UserEntry = nullptr;
	if (!ResolveMenu(MenuName, Menu) || !ResolveEntry(Menu, EntryName, UserEntry))
	{
		return FMarkingMenuScriptingMenuInfo();
	}

	const bool bIsUserEntry = UserEntry != nullptr;
	if (UserEntry != nullptr && UserEntry->ActionType == EMarkingMenuUserActionType::Menu && Slot == EMarkingMenuSlot::Overflow)
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("Slot"), FString::Printf(TEXT("'%s' is a Marking Menu entry, which takes a radial slot (N, NE, E, SE, S, SW, W or NW), not Overflow."), *EntryName.ToString()));
		return FMarkingMenuScriptingMenuInfo();
	}

	EditAndNotify(LOCTEXT("MoveEntryStep", "Move Marking Menu Entry"), [MenuName, EntryName, Slot, bIsUserEntry](UMarkingMenuUserSettings& InSettings)
	{
		if (bIsUserEntry)
		{
			Editing::PlaceUserEntry(InSettings, MenuName, EntryName, Slot);
		}
		else
		{
			Editing::PlaceEntry(InSettings, MenuName, EntryName, Slot);
		}
	});
	WarnIfSubMenuUnavailable(Menu);
	return MakeMenuInfo(Menu);
}

FMarkingMenuScriptingMenuInfo UMarkingMenusEditorSubsystem::HideEntry(FName MenuName, FName EntryName)
{
	using namespace UE::MarkingMenus::Scripting::Private;
	namespace Editing = UE::MarkingMenus::Private::Editing;

	FResolvedMenu Menu;
	const FMarkingMenuUserEntry* UserEntry = nullptr;
	if (!ResolveMenu(MenuName, Menu) || !ResolveEntry(Menu, EntryName, UserEntry))
	{
		return FMarkingMenuScriptingMenuInfo();
	}

	if (UserEntry != nullptr)
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("EntryName"), FString::Printf(TEXT("'%s' is a user entry; use RemoveUserEntry."), *EntryName.ToString()));
		return FMarkingMenuScriptingMenuInfo();
	}

	EditAndNotify(LOCTEXT("HideEntryStep", "Clear Marking Menu Slot"), [MenuName, EntryName](UMarkingMenuUserSettings& InSettings)
	{
		Editing::HideEntry(InSettings, MenuName, EntryName);
	});
	return MakeMenuInfo(Menu);
}

FMarkingMenuScriptingMenuInfo UMarkingMenusEditorSubsystem::ResetEntry(FName MenuName, FName EntryName)
{
	using namespace UE::MarkingMenus::Scripting::Private;
	namespace Editing = UE::MarkingMenus::Private::Editing;

	FResolvedMenu Menu;
	const FMarkingMenuUserEntry* UserEntry = nullptr;
	if (!ResolveMenu(MenuName, Menu) || !ResolveEntry(Menu, EntryName, UserEntry))
	{
		return FMarkingMenuScriptingMenuInfo();
	}

	if (UserEntry != nullptr)
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("EntryName"), FString::Printf(TEXT("'%s' is a user entry; use RemoveUserEntry."), *EntryName.ToString()));
		return FMarkingMenuScriptingMenuInfo();
	}

	EditAndNotify(LOCTEXT("ResetEntryStep", "Reset Marking Menu Entry"), [MenuName, EntryName](UMarkingMenuUserSettings& InSettings)
	{
		Editing::ResetEntry(InSettings, MenuName, EntryName);
	});
	return MakeMenuInfo(Menu);
}

FMarkingMenuUserEntry UMarkingMenusEditorSubsystem::AddUserEntry(FName MenuName, const FMarkingMenuUserEntry& Entry)
{
	using namespace UE::MarkingMenus::Scripting::Private;
	namespace Editing = UE::MarkingMenus::Private::Editing;

	FResolvedMenu Menu;
	if (!ResolveMenu(MenuName, Menu) || !ValidateUserEntry(MenuName, Entry))
	{
		return FMarkingMenuUserEntry();
	}

	// The edit runs exactly once, so the name it stores is the one read back.
	FName NewName;
	EditAndNotify(LOCTEXT("AddUserEntryStep", "Add Marking Menu Entry"), [MenuName, &Entry, &NewName](UMarkingMenuUserSettings& InSettings)
	{
		NewName = Editing::AddUserEntry(InSettings, MenuName, Entry);
	});
	WarnIfSubMenuUnavailable(Menu);

	const FMarkingMenuUserEntry* Stored = FindStoredUserEntry(MenuName, NewName);
	return Stored != nullptr ? *Stored : FMarkingMenuUserEntry();
}

FMarkingMenuScriptingMenuInfo UMarkingMenusEditorSubsystem::UpdateUserEntry(FName MenuName, const FMarkingMenuUserEntry& Entry)
{
	using namespace UE::MarkingMenus::Scripting::Private;
	namespace Editing = UE::MarkingMenus::Private::Editing;

	FResolvedMenu Menu;
	if (!ResolveMenu(MenuName, Menu))
	{
		return FMarkingMenuScriptingMenuInfo();
	}

	if (FindStoredUserEntry(MenuName, Entry.Name) == nullptr)
	{
		RaiseError(ErrorCode::NotFound, TEXT("Entry"), FString::Printf(TEXT("'%s' has no user entry named '%s'. Use GetMenu to see them. User entries: %s."), *MenuName.ToString(), *Entry.Name.ToString(), *JoinNames(GetStoredUserEntryNames(MenuName))));
		return FMarkingMenuScriptingMenuInfo();
	}
	if (!ValidateUserEntry(MenuName, Entry))
	{
		return FMarkingMenuScriptingMenuInfo();
	}

	EditAndNotify(LOCTEXT("UpdateUserEntryStep", "Edit Marking Menu Entry"), [MenuName, &Entry](UMarkingMenuUserSettings& InSettings)
	{
		Editing::UpdateUserEntry(InSettings, MenuName, Entry);
	});
	WarnIfSubMenuUnavailable(Menu);
	return MakeMenuInfo(Menu);
}

FMarkingMenuScriptingMenuInfo UMarkingMenusEditorSubsystem::RemoveUserEntry(FName MenuName, FName EntryName)
{
	using namespace UE::MarkingMenus::Scripting::Private;
	namespace Editing = UE::MarkingMenus::Private::Editing;

	FResolvedMenu Menu;
	if (!ResolveMenu(MenuName, Menu))
	{
		return FMarkingMenuScriptingMenuInfo();
	}

	if (FindStoredUserEntry(MenuName, EntryName) == nullptr)
	{
		RaiseError(ErrorCode::NotFound, TEXT("EntryName"), FString::Printf(TEXT("'%s' has no user entry named '%s'. Use GetMenu to see them. User entries: %s."), *MenuName.ToString(), *EntryName.ToString(), *JoinNames(GetStoredUserEntryNames(MenuName))));
		return FMarkingMenuScriptingMenuInfo();
	}

	EditAndNotify(LOCTEXT("RemoveUserEntryStep", "Delete Marking Menu Entry"), [MenuName, EntryName](UMarkingMenuUserSettings& InSettings)
	{
		Editing::RemoveUserEntry(InSettings, MenuName, EntryName);
	});
	return MakeMenuInfo(Menu);
}

FMarkingMenuScriptingMenuInfo UMarkingMenusEditorSubsystem::CreateCustomMenu(const FText& DisplayName, FName Place)
{
	using namespace UE::MarkingMenus::Scripting::Private;
	namespace Editing = UE::MarkingMenus::Private::Editing;

	const FName ProviderName = Place.IsNone() ? Editing::GetDefaultCustomMenuProvider(IMarkingMenusModule::Get().GetContextProviderNames()) : Place;
	if (!Place.IsNone() && !ValidatePlace(Place))
	{
		return FMarkingMenuScriptingMenuInfo();
	}

	// Adding and naming are one edit, so the menu comes and goes with a single undo.
	FName NewMenuName;
	EditAndNotify(LOCTEXT("CreateCustomMenuStep", "Add Custom Marking Menu"), [ProviderName, &DisplayName, &NewMenuName](UMarkingMenuUserSettings& InSettings)
	{
		NewMenuName = Editing::AddCustomMenu(InSettings, ProviderName);
		if (!DisplayName.ToString().TrimStartAndEnd().IsEmpty())
		{
			Editing::RenameCustomMenu(InSettings, NewMenuName, DisplayName);
		}
	});
	return GetMenu(NewMenuName);
}

FMarkingMenuScriptingMenuInfo UMarkingMenusEditorSubsystem::RenameCustomMenu(FName MenuName, const FText& DisplayName)
{
	using namespace UE::MarkingMenus::Scripting::Private;
	namespace Editing = UE::MarkingMenus::Private::Editing;

	FResolvedMenu Menu;
	if (!ResolveCustomMenu(MenuName, Menu))
	{
		return FMarkingMenuScriptingMenuInfo();
	}

	if (DisplayName.ToString().TrimStartAndEnd().IsEmpty())
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("DisplayName"), TEXT("A menu's name can't be blank."));
		return FMarkingMenuScriptingMenuInfo();
	}

	EditAndNotify(LOCTEXT("RenameCustomMenuStep", "Rename Custom Marking Menu"), [MenuName, &DisplayName](UMarkingMenuUserSettings& InSettings)
	{
		Editing::RenameCustomMenu(InSettings, MenuName, DisplayName);
	});

	// The resolved trigger still carries the old display name, so resolve again.
	return GetMenu(MenuName);
}

FMarkingMenuScriptingMenuInfo UMarkingMenusEditorSubsystem::SetCustomMenuOpensOver(FName MenuName, FName Place)
{
	using namespace UE::MarkingMenus::Scripting::Private;
	namespace Editing = UE::MarkingMenus::Private::Editing;

	FResolvedMenu Menu;
	if (!ResolveCustomMenu(MenuName, Menu) || !ValidatePlace(Place))
	{
		return FMarkingMenuScriptingMenuInfo();
	}

	EditAndNotify(LOCTEXT("SetCustomMenuOpensOverStep", "Change Where Custom Marking Menu Opens"), [MenuName, Place](UMarkingMenuUserSettings& InSettings)
	{
		Editing::SetCustomMenuProvider(InSettings, MenuName, Place);
	});

	// The resolved trigger still names the old place, so resolve again.
	return GetMenu(MenuName);
}

void UMarkingMenusEditorSubsystem::DeleteCustomMenu(FName MenuName)
{
	using namespace UE::MarkingMenus::Scripting::Private;
	namespace Editing = UE::MarkingMenus::Private::Editing;

	FResolvedMenu Menu;
	if (!ResolveCustomMenu(MenuName, Menu))
	{
		return;
	}

	EditAndNotify(LOCTEXT("DeleteCustomMenuStep", "Delete Custom Marking Menu"), [MenuName](UMarkingMenuUserSettings& InSettings)
	{
		Editing::DeleteCustomMenu(InSettings, MenuName);
	});
}

void UMarkingMenusEditorSubsystem::RevertToDefaults()
{
	using namespace UE::MarkingMenus::Scripting::Private;
	namespace Editing = UE::MarkingMenus::Private::Editing;

	EditAndNotify(LOCTEXT("RevertToDefaultsStep", "Revert Marking Menus to Defaults"), [](UMarkingMenuUserSettings& InSettings)
	{
		Editing::RevertToDefaults(InSettings);
	});
}

#undef LOCTEXT_NAMESPACE
