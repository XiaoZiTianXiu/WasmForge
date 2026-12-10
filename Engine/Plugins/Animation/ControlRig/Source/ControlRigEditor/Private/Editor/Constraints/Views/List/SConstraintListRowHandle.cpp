// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SConstraintListRowHandle.h"

#include "SConstraintListRow.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Images/SImage.h"

namespace UE::ControlRigEditor
{
void SConstraintListRowHandle::Construct(const FArguments& InArgs, const TSharedPtr<FConstraintListItem>& InItem)
{
	Item = InItem;

	ChildSlot
	[
		SNew(SImage)
		.Cursor(EMouseCursor::GrabHand)
		.Image(FCoreStyle::Get().GetBrush("VerticalBoxDragIndicatorShort"))
		.ColorAndOpacity(FSlateColor::UseForeground())
	];
}

FReply SConstraintListRowHandle::OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	return FReply::Handled().DetectDrag(SharedThis(this), EKeys::LeftMouseButton);
}

FReply SConstraintListRowHandle::OnDragDetected(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	const TSharedPtr<FConstraintListItem> DraggedItem = Item.Pin();
	if (!DraggedItem.IsValid())
	{
		return FReply::Unhandled();
	}

	return FReply::Handled().BeginDragDrop(FConstraintListItemDragDropOp::New(DraggedItem));
}
}