// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MarkingMenuLayout.h"

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/Map.h"
#include "Containers/Set.h"
#include "Framework/Commands/UICommandList.h"
#include "Framework/MultiBox/MultiBoxDefs.h"
#include "IMarkingMenusModule.h"
#include "Layout/MarkingMenuGeometry.h"
#include "Layout/MarkingMenuUserEntries.h"
#include "Layout/Visibility.h"
#include "Logging/LogMacros.h"
#include "MarkingMenuCustomization.h"
#include "MarkingMenusLog.h"
#include "Styling/SlateTypes.h"
#include "Templates/SharedPointer.h"
#include "ToolMenu.h"
#include "ToolMenuContext.h"
#include "ToolMenuEntry.h"
#include "ToolMenus.h"
#include "ToolMenuSection.h"

namespace UE::MarkingMenus::Private::LayoutResolver
{
	/** Radial slot named by a section, or unset for Overflow and any other name. */
	static TOptional<EMarkingMenuSlot> GetSectionRadialSlot(FName InSectionName)
	{
		EMarkingMenuSlot SectionSlot = EMarkingMenuSlot::Overflow;
		if (::LexTryParseString(SectionSlot, *InSectionName.ToString()) && SectionSlot != EMarkingMenuSlot::Overflow)
		{
			return SectionSlot;
		}
		return TOptional<EMarkingMenuSlot>();
	}

	static bool IsOverflowSection(FName InSectionName)
	{
		EMarkingMenuSlot SectionSlot = EMarkingMenuSlot::N;
		return ::LexTryParseString(SectionSlot, *InSectionName.ToString()) && SectionSlot == EMarkingMenuSlot::Overflow;
	}

	static bool HasDirectionSections(const UToolMenu& InMenu)
	{
		for (const FToolMenuSection& Section : InMenu.Sections)
		{
			if (GetSectionRadialSlot(Section.Name).IsSet())
			{
				return true;
			}
		}
		return false;
	}

	/** A registered item plus what the placement passes need to know about where it came from. */
	struct FCollectedItem
	{
		FMarkingMenuItem Item;

		/** Slot named by the item's section, set only in direction layout. */
		TOptional<EMarkingMenuSlot> SectionSlot;

		/** Set when an override pins the item. */
		TOptional<EMarkingMenuSlot> PinnedSlot;

		bool bIsOverflowSection = false;
		bool bIsDuplicateName = false;
		bool bIsHidden = false;
	};

	/**
	 * Returns true when the entry can be shown in a marking menu. Submenu entries are eligible with OutIsSubMenu set and
	 * only OutAction's CanExecuteAction resolved, so an author can grey the submenu; ExecuteAction stays unbound because
	 * a submenu opens by crossing the radius, never by selection. Other entries get OutAction resolved and must have
	 * it bound.
	 */
	static bool TryResolveEligibleAction(const UToolMenu& InMenu, const FToolMenuEntry& InEntry, FUIAction& OutAction, bool& OutIsSubMenu)
	{
		OutIsSubMenu = false;
		if (InEntry.Type != EMultiBlockType::MenuEntry)
		{
			return false;
		}

		if (!InEntry.Visibility.ToVisibilityAttribute().Get(EVisibility::Visible).IsVisible())
		{
			return false;
		}

		if (InEntry.IsSubMenu())
		{
			OutIsSubMenu = true;
			OutAction.CanExecuteAction = ResolveEntryAction(InEntry, InMenu.Context).CanExecuteAction;
			return true;
		}

		OutAction = ResolveEntryAction(InEntry, InMenu.Context);
		return OutAction.ExecuteAction.IsBound();
	}
}

bool FMarkingMenuItem::IsEnabled() const
{
	return Action.CanExecute();
}

bool FMarkingMenuItem::IsChecked() const
{
	return Action.GetCheckState() == ECheckBoxState::Checked;
}

