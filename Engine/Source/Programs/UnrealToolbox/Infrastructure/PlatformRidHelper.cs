// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Runtime.InteropServices;

namespace UnrealToolbox
{
	/// <summary>
	/// Shared helper for determining the host platform RIDs for tool filtering.
	/// </summary>
	static class PlatformRidHelper
	{
		/// <summary>
		/// Set of platform RIDs that match the current host.
		/// </summary>
		public static IReadOnlySet<string> HostPlatformRids { get; } = GetHostPlatformRids();

		static HashSet<string> GetHostPlatformRids()
		{
			HashSet<string> platforms = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
			platforms.Add("any");
			if (OperatingSystem.IsWindows())
			{
				platforms.Add("win");
				switch (RuntimeInformation.OSArchitecture)
				{
					case Architecture.X64:
						platforms.Add("win-x64");
						break;
					case Architecture.Arm64:
						platforms.Add("win-arm64");
						break;
				}
			}
			else if (OperatingSystem.IsMacOS())
			{
				platforms.Add("osx");
				switch (RuntimeInformation.OSArchitecture)
				{
					case Architecture.X64:
						platforms.Add("osx-x64");
						break;
					case Architecture.Arm64:
						platforms.Add("osx-arm64");
						break;
				}
			}
			else if (OperatingSystem.IsLinux())
			{
				platforms.Add("linux");
				platforms.Add("unix");
				switch (RuntimeInformation.OSArchitecture)
				{
					case Architecture.X64:
						platforms.Add("linux-x64");
						platforms.Add("unix-x64");
						break;
					case Architecture.Arm64:
						platforms.Add("linux-arm64");
						platforms.Add("unix-arm64");
						break;
				}
			}
			return platforms;
		}
	}
}
