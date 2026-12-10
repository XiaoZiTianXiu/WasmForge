// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class ProjectLauncher : ModuleRules
{
	public ProjectLauncher(ReadOnlyTargetRules Target) : base(Target)
	{
		PrivateDependencyModuleNames.AddRange(
		[
			"Core",
			"CoreUObject",
			"TargetPlatform",
			"DesktopPlatform",
			"ApplicationCore",
			"InputCore",
			"WorkspaceMenuStructure",
			"ToolWidgets",
			"TargetDeviceServices",
			"Projects",
			"DeveloperToolSettings",
			"Zen",
			"Json",
		]);

		PublicDependencyModuleNames.AddRange(
		[
			"Slate",
			"SlateCore",
			"LauncherServices",
		]);

		if (Target.bCompileAgainstEditor)
		{
			PrivateDependencyModuleNames.AddRange(
			[
				"Engine",
				"AssetRegistry",
			]);
		}
	}
}
