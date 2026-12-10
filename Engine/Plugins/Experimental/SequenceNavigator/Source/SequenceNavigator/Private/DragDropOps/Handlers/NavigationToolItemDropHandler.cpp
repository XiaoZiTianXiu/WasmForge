// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DragDropOps/Handlers/NavigationToolItemDropHandler.h"
#include "DragDropOps/NavigationToolItemDragDropOp.h"

namespace UE::SequenceNavigator
{

using namespace Sequencer;

UE_SEQUENCER_DEFINE_CASTABLE(FNavigationToolItemDropHandler)

void FNavigationToolItemDropHandler::Initialize(const FNavigationToolItemDragDropOp& InDragDropOp)
{
	WeakItems = InDragDropOp.GetItems();
	ActionType = InDragDropOp.GetActionType();

	// Remove all items that are invalid or out of the scope of this handler
	WeakItems.RemoveAll([this](const FNavigationToolViewModelWeakPtr& InWeakItem)
		{
			const FNavigationToolViewModelPtr Item = InWeakItem.Pin();
			return !Item.IsValid() || !IsDraggedItemSupported(Item);
		});
}

} // namespace UE::SequenceNavigator
