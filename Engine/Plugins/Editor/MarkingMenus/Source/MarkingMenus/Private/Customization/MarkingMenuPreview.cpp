// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Customization/MarkingMenuPreview.h"

#include "IMarkingMenuContextProvider.h"
#include "IMarkingMenusModule.h"
#include "MarkingMenuCustomization.h"
#include "Templates/SharedPointer.h"
#include "ToolMenuContext.h"
#include "ToolMenus.h"

namespace UE::MarkingMenus::Private
{
	namespace PreviewDetail
	{
		FMarkingMenuPreviewItem MakePreviewItem(const FMarkingMenuItem& InItem, const FMarkingMenuCustomization* InCustomization)
		{
			FMarkingMenuPreviewItem Result;
			Result.Item = InItem;
			if (InCustomization == nullptr)
			{
				return Result;
			}

			const FName EntryName = InItem.EntryName;
			if (InCustomization->UserEntries.ContainsByPredicate([EntryName](const FMarkingMenuUserEntry& InUserEntry)
			{
				return InUserEntry.Name == EntryName;
			}))
			{
				Result.Source = EMarkingMenuPreviewSource::User;
			}
			else if (InCustomization->Overrides.ContainsByPredicate([EntryName](const FMarkingMenuEntryOverride& InOverride)
			{
				return InOverride.EntryName == EntryName && !InOverride.bHidden;
			}))
			{
				Result.Source = EMarkingMenuPreviewSource::Moved;
			}
			return Result;
		}
	}

	bool FMarkingMenuPreview::IsEmpty() const
	{
		if (!Overflow.IsEmpty() || !HiddenEntries.IsEmpty())
		{
			return false;
		}
		for (const TOptional<FMarkingMenuPreviewItem>& Slot : Slots)
		{
			if (Slot.IsSet())
			{
				return false;
			}
		}
		return true;
	}

	FMarkingMenuPreview BuildMarkingMenuPreview(const UToolMenu& InGeneratedMenu, const FMarkingMenuCustomization* InCustomization, bool bInIsCustomMenu)
	{
		using namespace PreviewDetail;

		FMarkingMenuPreview Preview;

		const FMarkingMenuLayout Customized = UE::MarkingMenus::ResolveLayout(InGeneratedMenu, InCustomization, bInIsCustomMenu);
		for (int32 SlotIndex = 0; SlotIndex < MarkingMenuRadialSlotCount; ++SlotIndex)
		{
			if (Customized.Slots[SlotIndex].IsSet())
			{
				Preview.Slots[SlotIndex] = MakePreviewItem(Customized.Slots[SlotIndex].GetValue(), InCustomization);
			}
		}
		for (const FMarkingMenuItem& Item : Customized.Overflow)
		{
			Preview.Overflow.Add(MakePreviewItem(Item, InCustomization));
		}

		// Changes are stored by entry name, so an unnamed entry (a camera in the Cameras menu) is shown but can't be edited.
		const FMarkingMenuLayout Uncustomized = UE::MarkingMenus::ResolveLayout(InGeneratedMenu);
		for (const TOptional<FMarkingMenuItem>& Slot : Uncustomized.Slots)
		{
			if (Slot.IsSet() && !Slot.GetValue().EntryName.IsNone())
			{
				FMarkingMenuPreviewEntry& Entry = Preview.RegisteredEntries.AddDefaulted_GetRef();
				Entry.EntryName = Slot.GetValue().EntryName;
				Entry.Label = Slot.GetValue().Label;
			}
		}
		for (const FMarkingMenuItem& Item : Uncustomized.Overflow)
		{
			if (!Item.EntryName.IsNone())
			{
				FMarkingMenuPreviewEntry& Entry = Preview.RegisteredEntries.AddDefaulted_GetRef();
				Entry.EntryName = Item.EntryName;
				Entry.Label = Item.Label;
			}
		}

		if (InCustomization != nullptr)
		{
			for (const FMarkingMenuEntryOverride& Override : InCustomization->Overrides)
			{
				if (!Override.bHidden)
				{
					continue;
				}

				FMarkingMenuPreviewEntry& Hidden = Preview.HiddenEntries.AddDefaulted_GetRef();
				Hidden.EntryName = Override.EntryName;
				const FName HiddenName = Override.EntryName;
				const FMarkingMenuPreviewEntry* Registered = Preview.RegisteredEntries.FindByPredicate([HiddenName](const FMarkingMenuPreviewEntry& InEntry)
				{
					return InEntry.EntryName == HiddenName;
				});
				Hidden.Label = Registered != nullptr ? Registered->Label : FText::FromName(HiddenName);
			}
		}

		return Preview;
	}

	UToolMenu* GeneratePreviewMenu(const FMarkingMenuTrigger& InTrigger)
	{
		UToolMenus* ToolMenus = UToolMenus::TryGet();
		if (ToolMenus == nullptr)
		{
			return nullptr;
		}

		const TSharedPtr<const IMarkingMenuContextProvider> Provider = IMarkingMenusModule::Get().FindContextProvider(InTrigger.ProviderName);
		FToolMenuContext MenuContext;
		if (!Provider.IsValid() || !Provider->PopulatePreviewContext(MenuContext))
		{
			return nullptr;
		}
		return ToolMenus->GenerateMenu(InTrigger.MenuName, MenuContext);
	}
}
