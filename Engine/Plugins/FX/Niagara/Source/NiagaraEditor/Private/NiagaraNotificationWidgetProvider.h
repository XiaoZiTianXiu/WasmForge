// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Widgets/Notifications/INotificationWidget.h"

class FNiagaraParameterNotificationWidgetProvider : public INotificationWidget
{
public:
	FNiagaraParameterNotificationWidgetProvider(TSharedRef<SWidget> WidgetToDisplay) : NotificationWidget(WidgetToDisplay) {}

	virtual ~FNiagaraParameterNotificationWidgetProvider() = default;

	virtual void OnSetCompletionState(SNotificationItem::ECompletionState State) override {}
	virtual TSharedRef<SWidget> AsWidget() override { return NotificationWidget; }

private:
	TSharedRef<SWidget> NotificationWidget;
};
