// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ModelessToolPaletteContextObject.h"

#include "Containers/Queue.h"
#include "Containers/Set.h"
#include "Framework/Commands/UICommandList.h"
#include "Logging/LogMacros.h"

DEFINE_LOG_CATEGORY_STATIC(LogModelessTools, Log, All);

namespace UE::ModelessTools::Private
{
	/**
	 * Recursively gather every Entry.Id under Node (own Entries plus all
	 * descendant Children's Entries). Pre-order so callers can compare against
	 * an existing pool without caring about traversal order.
	 */
	static void CollectEntryIds(const FModelessPaletteNode& Node, TArray<FName>& OutIds)
	{
		for (const FModelessPaletteEntry& Entry : Node.Entries)
		{
			OutIds.Add(Entry.Id);
		}
		for (const FModelessPaletteNode& Child : Node.Children)
		{
			CollectEntryIds(Child, OutIds);
		}
	}
}

void UModelessToolPaletteContextObject::AddTab(FName Key, UE::ModelessTools::FModelessPaletteNode Node)
{
	using namespace UE::ModelessTools;

	/**
	 * Top-level node Id always tracks the AddTab Key, so the palette context
	 * is self-consistent without forcing every caller to set Node.Id manually.
	 */
	Node.Id = Key;

	/**
	 * Gather Entry.Ids from the incoming tab (own Entries plus all descendant
	 * sections). Used twice below: once to detect within-tab duplicates and
	 * NAME_None violations, once to check against entries already registered
	 * on this context (excluding any tab the new one is replacing).
	 */
	TArray<FName> IncomingEntryIds;
	Private::CollectEntryIds(Node, IncomingEntryIds);

	for (const FName EntryId : IncomingEntryIds)
	{
		if (EntryId.IsNone())
		{
			UE_LOG(LogModelessTools, Error,
				TEXT("UModelessToolPaletteContextObject::AddTab('%s'): rejected -- one or more palette entries have an empty Id."),
				*Key.ToString());
			return;
		}
	}

	{
		TSet<FName> SeenWithinTab;
		SeenWithinTab.Reserve(IncomingEntryIds.Num());
		for (const FName EntryId : IncomingEntryIds)
		{
			bool bAlreadyInSet = false;
			SeenWithinTab.Add(EntryId, &bAlreadyInSet);
			if (bAlreadyInSet)
			{
				UE_LOG(LogModelessTools, Error,
					TEXT("UModelessToolPaletteContextObject::AddTab('%s'): rejected -- duplicate Entry.Id '%s' within this tab."),
					*Key.ToString(), *EntryId.ToString());
				return;
			}
		}
	}

	const int32* ExistingIndex = TabKeyToIndex.Find(Key);

	/**
	 * Compare against entries already registered on this palette context.
	 * Skip the slot we are about to overwrite -- its current entries are
	 * about to be dropped, so they are not in conflict.
	 */
	{
		TSet<FName> ExistingEntryIds;
		for (int32 TabIdx = 0; TabIdx < TopLevelTabs.Num(); ++TabIdx)
		{
			if (ExistingIndex && *ExistingIndex == TabIdx)
			{
				continue;
			}
			TArray<FName> TabIds;
			Private::CollectEntryIds(TopLevelTabs[TabIdx], TabIds);
			for (const FName Id : TabIds)
			{
				ExistingEntryIds.Add(Id);
			}
		}
		for (const FName EntryId : IncomingEntryIds)
		{
			if (ExistingEntryIds.Contains(EntryId))
			{
				UE_LOG(LogModelessTools, Error,
					TEXT("UModelessToolPaletteContextObject::AddTab('%s'): rejected -- Entry.Id '%s' collides with an entry already registered on this palette context."),
					*Key.ToString(), *EntryId.ToString());
				return;
			}
		}
	}

	/**
	 * If the key is already known, overwrite the existing slot in place to
	 * preserve insertion order. Otherwise append a new slot to the end and
	 * record its index in the key map.
	 */
	if (ExistingIndex)
	{
		const int32 Index = *ExistingIndex;
		if (TopLevelTabs.IsValidIndex(Index))
		{
			TopLevelTabs[Index] = MoveTemp(Node);
		}
		else
		{
			/**
			 * Defensive recovery: index map and array fell out of sync.
			 * Treat as fresh insert so the tab still lands on the strip.
			 */
			const int32 NewIndex = TopLevelTabs.Add(MoveTemp(Node));
			TabKeyToIndex.Add(Key, NewIndex);
		}
	}
	else
	{
		const int32 NewIndex = TopLevelTabs.Add(MoveTemp(Node));
		TabKeyToIndex.Add(Key, NewIndex);
	}

	/**
	 * Clamp the active index to the new tab list. If no tab has ever been
	 * active and at least one is present now, default-select the first --
	 * matching the prior SetTabs behaviour. The palette widget will update
	 * this back-channel to the actual active tab on the next rebuild.
	 */
	if (TopLevelTabs.IsEmpty())
	{
		ActiveTabIndex = INDEX_NONE;
	}
	else if (ActiveTabIndex < 0 || ActiveTabIndex >= TopLevelTabs.Num())
	{
		ActiveTabIndex = 0;
	}

	OnTreeChanged.Broadcast();
}

