// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DragDropOps/Handlers/AvaOutlinerItemDropHandler.h"
#include "DragDropOps/AvaOutlinerItemDragDropOp.h"

void FAvaOutlinerItemDropHandler::Initialize(const FAvaOutlinerItemDragDropOp& InDragDropOp)
{
	Items      = InDragDropOp.GetItems();
	ActionType = InDragDropOp.GetActionType();

	// Remove all Items that are Invalid or out of the Scope of this Handler
	Items.RemoveAll([this](const FAvaOutlinerItemPtr& InItem) { return !InItem.IsValid() || !IsDraggedItemSupported(InItem); });
}
