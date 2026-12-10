// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "EngineAnalytics.h"
#include "HAL/Platform.h"
#include "UObject/TopLevelAssetPath.h"

#define UE_AUDIO_ENABLE_ANALYTICS 1


namespace Audio
{
	namespace Analytics
	{
		inline void RecordEvent_Usage(FString&& InEventName, const TArray<FAnalyticsEventAttribute>& InEventAttributes = TArray<FAnalyticsEventAttribute>())
		{
#ifdef UE_AUDIO_ENABLE_ANALYTICS
			if (FEngineAnalytics::IsAvailable())
			{
				FEngineAnalytics::GetProvider().RecordEvent(TEXT("Audio.Usage.") + MoveTemp(InEventName), InEventAttributes);
			}
#endif // UE_AUDIO_ENABLE_ANALYTICS
		}
	}
}
