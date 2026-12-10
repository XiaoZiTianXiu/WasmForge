// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DragAndDrop/DecoratedDragDropOp.h"

class IAvaBroadcastOutputTreeItem;

class FAvaBroadcastOutputTreeItemDragDropOp : public FDecoratedDragDropOp
{
public:
	DRAG_DROP_OPERATOR_TYPE(FAvaBroadcastOutputTreeItemDragDropOp, FDecoratedDragDropOp)

	static TSharedRef<FAvaBroadcastOutputTreeItemDragDropOp> New(const TSharedPtr<IAvaBroadcastOutputTreeItem>& InOutputClassItem);

	bool IsValidToDropInChannel(FName InTargetChannelName) const;

	TSharedPtr<IAvaBroadcastOutputTreeItem> GetOutputTreeItem() const { return OutputTreeItem; }

	FReply OnChannelDrop(FName InTargetChannelName);

protected:
	void Init(const TSharedPtr<IAvaBroadcastOutputTreeItem>& InOutputClassItem);

	/** Keep Reference Count while Drag Dropping */
	TSharedPtr<IAvaBroadcastOutputTreeItem> OutputTreeItem;
};
