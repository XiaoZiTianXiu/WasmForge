// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Types/UIFWidgetId.h"
#include "UIFWidget.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UIFWidgetId)

/**
 *
 */
int64 FUIFrameworkWidgetId::KeyGenerator = 0;

FUIFrameworkWidgetId::FUIFrameworkWidgetId(UUIFrameworkWidget* InOwner)
	: Key(InOwner->GetWidgetId().Key)
{
}

FUIFrameworkWidgetId FUIFrameworkWidgetId::MakeNew()
{
	FUIFrameworkWidgetId Result{ ++KeyGenerator };
	bool bIsInvalidKey = Result.Key == INDEX_NONE || Result.Key == 0;
	ensure(!bIsInvalidKey);
	if (bIsInvalidKey)
	{
		KeyGenerator = 1;
		Result.Key = KeyGenerator;
	}
	return Result;
}

FUIFrameworkWidgetId FUIFrameworkWidgetId::MakeRoot()
{
	return FUIFrameworkWidgetId{0LL};
}
