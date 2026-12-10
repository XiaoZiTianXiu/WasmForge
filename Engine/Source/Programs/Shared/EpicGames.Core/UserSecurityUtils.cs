// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Security.Principal;

namespace EpicGames.Core;

/// <summary>
/// Provides utility methods for checking user security contexts and permissions
/// </summary>
public static class UserSecurityUtils
{
	/// <summary>
	/// Checks if the current process is running with administrator privileges on Windows
	/// </summary>
	/// <returns>True if process has administrator privileges</returns>
	public static bool IsAdministrator()
	{
		if (!OperatingSystem.IsWindows())
		{
			return false;
		}

		try
		{
			using WindowsIdentity identity = WindowsIdentity.GetCurrent();
			WindowsPrincipal principal = new(identity);
			return principal.IsInRole(WindowsBuiltInRole.Administrator);
		}
		catch
		{
			return false;
		}
	}
}

