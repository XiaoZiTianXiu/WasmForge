// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class MediaFrameworkUtilities : ModuleRules
	{
		public MediaFrameworkUtilities(ReadOnlyTargetRules Target) : base(Target)
		{
			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"MediaProfile",
					"OpenCVLensDistortion",
					"OpenCVHelper",
					"TimeManagement",
				}
			);

			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"Core",
					"CoreUObject",
					"Engine",
					"Media",
					"MediaAssets",
					"MediaIOCore",
					"MediaUtils",
				});

			if (Target.bBuildEditor == true)
			{
                PrivateDependencyModuleNames.AddRange(
					new string[]
					{
						"EditorFramework",
						"LevelEditor",
                        "MediaPlayerEditor",
                        "Slate",
						"SlateCore",
						"Settings",
						"UnrealEd"
					});
			}
		}
	}
}