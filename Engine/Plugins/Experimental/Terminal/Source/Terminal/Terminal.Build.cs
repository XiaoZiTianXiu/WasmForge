// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class Terminal : ModuleRules
	{
		public Terminal(ReadOnlyTargetRules Target) : base(Target)
		{
			PrivateDependencyModuleNames.AddRange(
				new string[] {
					"ApplicationCore",
					"Core",
					"CoreUObject",
					"DeveloperSettings",
					"EditorSubsystem",
					"Engine",
					"InputCore",
					"Json",
					"JsonUtilities",
					"MainFrame",
					"Projects",
					"Slate",
					"SlateCore",
					"ToolMenus",
					"UnrealEd",
					"WorkspaceMenuStructure",
				}
			);

			// forkpty() on Linux lives in libutil.
			if (Target.Platform.IsInGroup(UnrealPlatformGroup.Linux))
			{
				PublicSystemLibraries.Add("util");
			}
		}
	}
}
