// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class TimedDataMonitorEditor : ModuleRules
{
	public TimedDataMonitorEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"AssetRegistry",
				"AssetTools",
				"ContentBrowser",
				"Core",
				"CoreUObject",
				"EditorFramework",
				"EditorWidgets",
				"Engine",
				"EditorStyle",
				"InputCore",
				"LiveLink",
				"LiveLinkInterface",
				"MessageLog",
				"Projects",
				"Settings",
				"Slate",
				"SlateCore",
				"TimedDataMonitor",
				"TimeManagement",
				"UnrealEd",
				"WorkspaceMenuStructure",
			});
	}
}
