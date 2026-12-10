// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Customization/MarkingMenuCustomizationEditing.h"

#include "Algo/AnyOf.h"
#include "Containers/ArrayView.h"
#include "Containers/UnrealString.h"
#include "Framework/Commands/InputBindingManager.h"
#include "Framework/Commands/UICommandInfo.h"
#include "Internationalization/Text.h"
#include "MarkingMenuCustomization.h"
#include "MarkingMenuSettings.h"
#include "MarkingMenuTypes.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"

#define LOCTEXT_NAMESPACE "MarkingMenuCustomizationEditing"

namespace UE::MarkingMenus::Private::Editing
{
	namespace CustomizationEditingDetail
	{
		int32 FindMenuIndex(const UMarkingMenuUserSettings& InSettings, FName InMenuName)
		{
			return InSettings.Menus.IndexOfByPredicate([InMenuName](const FMarkingMenuCustomization& InCustomization)
			{
				return InCustomization.MenuName == InMenuName;
			});
		}

		int32 FindOrAddMenuIndex(UMarkingMenuUserSettings& InOutSettings, FName InMenuName)
		{
			const int32 Index = FindMenuIndex(InOutSettings, InMenuName);
			if (Index != INDEX_NONE)
			{
				return Index;
			}

			FMarkingMenuCustomization NewCustomization;
			NewCustomization.MenuName = InMenuName;
			return InOutSettings.Menus.Add(NewCustomization);
		}

		void RemoveMenuIfEmpty(UMarkingMenuUserSettings& InOutSettings, int32 InIndex)
		{
			const FMarkingMenuCustomization& Customization = InOutSettings.Menus[InIndex];
			if (Customization.Overrides.IsEmpty() && Customization.UserEntries.IsEmpty())
			{
				InOutSettings.Menus.RemoveAt(InIndex);
			}
		}

		/** Moves every pinned claimant of a radial slot to Overflow, except the override and user entry being placed. */
		void DisplaceSlotClaimants(FMarkingMenuCustomization& InOutCustomization, EMarkingMenuSlot InSlot, FName InPlacedEntryName, FName InPlacedUserEntryName)
		{
			if (InSlot == EMarkingMenuSlot::Overflow)
			{
				return;
			}

			for (FMarkingMenuEntryOverride& Override : InOutCustomization.Overrides)
			{
				if (!Override.bHidden && Override.Slot == InSlot && Override.EntryName != InPlacedEntryName)
				{
					Override.Slot = EMarkingMenuSlot::Overflow;
				}
			}
			for (FMarkingMenuUserEntry& UserEntry : InOutCustomization.UserEntries)
			{
				if (UserEntry.Slot == InSlot && UserEntry.Name != InPlacedUserEntryName)
				{
					UserEntry.Slot = EMarkingMenuSlot::Overflow;
				}
			}
		}

		int32 FindTriggerIndex(const UMarkingMenuUserSettings& InSettings, FName InTriggerName)
		{
			return InSettings.Triggers.IndexOfByPredicate([InTriggerName](const FMarkingMenuTriggerOverride& InOverride)
			{
				return InOverride.TriggerName == InTriggerName;
			});
		}

		int32 FindOrAddTriggerIndex(UMarkingMenuUserSettings& InOutSettings, FName InTriggerName)
		{
			const int32 Index = FindTriggerIndex(InOutSettings, InTriggerName);
			if (Index != INDEX_NONE)
			{
				return Index;
			}

			FMarkingMenuTriggerOverride NewOverride;
			NewOverride.TriggerName = InTriggerName;
			return InOutSettings.Triggers.Add(NewOverride);
		}

		void RemoveTriggerIfDefault(UMarkingMenuUserSettings& InOutSettings, int32 InIndex)
		{
			const FMarkingMenuTriggerOverride& Override = InOutSettings.Triggers[InIndex];
			if (Override.bEnabled && !Override.bOverrideInput)
			{
				InOutSettings.Triggers.RemoveAt(InIndex);
			}
		}
	}

