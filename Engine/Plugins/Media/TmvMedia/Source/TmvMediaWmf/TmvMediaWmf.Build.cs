// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class TmvMediaWmf : ModuleRules
	{
		public TmvMediaWmf(ReadOnlyTargetRules Target) : base(Target)
		{
			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"Core",
					"TmvMedia",
				});

			if (Target.Platform.IsInGroup(UnrealPlatformGroup.Windows))
			{
				PublicDelayLoadDLLs.Add("mfreadwrite.dll");
				PublicDelayLoadDLLs.Add("mfplat.dll");
				PublicDelayLoadDLLs.Add("mfuuid.dll");

				PublicSystemLibraries.Add("mfreadwrite.lib");
				PublicSystemLibraries.Add("mfplat.lib");
				PublicSystemLibraries.Add("mfuuid.lib");
			}

			// CQTest is a Developer module; only link it when developer/editor tools are being built.
			if (Target.bBuildEditor && Target.bBuildDeveloperTools)
			{
				PrivateDependencyModuleNames.AddRange(
					new string[]
					{
						"CQTest",
						"CoreUObject",
						"ImageCore",
						"ImageWrapper",
						"Engine",
						"Media",
						"MediaUtils",
					});
			}
		}
	}
}
