// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SControlRigDragDropBox.h"

namespace UE::ControlRigEditor
{
	void SControlRigDragDropBox::Construct(const FArguments& InArgs)
	{
		OnDragDetectedDelegate = InArgs._OnDragDetected;

		ChildSlot
		.HAlign(HAlign_Fill)
		.VAlign(VAlign_Fill)
		[
			InArgs._Content.Widget
		];
	}

	FReply SControlRigDragDropBox::OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
	{
		return FReply::Handled().DetectDrag(AsShared(), EKeys::LeftMouseButton);
	}

	FReply SControlRigDragDropBox::OnDragDetected(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
	{
		if (OnDragDetectedDelegate.IsBound())
		{
			return OnDragDetectedDelegate.Execute(MyGeometry, MouseEvent);
		}

		return FReply::Unhandled();
	}
}