	void PlaceEntry(UMarkingMenuUserSettings& InOutSettings, FName InMenuName, FName InEntryName, EMarkingMenuSlot InSlot)
	{
		using namespace CustomizationEditingDetail;

		const int32 MenuIndex = FindOrAddMenuIndex(InOutSettings, InMenuName);
		FMarkingMenuCustomization& Customization = InOutSettings.Menus[MenuIndex];
		DisplaceSlotClaimants(Customization, InSlot, InEntryName, NAME_None);

		FMarkingMenuEntryOverride* Override = Customization.Overrides.FindByPredicate([InEntryName](const FMarkingMenuEntryOverride& InOverride)
		{
			return InOverride.EntryName == InEntryName;
		});
		if (Override == nullptr)
		{
			Override = &Customization.Overrides.AddDefaulted_GetRef();
			Override->EntryName = InEntryName;
		}
		Override->Slot = InSlot;
		Override->bHidden = false;
	}

	void HideEntry(UMarkingMenuUserSettings& InOutSettings, FName InMenuName, FName InEntryName)
	{
		using namespace CustomizationEditingDetail;

		const int32 MenuIndex = FindOrAddMenuIndex(InOutSettings, InMenuName);
		FMarkingMenuCustomization& Customization = InOutSettings.Menus[MenuIndex];

		FMarkingMenuEntryOverride* Override = Customization.Overrides.FindByPredicate([InEntryName](const FMarkingMenuEntryOverride& InOverride)
		{
			return InOverride.EntryName == InEntryName;
		});
		if (Override == nullptr)
		{
			Override = &Customization.Overrides.AddDefaulted_GetRef();
			Override->EntryName = InEntryName;
		}
		Override->bHidden = true;
	}

	void ResetEntry(UMarkingMenuUserSettings& InOutSettings, FName InMenuName, FName InEntryName)
	{
		using namespace CustomizationEditingDetail;

		const int32 MenuIndex = FindMenuIndex(InOutSettings, InMenuName);
		if (MenuIndex == INDEX_NONE)
		{
			return;
		}

		InOutSettings.Menus[MenuIndex].Overrides.RemoveAll([InEntryName](const FMarkingMenuEntryOverride& InOverride)
		{
			return InOverride.EntryName == InEntryName;
		});
		RemoveMenuIfEmpty(InOutSettings, MenuIndex);
	}

	FName AddUserEntry(UMarkingMenuUserSettings& InOutSettings, FName InMenuName, FMarkingMenuUserEntry InEntry)
	{
		using namespace CustomizationEditingDetail;

		const int32 MenuIndex = FindOrAddMenuIndex(InOutSettings, InMenuName);
		FMarkingMenuCustomization& Customization = InOutSettings.Menus[MenuIndex];

		FName NewName;
		for (int32 Number = 1; ; ++Number)
		{
			NewName = FName(*FString::Printf(TEXT("User.%d"), Number));
			const bool bInUse = Algo::AnyOf(Customization.UserEntries, [NewName](const FMarkingMenuUserEntry& InUserEntry)
			{
				return InUserEntry.Name == NewName;
			});
			if (!bInUse)
			{
				break;
			}
		}

		InEntry.Name = NewName;
		DisplaceSlotClaimants(Customization, InEntry.Slot, NAME_None, NewName);
		Customization.UserEntries.Add(MoveTemp(InEntry));
		return NewName;
	}

	void UpdateUserEntry(UMarkingMenuUserSettings& InOutSettings, FName InMenuName, const FMarkingMenuUserEntry& InEntry)
	{
		using namespace CustomizationEditingDetail;

		const int32 MenuIndex = FindMenuIndex(InOutSettings, InMenuName);
		if (MenuIndex == INDEX_NONE)
		{
			return;
		}

		FMarkingMenuCustomization& Customization = InOutSettings.Menus[MenuIndex];
		FMarkingMenuUserEntry* UserEntry = Customization.UserEntries.FindByPredicate([&InEntry](const FMarkingMenuUserEntry& InUserEntry)
		{
			return InUserEntry.Name == InEntry.Name;
		});
		if (UserEntry == nullptr)
		{
			return;
		}

		// An edit that keeps the slot must not push the slot's other claimants to Overflow.
		if (UserEntry->Slot != InEntry.Slot)
		{
			DisplaceSlotClaimants(Customization, InEntry.Slot, NAME_None, InEntry.Name);
		}
		*UserEntry = InEntry;
	}

	void PlaceUserEntry(UMarkingMenuUserSettings& InOutSettings, FName InMenuName, FName InUserEntryName, EMarkingMenuSlot InSlot)
	{
		using namespace CustomizationEditingDetail;

		const int32 MenuIndex = FindMenuIndex(InOutSettings, InMenuName);
		if (MenuIndex == INDEX_NONE)
		{
			return;
		}

		FMarkingMenuCustomization& Customization = InOutSettings.Menus[MenuIndex];
		FMarkingMenuUserEntry* UserEntry = Customization.UserEntries.FindByPredicate([InUserEntryName](const FMarkingMenuUserEntry& InUserEntry)
		{
			return InUserEntry.Name == InUserEntryName;
		});
		if (UserEntry == nullptr)
		{
			return;
		}

		DisplaceSlotClaimants(Customization, InSlot, NAME_None, InUserEntryName);
		UserEntry->Slot = InSlot;
	}

