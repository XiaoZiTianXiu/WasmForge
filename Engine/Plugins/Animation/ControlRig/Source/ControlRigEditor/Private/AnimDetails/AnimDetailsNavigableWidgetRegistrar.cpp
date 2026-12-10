// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimDetailsNavigableWidgetRegistrar.h"

#include "AnimDetailsProxyManager.h"

namespace UE::ControlRigEditor
{
	void FAnimDetailsNavigableWidgetRegistrar::RegisterAsNavigable(
		UAnimDetailsProxyManager& ProxyManager, 
		const TSharedRef<SWidget>& OwnerWidget,
		const TSharedRef<SWidget>& NavigableWidget)
	{
		ProxyManager.GetNavigableWidgetRegistry().RegisterNavigableWidget(OwnerWidget, NavigableWidget);

		WeakProxyManager = &ProxyManager;
		WeakOwnerWidget = NavigableWidget;
	}

	void FAnimDetailsNavigableWidgetRegistrar::RegisterAsNavigator(
		UAnimDetailsProxyManager& ProxyManager, 
		const TSharedRef<SWidget>& NavigatorWidget, 
		const TSharedRef<SWidget>& NavigateToOwner)
	{
		ProxyManager.GetNavigableWidgetRegistry().RegisterNavigatorWidget(NavigatorWidget, NavigateToOwner);

		WeakProxyManager = &ProxyManager;
		WeakOwnerWidget = NavigatorWidget;
	}
}
