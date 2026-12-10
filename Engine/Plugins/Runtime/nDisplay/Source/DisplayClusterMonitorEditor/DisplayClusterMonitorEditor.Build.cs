// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class DisplayClusterMonitorEditor : ModuleRules
	{
		public DisplayClusterMonitorEditor(ReadOnlyTargetRules Target) : base(Target)
		{
			// Types used by the public script API (DisplayClusterMonitorEditorSubsystem.h)
			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"Core",
					"CoreUObject",
					"EditorSubsystem",
					"Engine",
				});

			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"DisplayClusterConfiguration",
					"DisplayClusterMedia",
					"DisplayClusterMonitor",
					"EditorStyle",
					"EditorWidgets",
					"InputCore",
					"LevelEditor",
					"Media",
					"MediaAssets",
					"MediaPlayerEditor",
					"NDIMedia",
					"OutputLog",
					"Projects",
					"Slate",
					"SlateCore",
					"ToolMenus",
					"ToolWidgets",
					"UnrealEd",
					"WorkspaceMenuStructure",
				});
		}
	}
}
