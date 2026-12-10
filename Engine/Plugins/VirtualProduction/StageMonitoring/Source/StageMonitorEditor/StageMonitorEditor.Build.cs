// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class StageMonitorEditor : ModuleRules
{
	public StageMonitorEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

        PublicDependencyModuleNames.AddRange(
			new string[]
			{
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"DesktopPlatform",
				"EditorStyle",
				"Engine",
				"GameplayTags",
 				"InputCore",
				"Json",
				"LevelEditor",
				"Projects",
				"Slate",
				"SlateCore",
				"StageDataCore",
				"StageMonitor",
				"StageMonitorCommon",
				"UnrealEd",
                "WorkspaceMenuStructure",
            }
		);
	}
}
