// Copyright Epic Games, Inc. All Rights Reserved.

using System;
using System.IO;

namespace UnrealBuildTool.Rules
{
	public class GameInputLibrary : ModuleRules
	{
		/**
		 * Windows platforms have support for the GameInput nuget library package (both x64 and Arm64).
		 */
		protected virtual bool HasGameInputSupport => Target.Platform.IsInGroup(UnrealPlatformGroup.Microsoft);

		public GameInputLibrary(ReadOnlyTargetRules Target) : base(Target)
		{
			Type = ModuleType.External;

			// This is the third party library provided by Microsoft for GameInput on Windows.
			// It comes from their NuGet repository: https://www.nuget.org/packages/Microsoft.GameInput/
			// Current version is: 3.4.218
			
			if (HasGameInputSupport)
			{
				// Add the third party include folders so that we can include GameInput.h and its other versions
				PublicSystemIncludePaths.Add(Path.Combine(ModuleDirectory, "ThirdParty"));

				// Add the GameInput.lib as a dependency, selecting the binary that matches the target architecture.
				string ArchFolder = Target.Architecture == UnrealArch.Arm64 ? "arm64" : "x64";
				string LibPath = Path.GetFullPath(Path.Combine(ModuleDirectory, "ThirdParty/Binaries", ArchFolder));

				PublicAdditionalLibraries.Add(Path.Combine(LibPath, "GameInput.lib"));
			}
		}
	}
}
