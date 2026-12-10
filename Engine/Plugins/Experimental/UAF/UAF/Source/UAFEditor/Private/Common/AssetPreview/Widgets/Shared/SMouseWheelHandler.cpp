// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Common/AssetPreview/Widgets/Shared/SMouseWheelHandler.h"

namespace UE::UAF::Editor
{

void SMouseWheelHandler::Construct(const FArguments& InArgs)
{
	ChildSlot
	[ 
		InArgs._Content.Widget 
	];
}

FReply SMouseWheelHandler::OnMouseWheel(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (MouseEvent.GetWheelDelta() > 0.f)
	{
		OnScrollUp.ExecuteIfBound();
	}
	else
	{
		OnScrollDown.ExecuteIfBound();
	}
	return FReply::Handled();
}

} // namespace UE::UAF::Editor
