// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class MobileLauncherProfileWizard : ModuleRules
	{
		public MobileLauncherProfileWizard(ReadOnlyTargetRules Target) : base(Target)
		{
			PublicDependencyModuleNames.AddRange(
				new string[]
				{
                    "Core",
					// ... add other public dependencies that you statically link with here ...
				}
				);

			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
                    "LauncherServices",
                    "CoreUObject",
                    "TargetPlatform",
                    "DesktopPlatform",
                    "Json",
                    "Slate",
                    "SlateCore",
                    "InputCore",
                    "AppFramework",
                    "Projects",
                    // ... add private dependencies that you statically link with here ...
				}
                );
		}
	}
}
