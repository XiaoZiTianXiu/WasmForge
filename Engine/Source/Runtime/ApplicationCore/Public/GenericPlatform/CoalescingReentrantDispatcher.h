// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "CoreTypes.h"
#include "Misc/ScopeExit.h"

/**
 * Flattens re-entrant calls and coalesces items that have not yet been handled.
 * Handlers must read live state rather than depend on receiving every notification.
 * Each drain is bounded; the owner must call Drain on subsequent ticks to service remaining work.
 * All calls must come from the same thread. Handlers are invoked synchronously and are not retained.
 */
template <typename ItemType, int32 MaxItemsPerDrain = 64>
class TCoalescingReentrantDispatcher
{
	static_assert(MaxItemsPerDrain > 0);

public:
	/**
	 * Queues Item (compared with operator==) and attempts a bounded drain.
	 * Re-entrant calls only queue work; the outermost drain's handler processes it.
	 */
	template <typename HandlerType>
	void Dispatch(const ItemType& Item, HandlerType&& Handler)
	{
		PendingItems.AddUnique(Item);
		Drain(Handler);
	}

	/** Processes up to MaxItemsPerDrain items in arrival order, unless already inside a handler. */
	template <typename HandlerType>
	void Drain(HandlerType&& Handler)
	{
		if (bIsDispatching)
		{
			return;
		}

		bIsDispatching = true;
		ON_SCOPE_EXIT
		{
			bIsDispatching = false;
		};

		for (int32 NumHandled = 0; NumHandled < MaxItemsPerDrain && !PendingItems.IsEmpty(); ++NumHandled)
		{
			// Remove before invoking the handler so an update during or after it can queue another replay.
			ItemType PendingItem = PendingItems[0]; //-V767 index 0 is the queue front, not a loop invariant
			PendingItems.RemoveAt(0, 1, EAllowShrinking::No);
			Handler(PendingItem);
		}
	}

	/** True during a drain, when re-entrant dispatches only queue work. */
	bool IsDispatching() const
	{
		return bIsDispatching;
	}

	/** Outstanding items, including work deferred when the drain budget was exhausted. */
	int32 NumPendingItems() const
	{
		return PendingItems.Num();
	}

private:
	TArray<ItemType> PendingItems;

	bool bIsDispatching = false;
};
