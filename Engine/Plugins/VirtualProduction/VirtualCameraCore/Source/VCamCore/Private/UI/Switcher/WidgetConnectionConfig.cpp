// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UI/Switcher/WidgetConnectionConfig.h"

#include "UI/Switcher/VCamStateSwitcherWidget.h"

#include "Blueprint/WidgetTree.h"

UVCamWidget* FWidgetConnectionConfig::ResolveWidget(UVCamStateSwitcherWidget* OwnerWidget) const
{
	return OwnerWidget
		? Widget.ResolveVCamWidget(*OwnerWidget)
		: nullptr;
}

bool FWidgetConnectionConfig::HasNoWidgetSet() const
{
	return Widget.HasNoWidgetSet();
}
