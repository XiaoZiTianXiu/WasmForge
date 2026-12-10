// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using Microsoft.Win32;

namespace UnrealGameSync
{
	public class SessionLockTracker
	{
		private volatile bool _sessionLocked = false;
		
		public bool IsSessionLocked => _sessionLocked;

		public SessionLockTracker()
		{
			SystemEvents.SessionSwitch += OnSessionSwitch;
		}

		private void OnSessionSwitch(object sender, SessionSwitchEventArgs e)
		{
			_sessionLocked = e.Reason switch
			{
				SessionSwitchReason.SessionLock => true,
				SessionSwitchReason.SessionUnlock => false,
				SessionSwitchReason.ConsoleDisconnect or SessionSwitchReason.RemoteDisconnect => true,
				SessionSwitchReason.ConsoleConnect or SessionSwitchReason.RemoteConnect => false,
				_ => _sessionLocked
			};
		}
	}
}