	void RemoveUserEntry(UMarkingMenuUserSettings& InOutSettings, FName InMenuName, FName InUserEntryName)
	{
		using namespace CustomizationEditingDetail;

		const int32 MenuIndex = FindMenuIndex(InOutSettings, InMenuName);
		if (MenuIndex == INDEX_NONE)
		{
			return;
		}

		InOutSettings.Menus[MenuIndex].UserEntries.RemoveAll([InUserEntryName](const FMarkingMenuUserEntry& InUserEntry)
		{
			return InUserEntry.Name == InUserEntryName;
		});
		RemoveMenuIfEmpty(InOutSettings, MenuIndex);
	}

	void ResetMenu(UMarkingMenuUserSettings& InOutSettings, FName InMenuName)
	{
		InOutSettings.Menus.RemoveAll([InMenuName](const FMarkingMenuCustomization& InCustomization)
		{
			return InCustomization.MenuName == InMenuName;
		});
	}

	void SetTriggerEnabled(UMarkingMenuUserSettings& InOutSettings, FName InTriggerName, bool bInEnabled)
	{
		using namespace CustomizationEditingDetail;

		const int32 Index = FindOrAddTriggerIndex(InOutSettings, InTriggerName);
		InOutSettings.Triggers[Index].bEnabled = bInEnabled;
		RemoveTriggerIfDefault(InOutSettings, Index);
	}

	void SetTriggerInput(UMarkingMenuUserSettings& InOutSettings, FName InTriggerName, const FInputChord& InChord, const FKey& InMouseButton)
	{
		using namespace CustomizationEditingDetail;

		const int32 Index = FindOrAddTriggerIndex(InOutSettings, InTriggerName);
		FMarkingMenuTriggerOverride& Override = InOutSettings.Triggers[Index];
		Override.bOverrideInput = true;
		Override.Chord = InChord;
		Override.MouseButton = InMouseButton;
	}

	void ResetTriggerInput(UMarkingMenuUserSettings& InOutSettings, FName InTriggerName)
	{
		using namespace CustomizationEditingDetail;

		const int32 Index = FindTriggerIndex(InOutSettings, InTriggerName);
		if (Index == INDEX_NONE)
		{
			return;
		}

		FMarkingMenuTriggerOverride& Override = InOutSettings.Triggers[Index];
		Override.bOverrideInput = false;
		Override.Chord = FInputChord();
		Override.MouseButton = FKey();
		RemoveTriggerIfDefault(InOutSettings, Index);
	}

	namespace CustomizationEditingDetail
	{
		bool IsCustomMenuNameInUse(const UMarkingMenuUserSettings& InSettings, const FString& InName)
		{
			return Algo::AnyOf(InSettings.CustomMenus, [&InName](const FMarkingMenuCustomMenu& InCustomMenu)
			{
				return InCustomMenu.DisplayName.ToString().Equals(InName, ESearchCase::IgnoreCase);
			});
		}
	}

	FName AddCustomMenu(UMarkingMenuUserSettings& InOutSettings, FName InProviderName)
	{
		using namespace CustomizationEditingDetail;

		FName NewMenuName;
		for (int32 Number = 1; ; ++Number)
		{
			NewMenuName = FName(*FString::Printf(TEXT("MarkingMenus.Custom.%d"), Number));
			if (InOutSettings.FindCustomMenu(NewMenuName) == nullptr)
			{
				break;
			}
		}

		FText NewDisplayName = LOCTEXT("DefaultCustomMenuName", "Custom Marking Menu");
		for (int32 Number = 2; IsCustomMenuNameInUse(InOutSettings, NewDisplayName.ToString()); ++Number)
		{
			NewDisplayName = FText::Format(LOCTEXT("NumberedCustomMenuName", "Custom Marking Menu ({0})"), FText::AsNumber(Number, &FNumberFormattingOptions::DefaultNoGrouping()));
		}

		FMarkingMenuCustomMenu& NewMenu = InOutSettings.CustomMenus.AddDefaulted_GetRef();
		NewMenu.MenuName = NewMenuName;
		NewMenu.DisplayName = NewDisplayName;
		NewMenu.ProviderName = InProviderName;
		return NewMenuName;
	}

