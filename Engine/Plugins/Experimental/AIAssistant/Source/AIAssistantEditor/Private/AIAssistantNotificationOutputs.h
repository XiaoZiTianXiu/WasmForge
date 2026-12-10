// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/UniquePtr.h"

#include "AIAssistantNotificationPresenter.h"


namespace UE::AIAssistant
{
	/**
	 * Create the notification outputs for the running editor: the real taskbar, foreground
	 * state and editor sounds. The taskbar badge shows only on platforms that implement
	 * FPlatformMisc::SetBadgeCount.
	 */
	TUniquePtr<INotificationOutputs> MakeEditorNotificationOutputs();
}
