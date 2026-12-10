// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Debugging/WidgetLifetimeEventTypeNames.h"

#include "Misc/CString.h"

namespace UE::UMGEditor
{
	namespace Private
	{
		static constexpr int32 EventTypeCount = static_cast<int32>(EUMGWidgetLifetimeEventType::Invalidated) + 1;
	}

	bool TryParseWidgetLifetimeEventType(const TCHAR* Text, EUMGWidgetLifetimeEventType& OutEventType)
	{
		for (int32 Index = 0; Index < Private::EventTypeCount; ++Index)
		{
			const EUMGWidgetLifetimeEventType EventType = static_cast<EUMGWidgetLifetimeEventType>(Index);
			if (FCString::Stricmp(LexToString(EventType), Text) == 0)
			{
				OutEventType = EventType;
				return true;
			}
		}
		return false;
	}

	FString JoinLifetimeEventTypeNames(const TCHAR* Separator)
	{
		FString Joined;
		for (int32 Index = 0; Index < Private::EventTypeCount; ++Index)
		{
			if (!Joined.IsEmpty())
			{
				Joined += Separator;
			}
			Joined += FString::Printf(TEXT("\"%s\""), LexToString(static_cast<EUMGWidgetLifetimeEventType>(Index)));
		}
		return Joined;
	}
}
