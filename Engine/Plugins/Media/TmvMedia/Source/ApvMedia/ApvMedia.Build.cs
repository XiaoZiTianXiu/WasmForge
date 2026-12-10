// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class ApvMedia : ModuleRules
	{
		public ApvMedia(ReadOnlyTargetRules Target) : base(Target)
		{
			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"Core",
					"CoreUObject",
					"DeveloperSettings",
					"Engine",
					"Media",
					"Projects", 
					"RHI",
					"RenderCore",
					"Renderer",
					"TmvMedia",
				});
			
			if (Target.Platform == UnrealTargetPlatform.Win64 ||
				Target.Platform == UnrealTargetPlatform.Mac ||
				Target.IsInPlatformGroup(UnrealPlatformGroup.Unix))
			{
				PrivateDependencyModuleNames.Add("UEOpenAPV");
			}

			// CQTest is a Developer module; only link it when developer/editor tools are being built
			// so that it is never pulled into shipping or game-client binaries.
			if (Target.bBuildEditor && Target.bBuildDeveloperTools)
			{
				PrivateDependencyModuleNames.Add("CQTest");
			}
		}
	}
}
