// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RCLogicModeBase.h"
#include "UI/SRemoteControlPanel.h"

#define LOCTEXT_NAMESPACE "FRCLogicModeBase"

FRCLogicModeBase::FRCLogicModeBase(const TSharedPtr<SRemoteControlPanel> InRemoteControlPanel) : PanelWeakPtr(InRemoteControlPanel)
{
}

TSharedRef<SWidget> FRCLogicModeBase::GetWidget() const
{
	return SNew(STextBlock).Text(LOCTEXT("NotImplemented", "Not Implemented"));
}

URemoteControlPreset* FRCLogicModeBase::GetPreset() const
{
	if (!PanelWeakPtr.IsValid())
	{
		return nullptr;
	}

	return PanelWeakPtr.Pin()->GetPreset();
}

TSharedPtr< SRemoteControlPanel> FRCLogicModeBase::GetRemoteControlPanel() const
{
	return PanelWeakPtr.Pin();
}

#undef LOCTEXT_NAMESPACE