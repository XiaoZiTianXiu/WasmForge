// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DragAndDrop/DecoratedDragDropOp.h"
#include "Widgets/Views/STableRow.h"
#include "WorldBookmark/Browser/TreeItem.h"

namespace UE::WorldBookmark::Browser
{

class FTableRowDragDropOp : public FDecoratedDragDropOp
{
public:
	DRAG_DROP_OPERATOR_TYPE(FTableRowDragDropOp, FDecoratedDragDropOp)
	static TSharedPtr<FTableRowDragDropOp> New(FTreeItemPtr TreeItem);

	TOptional<EItemDropZone> CanAcceptDrop(FTreeItemPtr DropTarget) const;
	FReply AcceptDrop(FTreeItemPtr DropTarget) const;

	TWeakPtr<ITreeItem> DraggedItem;
};

}
