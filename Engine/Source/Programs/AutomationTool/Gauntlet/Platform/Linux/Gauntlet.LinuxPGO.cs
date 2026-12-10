// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

namespace Gauntlet
{
	/// <summary>
	/// Skeleton Linux PGO platform implementation (primarily used to test PGO locally with editor builds)
	/// </summary>
	internal class LinuxPGOPlatform : IPGOPlatform
	{

		public UnrealTargetPlatform GetPlatform()
		{
			return UnrealTargetPlatform.Linux;
		}

		public void GatherResults(string ArtifactPath)
		{

		}

		public void ApplyConfiguration(PGOConfig Config)
		{

		}

		public bool TakeScreenshot(ITargetDevice Device, string ScreenshotDirectory, out string ImageFilename)
		{			
			ImageFilename = string.Empty;
			return false;
		}
	}
}