const FMarkingMenuItem* FMarkingMenuLayout::GetSlotItem(EMarkingMenuSlot InSlot) const
{
	const int32 SlotIndex = static_cast<int32>(InSlot);
	if (SlotIndex >= MarkingMenuRadialSlotCount)
	{
		return nullptr;
	}
	return Slots[SlotIndex].GetPtrOrNull();
}

bool FMarkingMenuLayout::IsEmpty() const
{
	if (!Overflow.IsEmpty())
	{
		return false;
	}

	for (const TOptional<FMarkingMenuItem>& SlotItem : Slots)
	{
		if (SlotItem.IsSet())
		{
			return false;
		}
	}
	return true;
}

namespace UE::MarkingMenus
{

FMarkingMenuLayout ResolveLayout(const UToolMenu& InGeneratedMenu)
{
	return ResolveLayout(InGeneratedMenu, nullptr);
}

FMarkingMenuLayout ResolveLayout(const UToolMenu& InGeneratedMenu, const FMarkingMenuCustomization* InCustomization)
{
	return ResolveLayout(InGeneratedMenu, InCustomization, false);
}

FMarkingMenuLayout ResolveLayout(const UToolMenu& InGeneratedMenu, const FMarkingMenuCustomization* InCustomization, bool bInIsCustomMenu)
{
	using namespace UE::MarkingMenus::Private;
	using namespace UE::MarkingMenus::Private::LayoutResolver;

	const bool bHasDirectionSections = HasDirectionSections(InGeneratedMenu);
	TSet<FName> PlacedEntryNames;
	TArray<FCollectedItem> Collected;

	for (const FToolMenuSection& Section : InGeneratedMenu.Sections)
	{
		const TOptional<EMarkingMenuSlot> SectionSlot = bHasDirectionSections ? GetSectionRadialSlot(Section.Name) : TOptional<EMarkingMenuSlot>();
		// Auto layout must not hand radial slots to entries the author put in Overflow.
		const bool bIsOverflowSection = IsOverflowSection(Section.Name);

		for (const FToolMenuEntry& Entry : Section.Blocks)
		{
			FUIAction Action;
			bool bIsSubMenu = false;
			if (!TryResolveEligibleAction(InGeneratedMenu, Entry, Action, bIsSubMenu))
			{
				continue;
			}

			FCollectedItem& Collection = Collected.AddDefaulted_GetRef();
			Collection.Item.bIsSubMenu = bIsSubMenu;
			if (bIsSubMenu && IMarkingMenusModule::IsAvailable())
			{
				Collection.Item.SubMenuName = IMarkingMenusModule::Get().FindSubMenuTarget(InGeneratedMenu.GetMenuName(), Entry.Name);
			}
			Collection.Item.EntryName = Entry.Name;
			Collection.Item.Label = Entry.Label.Get();
			Collection.Item.Icon = Entry.Icon.Get();
			Collection.Item.Action = MoveTemp(Action);
			Collection.SectionSlot = SectionSlot;
			Collection.bIsOverflowSection = bIsOverflowSection;

			// NAME_None is not an identity, so unnamed entries never count as duplicates.
			if (!Entry.Name.IsNone())
			{
				PlacedEntryNames.Add(Entry.Name, &Collection.bIsDuplicateName);
			}

			if (Collection.bIsDuplicateName)
			{
				UE_LOGF(LogMarkingMenus, Warning, "Marking menu '%ls' has more than one entry named '%ls'; the later one goes to Overflow.", *InGeneratedMenu.GetMenuName().ToString(), *Entry.Name.ToString());
			}
		}
	}

	FMarkingMenuLayout Layout;
	// Customization must not open a menu that is closed on purpose, so user entries alone never make it non-empty.
	// A custom menu is the exception: it exists only to hold user entries.
	if (Collected.IsEmpty() && !bInIsCustomMenu)
	{
		return Layout;
	}

	if (InCustomization != nullptr)
	{
		TMap<FName, const FMarkingMenuEntryOverride*> OverridesByName;
		for (const FMarkingMenuEntryOverride& EntryOverride : InCustomization->Overrides)
		{
			if (!OverridesByName.Contains(EntryOverride.EntryName))
			{
				OverridesByName.Add(EntryOverride.EntryName, &EntryOverride);
			}
		}

		for (FCollectedItem& Collection : Collected)
		{
			if (Collection.bIsDuplicateName || Collection.Item.EntryName.IsNone())
			{
				continue;
			}

			const FMarkingMenuEntryOverride* const* FoundOverride = OverridesByName.Find(Collection.Item.EntryName);
			if (FoundOverride == nullptr)
			{
				continue;
			}

			if ((*FoundOverride)->bHidden)
			{
				Collection.bIsHidden = true;
			}
			else
			{
				Collection.PinnedSlot = (*FoundOverride)->Slot;
			}
		}

		// The first claimant of a slot wins and the other goes to Overflow, so nothing disappears.
		auto PlacePinned = [&Layout](FMarkingMenuItem&& InItem, EMarkingMenuSlot InSlot)
		{
			if (InSlot != EMarkingMenuSlot::Overflow && !Layout.Slots[static_cast<int32>(InSlot)].IsSet())
			{
				Layout.Slots[static_cast<int32>(InSlot)].Emplace(MoveTemp(InItem));
			}
			else
			{
				Layout.Overflow.Add(MoveTemp(InItem));
			}
		};

		for (FCollectedItem& Collection : Collected)
		{
			if (Collection.PinnedSlot.IsSet())
			{
				PlacePinned(MoveTemp(Collection.Item), *Collection.PinnedSlot);
			}
		}

		for (const FMarkingMenuUserEntry& UserEntry : InCustomization->UserEntries)
		{
			PlacePinned(MakeUserEntryItem(UserEntry, InGeneratedMenu), UserEntry.Slot);
		}
	}

	const TConstArrayView<EMarkingMenuSlot> AutoLayoutOrder = GetAutoLayoutOrder();
	int32 NextAutoLayoutIndex = 0;
	for (FCollectedItem& Collection : Collected)
	{
		if (Collection.bIsHidden || Collection.PinnedSlot.IsSet())
		{
			continue;
		}

		TOptional<EMarkingMenuSlot> TargetSlot;
		if (!Collection.bIsDuplicateName)
		{
			if (bHasDirectionSections)
			{
				if (Collection.SectionSlot.IsSet() && !Layout.Slots[static_cast<int32>(*Collection.SectionSlot)].IsSet())
				{
					TargetSlot = Collection.SectionSlot;
				}
			}
			else if (!Collection.bIsOverflowSection)
			{
				while (NextAutoLayoutIndex < AutoLayoutOrder.Num() && Layout.Slots[static_cast<int32>(AutoLayoutOrder[NextAutoLayoutIndex])].IsSet())
				{
					++NextAutoLayoutIndex;
				}

				if (NextAutoLayoutIndex < AutoLayoutOrder.Num())
				{
					TargetSlot = AutoLayoutOrder[NextAutoLayoutIndex];
					++NextAutoLayoutIndex;
				}
			}
		}

		if (TargetSlot.IsSet())
		{
			Layout.Slots[static_cast<int32>(*TargetSlot)].Emplace(MoveTemp(Collection.Item));
		}
		else
		{
			Layout.Overflow.Add(MoveTemp(Collection.Item));
		}
	}

	return Layout;
}

FUIAction ResolveEntryAction(const FToolMenuEntry& InEntry, const FToolMenuContext& InContext)
{
	TSharedPtr<const FUICommandList> CommandList;
	if (const FUIAction* CommandAction = InEntry.GetActionForCommand(InContext, CommandList))
	{
		return *CommandAction;
	}
	return UToolMenus::ConvertUIAction(InEntry, InContext);
}

} // namespace UE::MarkingMenus

