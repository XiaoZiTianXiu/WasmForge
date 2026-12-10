// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "WidgetEventField.generated.h"

/**
 * Generic structure to notify when an event occurs.
 * 
 * class UMyWidget : public UWidget
 * {
 *   UPROPERTY(FieldNotify)
 *   FWidgetEventField SomeEvent;
 *
 *   void OnSomeEvent()
 *   {
 *     BroadcastFieldValueChanged(FFieldNotificationClassDescriptor::Text);
 *   }
 * };
};
 */
USTRUCT(BlueprintType)
struct FWidgetEventField
{
	GENERATED_BODY()
};
