// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MessageFilter.h"
#include "Styling/SlateTypes.h"

FReply FMessageFilter::OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	RefreshCallback.Broadcast();
	return FReply::Handled();
}

ECheckBoxState FMessageFilter::OnGetDisplayCheckState() const
{
	return Display ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
}

void FMessageFilter::OnDisplayCheckStateChanged(ECheckBoxState InNewState)
{
	Display = InNewState == ECheckBoxState::Checked;
	RefreshCallback.Broadcast();
}