void UModelessToolPaletteContextObject::RemoveTab(FName Key)
{
	const int32* ExistingIndex = TabKeyToIndex.Find(Key);
	if (!ExistingIndex)
	{
		return;
	}

	const int32 RemovedIndex = *ExistingIndex;
	if (!TopLevelTabs.IsValidIndex(RemovedIndex))
	{
		// Stale map entry; clean it up and bail.
		TabKeyToIndex.Remove(Key);
		return;
	}

	TopLevelTabs.RemoveAt(RemovedIndex);
	TabKeyToIndex.Remove(Key);

	/**
	 * Indices for any tab that lived after the removed slot have shifted
	 * down by one; patch the key map. Cheap because the map is small (one
	 * entry per tab, typically <10).
	 */
	for (TPair<FName, int32>& Pair : TabKeyToIndex)
	{
		if (Pair.Value > RemovedIndex)
		{
			--Pair.Value;
		}
	}

	if (TopLevelTabs.IsEmpty())
	{
		ActiveTabIndex = INDEX_NONE;
	}
	else if (ActiveTabIndex >= TopLevelTabs.Num())
	{
		ActiveTabIndex = TopLevelTabs.Num() - 1;
	}

	OnTreeChanged.Broadcast();
}

void UModelessToolPaletteContextObject::SetActiveTabIndex(int32 InIndex)
{
	if (TopLevelTabs.IsEmpty())
	{
		ActiveTabIndex = INDEX_NONE;
		return;
	}

	if (InIndex < 0 || InIndex >= TopLevelTabs.Num())
	{
		ActiveTabIndex = INDEX_NONE;
		return;
	}

	ActiveTabIndex = InIndex;
}

bool UModelessToolPaletteContextObject::ProcessCommandBindings(const FKey& Key, const FModifierKeysState& ModifierKeys, bool bRepeat) const
{
	using namespace UE::ModelessTools;

	if (ActiveTabIndex < 0 || ActiveTabIndex >= TopLevelTabs.Num())
	{
		return false;
	}

	/**
	 * BFS-walk the active tab's subtree. Each node owns its own command list;
	 * a hotkey may be mapped on any node in the active tab. Non-active tab
	 * hotkeys are intentionally ignored -- when the user picks a tab they
	 * scope all hotkey routing to that subtree.
	 *
	 * Level-order (BFS) walk via an explicit queue: the tab root (Entries on
	 * the active top-level node) is visited before its children (sections).
	 */
	TQueue<const FModelessPaletteNode*> Queue;
	Queue.Enqueue(&TopLevelTabs[ActiveTabIndex]);

	const FModelessPaletteNode* Current = nullptr;
	while (Queue.Dequeue(Current))
	{
		if (!Current)
		{
			continue;
		}

		if (Current->CommandList.IsValid())
		{
			if (Current->CommandList->ProcessCommandBindings(Key, ModifierKeys, bRepeat))
			{
				return true;
			}
		}

		for (const FModelessPaletteNode& Child : Current->Children)
		{
			Queue.Enqueue(&Child);
		}
	}

	return false;
}
