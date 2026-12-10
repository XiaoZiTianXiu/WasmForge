// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Debugging/WidgetLifetimeLogTypes.h"

const TCHAR* LexToString(EUMGWidgetLifetimeEventType EventType)
{
	switch (EventType)
	{
	case EUMGWidgetLifetimeEventType::Constructed:
		return TEXT("Constructed");
	case EUMGWidgetLifetimeEventType::Destructed:
		return TEXT("Destructed");
	case EUMGWidgetLifetimeEventType::Rebuilt:
		return TEXT("Rebuilt");
	case EUMGWidgetLifetimeEventType::Invalidated:
		return TEXT("Invalidated");
	}
	return TEXT("Unknown");
}
