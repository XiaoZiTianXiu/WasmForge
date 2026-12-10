// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once


namespace Audio
{
	class WindowsMMCvarUtils
	{
	public:
		/** Called by FWindowsMMNotificationClient to bypass notifications for audio device changes: */
		static bool ShouldIgnoreDeviceSwaps();

		/** Called by FWindowsMMNotificationClient to toggle logging for audio device changes: */
		static bool ShouldLogDeviceSwaps();

		/** Called by FWindowsMMNotificationClient to determine if Wasapi aggregate device support is enabled. */
		static bool IsAggregateDeviceSupportCVarEnabled();
	};

} // namespace Audio