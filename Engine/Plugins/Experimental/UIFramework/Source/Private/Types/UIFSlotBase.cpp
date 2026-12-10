// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Types/UIFSlotBase.h"
#include "UIFWidget.h"
//#include "UIFManagerSubsystem.h"


#include UE_INLINE_GENERATED_CPP_BY_NAME(UIFSlotBase)


/**
 *
 */
void FUIFrameworkSlotBase::AuthoritySetWidget(UUIFrameworkWidget* InWidget)
{
	Widget = InWidget;
	WidgetId = Widget ? Widget->GetWidgetId() : FUIFrameworkWidgetId();
}