	bool CanRenameCustomMenu(const UMarkingMenuUserSettings& InSettings, FName InMenuName, const FText& InDisplayName)
	{
		const FMarkingMenuCustomMenu* CustomMenu = InSettings.CustomMenus.FindByPredicate([InMenuName](const FMarkingMenuCustomMenu& InCustomMenu)
		{
			return InCustomMenu.MenuName == InMenuName;
		});
		if (CustomMenu == nullptr || InDisplayName.ToString().TrimStartAndEnd().IsEmpty())
		{
			return false;
		}

		return !CustomMenu->DisplayName.ToString().Equals(InDisplayName.ToString(), ESearchCase::CaseSensitive);
	}

	bool RenameCustomMenu(UMarkingMenuUserSettings& InOutSettings, FName InMenuName, const FText& InDisplayName)
	{
		if (!CanRenameCustomMenu(InOutSettings, InMenuName, InDisplayName))
		{
			return false;
		}

		FMarkingMenuCustomMenu* CustomMenu = InOutSettings.CustomMenus.FindByPredicate([InMenuName](const FMarkingMenuCustomMenu& InCustomMenu)
		{
			return InCustomMenu.MenuName == InMenuName;
		});
		if (CustomMenu == nullptr)
		{
			return false;
		}

		CustomMenu->DisplayName = InDisplayName;
		return true;
	}

	void SetCustomMenuProvider(UMarkingMenuUserSettings& InOutSettings, FName InMenuName, FName InProviderName)
	{
		FMarkingMenuCustomMenu* CustomMenu = InOutSettings.CustomMenus.FindByPredicate([InMenuName](const FMarkingMenuCustomMenu& InCustomMenu)
		{
			return InCustomMenu.MenuName == InMenuName;
		});
		if (CustomMenu != nullptr)
		{
			CustomMenu->ProviderName = InProviderName;
		}
	}

	void RevertToDefaults(UMarkingMenuUserSettings& InOutSettings)
	{
		InOutSettings.Menus.Empty();
		InOutSettings.Triggers.Empty();
		InOutSettings.CustomMenus.Empty();
		InOutSettings.HoldDelaySeconds = UMarkingMenuUserSettings::DefaultHoldDelaySeconds;
		InOutSettings.DeadZone = UMarkingMenuUserSettings::DefaultDeadZone;
		InOutSettings.SelectionRadius = UMarkingMenuUserSettings::DefaultSelectionRadius;
	}

	void DeleteCustomMenu(UMarkingMenuUserSettings& InOutSettings, FName InMenuName)
	{
		InOutSettings.CustomMenus.RemoveAll([InMenuName](const FMarkingMenuCustomMenu& InCustomMenu)
		{
			return InCustomMenu.MenuName == InMenuName;
		});
		InOutSettings.Triggers.RemoveAll([InMenuName](const FMarkingMenuTriggerOverride& InOverride)
		{
			return InOverride.TriggerName == InMenuName;
		});
		InOutSettings.Menus.RemoveAll([InMenuName](const FMarkingMenuCustomization& InCustomization)
		{
			return InCustomization.MenuName == InMenuName;
		});

		for (FMarkingMenuCustomization& Customization : InOutSettings.Menus)
		{
			Customization.UserEntries.RemoveAll([InMenuName](const FMarkingMenuUserEntry& InUserEntry)
			{
				return InUserEntry.ActionType == EMarkingMenuUserActionType::Menu && InUserEntry.SubMenu == InMenuName;
			});
		}
		InOutSettings.Menus.RemoveAll([](const FMarkingMenuCustomization& InCustomization)
		{
			return InCustomization.Overrides.IsEmpty() && InCustomization.UserEntries.IsEmpty();
		});
	}

	FName GetDefaultCustomMenuProvider(TConstArrayView<FName> InProviderNames)
	{
		const FName LevelViewportName("LevelViewport");
		if (InProviderNames.Contains(LevelViewportName))
		{
			return LevelViewportName;
		}
		return InProviderNames.IsEmpty() ? NAME_None : InProviderNames[0];
	}

