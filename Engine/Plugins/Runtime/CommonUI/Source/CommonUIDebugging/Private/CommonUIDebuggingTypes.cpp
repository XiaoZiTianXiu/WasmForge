// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "CommonUIDebuggingTypes.h"

FString FCommonUIPlayerId::ToString() const
{
	if (!IsValid())
	{
		return TEXT("NoPlayer");
	}

	const FString UserText = FString::Printf(TEXT("User%d"), PlatformUser.GetInternalId());
	return PIEInstance == INDEX_NONE ? UserText : FString::Printf(TEXT("PIE%d:%s"), PIEInstance, *UserText);
}

namespace CommonUIDebuggingTypes
{
	// Single source of truth for the event-type <-> string mapping
	static const ECommonUIDebuggingEventType AllEventTypes[] =
	{
		ECommonUIDebuggingEventType::Activated,
		ECommonUIDebuggingEventType::Deactivated,
		ECommonUIDebuggingEventType::WidgetRebuilt,
		ECommonUIDebuggingEventType::InputModeChanged,
		ECommonUIDebuggingEventType::InputConfigChanged,
		ECommonUIDebuggingEventType::InputMethodChanged,
		ECommonUIDebuggingEventType::DisplayedWidgetChanged,
		ECommonUIDebuggingEventType::TransitioningChanged,
		ECommonUIDebuggingEventType::FocusRedirected,
	};

	const TCHAR* EventTypeName(ECommonUIDebuggingEventType Type)
	{
		switch (Type)
		{
		case ECommonUIDebuggingEventType::Activated:              return TEXT("Activated");
		case ECommonUIDebuggingEventType::Deactivated:            return TEXT("Deactivated");
		case ECommonUIDebuggingEventType::WidgetRebuilt:          return TEXT("WidgetRebuilt");
		case ECommonUIDebuggingEventType::InputModeChanged:       return TEXT("InputModeChanged");
		case ECommonUIDebuggingEventType::InputConfigChanged:     return TEXT("InputConfigChanged");
		case ECommonUIDebuggingEventType::InputMethodChanged:     return TEXT("InputMethodChanged");
		case ECommonUIDebuggingEventType::DisplayedWidgetChanged: return TEXT("DisplayedWidgetChanged");
		case ECommonUIDebuggingEventType::TransitioningChanged:   return TEXT("TransitioningChanged");
		case ECommonUIDebuggingEventType::FocusRedirected:        return TEXT("FocusRedirected");
		default:                                                return TEXT("Unknown");
		}
	}

	bool ParseEventType(const FString& Text, ECommonUIDebuggingEventType& OutType)
	{
		for (ECommonUIDebuggingEventType Type : AllEventTypes)
		{
			if (Text.Equals(EventTypeName(Type), ESearchCase::IgnoreCase))
			{
				OutType = Type;
				return true;
			}
		}
		return false;
	}

	FString AllEventTypeNames()
	{
		TArray<FString> Names;
		Names.Reserve(UE_ARRAY_COUNT(AllEventTypes));
		for (ECommonUIDebuggingEventType Type : AllEventTypes)
		{
			Names.Add(EventTypeName(Type));
		}
		return FString::Join(Names, TEXT(", "));
	}
}
