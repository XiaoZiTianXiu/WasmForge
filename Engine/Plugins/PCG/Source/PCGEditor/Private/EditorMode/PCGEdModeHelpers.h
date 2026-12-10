// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Framework/Notifications/NotificationManager.h"
#include "Widgets/Notifications/SNotificationList.h"

namespace PCG::EditorMode
{
	static constexpr float DefaultNotificationDuration = 2.5f;

	inline void DispatchEditorNotification(const FText& Text, const FText& SubText = FText{}, const float Duration = DefaultNotificationDuration)
	{
		FNotificationInfo NotificationInfo(std::move(Text));
		NotificationInfo.ExpireDuration = Duration;
		NotificationInfo.bFireAndForget = true;
		NotificationInfo.SubText = std::move(SubText);
		FSlateNotificationManager::Get().AddNotification(NotificationInfo);
	}
}