	TArray<FMarkingMenuMenuOption> GetMenuOptions(TConstArrayView<FMarkingMenuTrigger> InTriggers, FName InExcludedMenuName)
	{
		TArray<FMarkingMenuMenuOption> Options;
		for (const FMarkingMenuTrigger& Trigger : InTriggers)
		{
			if (Trigger.MenuName == InExcludedMenuName)
			{
				continue;
			}

			const bool bAlreadyListed = Algo::AnyOf(Options, [&Trigger](const FMarkingMenuMenuOption& InOption)
			{
				return InOption.MenuName == Trigger.MenuName;
			});
			if (bAlreadyListed)
			{
				continue;
			}

			FMarkingMenuMenuOption& Option = Options.AddDefaulted_GetRef();
			Option.MenuName = Trigger.MenuName;
			Option.DisplayName = Trigger.DisplayName.IsEmpty() ? FText::FromName(Trigger.Name) : Trigger.DisplayName;
		}

		Options.Sort([](const FMarkingMenuMenuOption& InLeft, const FMarkingMenuMenuOption& InRight)
		{
			return InLeft.DisplayName.ToString() < InRight.DisplayName.ToString();
		});
		return Options;
	}

	FMarkingMenuTriggerInput GetEffectiveTriggerInput(const FMarkingMenuTrigger& InTrigger, const FMarkingMenuTriggerOverride* InOverride)
	{
		FMarkingMenuTriggerInput Result;
		if (InOverride != nullptr && InOverride->bOverrideInput)
		{
			Result.Chord = InOverride->Chord;
			Result.MouseButton = InOverride->MouseButton;
			Result.bIsOverride = true;
			return Result;
		}

		if (InTrigger.Command.IsValid())
		{
			Result.Chord = *InTrigger.Command->GetFirstValidChord();
		}
		Result.MouseButton = InTrigger.MouseButton;
		return Result;
	}

	FText GetTriggerInputText(const FMarkingMenuTriggerInput& InInput)
	{
		// Without a key the runtime never matches the trigger, whatever mouse button is kept, so no button suffix.
		if (!InInput.Chord.IsValidChord())
		{
			return LOCTEXT("NoTriggerKeyWontOpen", "No key (won't open)");
		}
		if (!InInput.MouseButton.IsValid())
		{
			return InInput.Chord.GetInputText();
		}
		return FText::Format(LOCTEXT("ChordAndMouseButton", "{0} + {1}"), InInput.Chord.GetInputText(), InInput.MouseButton.GetDisplayName());
	}

	namespace CustomizationEditingDetail
	{
		TArray<FMarkingMenuCommandOption> BuildCommandOptions(TFunctionRef<bool(FName)> InIncludesContext)
		{
			TArray<FMarkingMenuCommandOption> Options;

			TArray<TSharedPtr<FBindingContext>> Contexts;
			FInputBindingManager::Get().GetKnownInputContexts(Contexts);
			for (const TSharedPtr<FBindingContext>& Context : Contexts)
			{
				if (!Context.IsValid() || !InIncludesContext(Context->GetContextName()))
				{
					continue;
				}

				TArray<TSharedPtr<FUICommandInfo>> Commands;
				FInputBindingManager::Get().GetCommandInfosFromContext(Context->GetContextName(), Commands);
				for (const TSharedPtr<FUICommandInfo>& Command : Commands)
				{
					if (!Command.IsValid())
					{
						continue;
					}

					FMarkingMenuCommandOption& Option = Options.AddDefaulted_GetRef();
					Option.Value = FName(*FString::Printf(TEXT("%s.%s"), *Context->GetContextName().ToString(), *Command->GetCommandName().ToString()));
					Option.DisplayName = FText::Format(LOCTEXT("CommandOption", "{0}: {1} ({2})"), Context->GetContextDesc(), Command->GetLabel(), FText::FromName(Option.Value));
				}
			}

			Options.Sort([](const FMarkingMenuCommandOption& InLeft, const FMarkingMenuCommandOption& InRight)
			{
				return InLeft.DisplayName.ToString() < InRight.DisplayName.ToString();
			});
			return Options;
		}
	}

	TArray<FMarkingMenuCommandOption> GetCommandOptions()
	{
		return CustomizationEditingDetail::BuildCommandOptions([](FName)
		{
			return true;
		});
	}

	TArray<FMarkingMenuCommandOption> GetCommandOptions(TConstArrayView<FName> InBindingContextNames)
	{
		return CustomizationEditingDetail::BuildCommandOptions([InBindingContextNames](FName InContextName)
		{
			return InBindingContextNames.Contains(InContextName);
		});
	}
}

#undef LOCTEXT_NAMESPACE
